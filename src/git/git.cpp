#include "git/git.h"
#include "platform/files.h"
#include "platform/process.h"
#include <algorithm>
#include <charconv>
#include <limits>
#include <string_view>
#include <tuple>
#include <utility>

namespace next {
namespace {

namespace fs = std::filesystem;

constexpr double kLookEvery = 2;
/// While git looks. A Refresh in that time puts 0 here, and so is not lost.
constexpr double kAfterThisLook = std::numeric_limits<double>::infinity();
constexpr size_t kShortCommit = 7;

/// The paths of an action come through its input, so that their number and their letters do not matter.
const std::vector<std::string> kPathsFromInput = {"--pathspec-from-file=-", "--pathspec-file-nul"};

std::string_view Trimmed(std::string_view text) {
    constexpr std::string_view kSpaces = " \t\r\n";
    const size_t first = text.find_first_not_of(kSpaces);
    return first == std::string_view::npos ? std::string_view() : text.substr(first, text.find_last_not_of(kSpaces) - first + 1);
}

/// Cuts the text up to the mark off its start, and the mark with it.
std::string_view CutTo(std::string_view& text, char mark) {
    const size_t end = std::min(text.find(mark), text.size());
    const std::string_view part = text.substr(0, end);
    text.remove_prefix(std::min(end + 1, text.size()));
    return part;
}

int NumberIn(std::string_view text) {
    int number = 0;
    std::from_chars(text.data(), text.data() + text.size(), number);
    return number;
}

void ReadHeader(GitState& state, std::string_view line, std::string& commit) {
    const std::string_view name = CutTo(line, ' ');
    if (name == "branch.oid") commit = line.substr(0, kShortCommit);
    else if (name == "branch.head") state.branch = line == "(detached)" ? commit : std::string(line);
    else if (name == "branch.upstream") state.hasUpstream = true;
    else if (name == "branch.ab") {
        const std::string_view ahead = CutTo(line, ' ');
        state.ahead = NumberIn(ahead.substr(1)), state.behind = NumberIn(line.substr(1)); // "+2 -1"
    }
}

void AddChange(GitState& state, char status, bool isStaged, std::string_view path, std::string_view from) {
    if (status == '.') return;
    const bool isMoved = status == 'R' || status == 'C';
    state.changes.push_back({std::string(path), isMoved ? std::string(from) : "", status == 'T' ? 'M' : status, isStaged}); // T is another type, such as a link
}

/// Of the changes inside a folder, the one that it shows: a conflict, then a change, then a new file.
int Weight(char status) { return status == 'U' ? 3 : status == '?' || status == 'A' ? 1 : 2; }

void MarkFolders(GitState& state) {
    for (const GitChange& change : state.changes) {
        const char shown = Weight(change.status) == 2 ? 'M' : change.status;
        for (size_t slash = change.path.find('/'); slash != std::string::npos; slash = change.path.find('/', slash + 1)) {
            char& folder = state.folders.try_emplace(change.path.substr(0, slash), shown).first->second;
            if (Weight(shown) > Weight(folder)) folder = shown;
        }
    }
}

/// @ref git-status(1), "Porcelain Format Version 2"
void ReadStatus(GitState& state, std::string_view text) {
    std::string commit;
    while (!text.empty()) {
        std::string_view line = CutTo(text, '\0');
        const std::string_view kind = CutTo(line, ' ');
        if (kind == "#") ReadHeader(state, line, commit);
        else if (kind == "?") AddChange(state, '?', false, line, {});
        else if (kind == "!") state.ignored.emplace_back(line.ends_with('/') ? line.substr(0, line.size() - 1) : line);
        else if (kind == "1" || kind == "2" || kind == "u") {
            const std::string_view status = CutTo(line, ' ');
            const int fields = kind == "1" ? 6 : kind == "2" ? 7 : 8; // before the path, which can have spaces
            for (int i = 0; i < fields; ++i) CutTo(line, ' ');
            const std::string_view from = kind == "2" ? CutTo(text, '\0') : std::string_view();
            if (status.size() != 2) continue;
            if (kind == "u") AddChange(state, 'U', false, line, {});
            else AddChange(state, status[0], true, line, from), AddChange(state, status[1], false, line, from);
        }
    }
    std::ranges::sort(state.changes, {}, [](const GitChange& change) { return std::tie(change.path, change.isStaged); });
    std::ranges::sort(state.ignored);
    MarkFolders(state);
}

/// Git follows links and has its own spelling of the drive. The same folder as the person opened it is better, because the
/// paths of the documents start with it.
fs::path AsOpened(const fs::path& folder, const fs::path& root) {
    std::error_code problem;
    for (fs::path each = folder; !each.empty(); each = each.parent_path()) {
        if (fs::equivalent(each, root, problem)) return each;
        if (each == each.parent_path()) break;
    }
    return root;
}

GitState Look(const fs::path& folder) {
    GitState state;
    const fs::path git = FindGit();
    if (git.empty()) return state;
    const ProgramResult root = RunProgram(git, {"rev-parse", "--show-toplevel"}, folder);
    if (!root.started || root.code) return state;
    state.root = AsOpened(folder, PathFrom(std::string(Trimmed(root.output))));
    // Only looking at a folder runs no program that the folder itself names, which core.fsmonitor can do.
    const ProgramResult status = RunProgram(git, {"--no-optional-locks", "-c", "core.fsmonitor=false", "status", "--porcelain=v2", "--branch", "-z", "--untracked-files=all", "--ignored=matching"}, folder);
    if (status.started && !status.code) ReadStatus(state, status.output);
    return state;
}

/// What the action says about its failure, empty when it worked.
std::string Act(const fs::path& root, const std::vector<std::string>& arguments, const std::string& input) {
    const fs::path git = FindGit();
    if (git.empty()) return "Git was not found on this computer";
    const ProgramResult result = RunProgram(git, arguments, root, input);
    if (!result.started) return "Git could not be started";
    if (!result.code) return "";
    std::string_view said = Trimmed(result.errors);
    if (said.empty()) said = Trimmed(result.output); // where it says that there is nothing to commit
    return said.empty() ? "Git ended with code " + std::to_string(result.code) : std::string(said);
}

std::vector<std::string> WithPaths(std::vector<std::string> arguments) {
    arguments.insert(arguments.begin(), "--literal-pathspecs"); // a * in a name is only a letter
    arguments.insert(arguments.end(), kPathsFromInput.begin(), kPathsFromInput.end());
    return arguments;
}

std::string Joined(const std::vector<std::string>& paths) {
    std::string text;
    for (const std::string& path : paths) text.append(path) += '\0';
    return text;
}

} // namespace

void Git::Open(const fs::path& folder) {
    m_folder = folder;
    m_state = {};
    m_problem.clear();
    m_looking.Drop();
    m_action.Drop();
    m_nextLook = 0;
}

void Git::Update(double now) {
    if (m_folder.empty()) return;
    if (std::optional<std::string> problem = m_action.Take()) {
        m_problem = std::move(*problem);
        m_looking.Drop(); // it may have looked before the action ended
        m_nextLook = 0;
    }
    if (std::optional<GitState> state = m_looking.Take()) {
        m_state = std::move(*state);
        if (m_nextLook == kAfterThisLook) m_nextLook = now + kLookEvery;
    }
    if (now < m_nextLook || m_looking.IsWorking() || m_action.IsWorking()) return;
    m_nextLook = kAfterThisLook;
    m_looking.Start([folder = m_folder] { return Look(folder); });
}

char Git::StatusOf(const fs::path& file) const {
    if (m_state.changes.empty()) return 0;
    const std::string path = PathText(file.lexically_relative(m_state.root));
    const auto found = std::ranges::lower_bound(m_state.changes, path, {}, &GitChange::path); // the one that is not staged comes first
    return found != m_state.changes.end() && found->path == path ? found->status : '\0';
}

char Git::MarkOf(const fs::path& path) const {
    if (!IsRepository()) return 0;
    if (const char status = StatusOf(path)) return status;
    const std::string relative = PathText(path.lexically_relative(m_state.root));
    if (relative.empty() || relative == "." || relative.starts_with("..")) return 0;
    if (const auto folder = m_state.folders.find(relative); folder != m_state.folders.end()) return folder->second;
    // It, or a folder above it that git ignores whole.
    for (std::string_view each = relative;;) {
        if (std::ranges::binary_search(m_state.ignored, each)) return '!';
        const size_t slash = each.rfind('/');
        if (slash == std::string_view::npos) return 0;
        each = each.substr(0, slash);
    }
}

void Git::Stage(const std::vector<std::string>& paths) {
    if (!paths.empty()) Run(WithPaths({"add"}), Joined(paths));
}

void Git::Unstage(const std::vector<std::string>& paths) {
    if (paths.empty()) return; // without a path it would be all of them
    std::vector<std::string> all = paths;
    for (const GitChange& change : m_state.changes) // both names of a renamed one, or half of it would stay
        if (change.isStaged && change.status == 'R' && std::ranges::contains(paths, change.path)) all.push_back(change.from);
    Run(WithPaths({"reset", "--quiet"}), Joined(all));
}

void Git::Discard(const std::vector<std::string>& paths) {
    if (!paths.empty()) Run(WithPaths({"restore", "--worktree"}), Joined(paths));
}

void Git::Commit(const std::string& message) { Run({"commit", "--quiet", "-F", "-"}, message); }

void Git::Run(std::vector<std::string> arguments, std::string input) {
    if (!IsRepository() || m_action.IsWorking()) return;
    m_problem.clear();
    m_action.Start([root = m_state.root, arguments = std::move(arguments), input = std::move(input)] { return Act(root, arguments, input); });
}

} // namespace next
