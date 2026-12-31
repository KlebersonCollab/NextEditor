#include "nexthost/assistant/ci_watch.h"
#include "agent/claude_link.h"
#include "nexthost/windows.h"
#include "platform/files.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <chrono>
#include <format>
#include <ranges>

namespace next {
namespace {

namespace fs = std::filesystem;

constexpr const char* kPart = "assistant";
constexpr double kBetweenLooks = 5, kBetweenAsks = 60, kBetweenAsksInCheck = 1; // seconds
/// Seconds after a push in which its first run has to be there, in which all have to end, and in which the push is still a new one.
constexpr int64_t kUntilFirstRun = 180, kLongestRuns = 2 * 3600, kIsNew = 600;
/// Times that gh may fail in a row, such as without a network.
constexpr int kMostSilences = 5;
constexpr size_t kMostNames = 3;
constexpr std::string_view kPushed = "\tupdate by push";

std::string_view Trimmed(std::string_view text) {
    const size_t from = text.find_first_not_of(" \t\r\n");
    return from == std::string_view::npos ? std::string_view() : text.substr(from, text.find_last_not_of(" \t\r\n") - from + 1);
}

/// "owner/name" of an address of github.com, empty for any other. What else is in the address, such as a token, stays there.
std::string RepositoryAt(std::string_view address) {
    constexpr std::string_view kServer = "github.com";
    if (const size_t scheme = address.find("://"); scheme != std::string_view::npos) address.remove_prefix(scheme + 3);
    if (const size_t user = address.substr(0, address.find('/')).rfind('@'); user != std::string_view::npos) address.remove_prefix(user + 1);
    if (!address.starts_with(kServer)) return {};
    address.remove_prefix(kServer.size());
    if (!address.starts_with('/') && !address.starts_with(':')) return {};
    address.remove_prefix(1);
    while (address.ends_with('/')) address.remove_suffix(1);
    if (address.ends_with(".git")) address.remove_suffix(4);
    const bool isName = std::ranges::all_of(address, [](char letter) { return std::isalnum(static_cast<unsigned char>(letter)) || std::string_view("-_./").contains(letter); });
    return isName && std::ranges::count(address, '/') == 1 && !address.starts_with('/') && !address.starts_with('-') && !address.ends_with('/') ? std::string(address) : "";
}

/// The folder with the addresses and the logs of the repository that has this folder, also from a worktree or a submodule.
fs::path GitFolderOf(const fs::path& folder) {
    std::error_code problem;
    for (fs::path each = folder; each.has_relative_path(); each = each.parent_path()) {
        fs::path git = each / ".git";
        if (fs::is_directory(git, problem)) return git;
        if (!fs::is_regular_file(git, problem)) continue;
        constexpr std::string_view kStart = "gitdir: ";
        const std::string text = ReadFile(git);
        const std::string_view place = Trimmed(text);
        // A file that came with a project must not lead to another computer.
        if (!place.starts_with(kStart) || place.substr(kStart.size()).find_first_of("/\\") == 0) return {};
        const fs::path own = (each / PathFrom(std::string(place.substr(kStart.size())))).lexically_normal();
        const std::string shared = ReadFile(own / "commondir");
        const std::string_view all = Trimmed(shared);
        if (all.find_first_of("/\\") == 0) return {};
        return all.empty() ? own : (own / PathFrom(std::string(all))).lexically_normal();
    }
    return {};
}

/// The repository of a remote, from the file `config` of git.
std::string RepositoryOf(const std::string& config, const std::string& remote) {
    bool isIts = false;
    for (const auto part : std::views::split(config, '\n')) {
        const std::string_view line = Trimmed(std::string_view(part));
        if (line.starts_with('[')) isIts = line == std::format("[remote \"{}\"]", remote);
        else if (const size_t equals = line.find('='); isIts && equals != std::string_view::npos && Trimmed(line.substr(0, equals)) == "url") return RepositoryAt(Trimmed(line.substr(equals + 1)));
    }
    return {};
}

/// The commit and the time of the last push in the log that git keeps of a branch of a server. Null when the last line is something
/// else, such as a fetch.
Json LastPush(const std::string& log) {
    std::string_view line = Trimmed(log);
    line.remove_prefix(line.rfind('\n') + 1); // npos + 1 is 0
    if (!line.ends_with(kPushed)) return {};
    line.remove_suffix(kPushed.size());
    // <before> <commit> <name> <<mail>> <time> <zone>
    const size_t commit = line.find(' ') + 1, end = line.find(' ', commit), zone = line.rfind(' ');
    if (end == std::string_view::npos || zone <= end) return {};
    const size_t time = line.rfind(' ', zone - 1) + 1;
    int64_t seconds = 0;
    std::from_chars(&line[time], &line[zone], seconds);
    return {{"commit", line.substr(commit, end - commit)}, {"time", seconds}};
}

/// The pushes since a time from these folders. Reads only the logs that changed lately.
Json LookForPushes(const Json& folders, int64_t since) {
    Json pushes = Json::array();
    for (const Json& each : folders) {
        const fs::path git = GitFolderOf(PathFrom(TextOf(each, "folder"))), logs = git / "logs/refs/remotes";
        std::error_code problem;
        if (git.empty() || !fs::is_directory(logs, problem)) continue;
        std::string config;
        for (fs::recursive_directory_iterator file(logs, problem), end; !problem && file != end; file.increment(problem)) {
            std::error_code gone;
            if (!file->is_regular_file(gone) || fs::file_time_type::clock::now() - file->last_write_time(gone) > std::chrono::seconds(kIsNew) || gone) continue;
            Json push = LastPush(ReadFile(file->path()));
            if (push.is_null() || NumberOf(push, "time") < static_cast<double>(since)) continue;
            const std::string branch = PathText(file->path().lexically_relative(logs));
            if (config.empty()) config = ReadFile(git / "config");
            const std::string repository = RepositoryOf(config, branch.substr(0, branch.find('/')));
            if (repository.empty()) continue;
            push.update({{"folder", TextOf(each, "folder")}, {"project", TextOf(each, "project")}, {"branch", branch}, {"repository", repository}});
            pushes.push_back(std::move(push));
        }
    }
    return pushes;
}

} // namespace

void CiWatch::Stop() { m_pushes.clear(), m_look = nullptr, m_nextLook = 0, m_since = 0; }

void CiWatch::Update(HostBase& host) {
    if (!m_since) m_since = Now();
    if (m_look) TakePushes(host);
    else if (SteadySeconds() >= m_nextLook) {
        m_nextLook = SteadySeconds() + kBetweenLooks;
        Json folders = Json::array();
        for (const HostWindow& window : host.Windows())
            if (!window.folder.empty()) folders.push_back({{"folder", window.folder}, {"project", window.project}});
        if (!folders.empty()) m_look = InBackground(host, [folders = std::move(folders), since = std::max(m_since, Now() - kIsNew)] { return LookForPushes(folders, since); });
    }
    for (Push& push : m_pushes)
        if (!push.isOver) AskAbout(host, push);
    std::erase_if(m_pushes, [](const Push& push) { return push.isOver && push.time < Now() - 2 * kIsNew; });
}

void CiWatch::TakePushes(HostBase& host) {
    Json found;
    try {
        found = m_look();
    } catch (const std::exception&) {
        found = Json::array(); // a folder that went away meanwhile
    }
    if (found.is_null()) return;
    m_look = nullptr;
    for (const Json& each : found) {
        Push push{TextOf(each, "folder"), TextOf(each, "project"), TextOf(each, "repository"), TextOf(each, "branch"), TextOf(each, "commit"), static_cast<int64_t>(NumberOf(each, "time"))};
        const auto before = std::ranges::find_if(m_pushes, [&](const Push& it) { return it.repository == push.repository && it.branch == push.branch; });
        if (before != m_pushes.end() && before->commit == push.commit && before->time == push.time) continue;
        push.nextAsk = SteadySeconds() + (host.IsHidden() ? kBetweenAsksInCheck : kBetweenAsks);
        // The next push of a branch takes the place of the one before, whose runs nobody waits for any more.
        if (before == m_pushes.end()) m_pushes.push_back(std::move(push));
        else *before = std::move(push);
    }
}

void CiWatch::AskAbout(HostBase& host, Push& push) {
    if (push.answer) {
        const Json answer = push.answer();
        if (answer.is_null()) return;
        push.answer = nullptr;
        TakeRuns(host, push, answer);
    }
    if (push.isOver || SteadySeconds() < push.nextAsk) return;
    push.nextAsk = SteadySeconds() + (host.IsHidden() ? kBetweenAsksInCheck : kBetweenAsks);
    push.answer = InBackground(host, [programs = host.Forge(), repository = push.repository, commit = push.commit]() -> Json {
        const ProgramResult result = RunForge(programs, false, {"run", "list", "-R", "github.com/" + repository, "--commit", commit, "--limit", "30", "--json", "status,conclusion,name"});
        const Json runs = Json::parse(result.output, nullptr, false);
        return {{"isThere", result.started}, {"code", result.code}, {"runs", !result.code && runs.is_array() ? runs : Json()}};
    });
}

void CiWatch::TakeRuns(HostBase& host, Push& push, const Json& answer) {
    const Json& runs = PartOf(answer, "runs");
    if (!runs.is_array()) {
        // Without the words of gh, because nobody knows what else is in them.
        push.isOver = PartOf(answer, "isThere") != true || ++push.silences >= kMostSilences;
        if (push.isOver) host.Log(LogLevel::Warning, kPart, PartOf(answer, "isThere") == true ? std::format("The runs of a push are not watched: gh ended with code {} each time", NumberOf(answer, "code")) : "The runs of a push are not watched: gh is not on this computer");
        return;
    }
    push.silences = 0;
    const int64_t age = Now() - push.time;
    push.isOver = age > (runs.empty() ? kUntilFirstRun : kLongestRuns);
    if (runs.empty() || !std::ranges::all_of(runs, [](const Json& run) { return TextOf(run, "status") == "completed"; })) return;
    push.isOver = true;
    std::vector<std::string> failed;
    bool isPassed = false;
    for (const Json& run : runs) {
        const std::string end = TextOf(run, "conclusion");
        isPassed |= end == "success";
        if (std::ranges::contains(std::array{"failure", "timed_out", "startup_failure"}, end)) failed.push_back(TextOf(run, "name"));
    }
    if (failed.empty() && !isPassed) return; // the person stopped them, or they were left out
    std::string names;
    for (const std::string& name : failed | std::views::take(kMostNames)) names += (names.empty() ? "" : ", ") + name;
    if (failed.size() > kMostNames) names += std::format(" and {} more", failed.size() - kMostNames);
    host.Publish({.kind = failed.empty() ? "ci.passed" : "ci.failed", .folder = push.folder, .project = push.project, .text = names, .more = {{"repository", push.repository}, {"commit", push.commit}}});
}

} // namespace next
