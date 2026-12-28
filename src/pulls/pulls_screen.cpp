#include "pulls/pulls_screen.h"
#include "agent/draw_markdown.h"
#include "agent/tool_look.h"
#include "app/app.h"
#include "pulls/pulls.h"
#include "ui/icons.h"
#include "ui/item_names.h"
#include "ui/widgets.h"
#include <algorithm>
#include <cstdio>
#include <format>
#include <imgui.h>
#include <imgui_internal.h>
#include <ranges>

namespace next {
namespace {

constexpr float kMostWidth = 1100;
constexpr float kTitleText = 20;
/// Lines of a file that are drawn, so that a file made by a program does not fill the page.
constexpr size_t kMostLines = 3000;

struct Look {
    const char* image;
    ImU32 tint;
    const char* text;
};

Look LookOf(PullChecks checks) {
    switch (checks) {
    case PullChecks::Green: return {icon::kCheck, color::kGreen, "Checks passed"};
    case PullChecks::Red: return {icon::kCircleX, color::kRed, "Checks failed"};
    case PullChecks::Running: return {icon::kClock, color::kGold, "Checks run"};
    default: return {icon::kMinus, color::kMuted, "No checks"};
    }
}

/// What the server says about the merge, for people.
std::string MergeText(const std::string& merge) {
    static const std::map<std::string, std::string> kTexts = {
        {"clean", "Can be merged"},
        {"has_hooks", "Can be merged"},
        {"mergeable", "Can be merged"},
        {"unstable", "Can be merged, with checks that did not pass"},
        {"dirty", "Has a conflict"},
        {"conflict", "Has a conflict"},
        {"behind", "Behind the target branch"},
        {"need_rebase", "Behind the target branch"},
        {"blocked", "The rules of the branch do not let it in yet"},
        {"not_approved", "Waits for an approval"},
        {"discussions_not_resolved", "Has open discussions"},
        {"ci_must_pass", "Waits for the checks"},
        {"ci_still_running", "Waits for the checks"},
        {"requested_changes", "Somebody asked for changes"},
        {"", "The server still looks if it can be merged"},
        {"unknown", "The server still looks if it can be merged"},
        {"unchecked", "The server still looks if it can be merged"},
        {"checking", "The server still looks if it can be merged"},
        {"preparing", "The server still looks if it can be merged"},
        {"approvals_syncing", "The server still looks if it can be merged"},
    };
    if (const auto found = kTexts.find(merge); found != kTexts.end()) return found->second;
    std::string words = merge;
    std::ranges::replace(words, '_', ' ');
    return "Cannot be merged yet: " + words;
}

/// Opens what somebody else wrote only when it is an address of the web, and never a file or a program.
void OpenOnWeb(App& app, const std::string& link) {
    if (link.starts_with("https://") || link.starts_with("http://")) OpenLink(app, link);
}

void DrawRow(App& app, const PullRequest& pull) {
    ImGui::PushID(pull.number);
    const float height = Px(metric::kRow) * 2, width = ImGui::GetContentRegionAvail().x;
    const ImVec2 from = ImGui::GetCursorScreenPos();
    const std::string document = std::string(kPullDocument) + pull.Key();
    const bool isPressed = ImGui::Selectable("##pull", app.HasDocument() && app.ActiveDocument()->file == document, 0, {0, height});
    NameItem(pull.title);
    const Look look = LookOf(pull.checks);
    Tooltip(std::format("{}\n{} into {}\n{}\n{}", pull.title, pull.branch, pull.target, look.text, MergeText(pull.merge)).c_str());
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float line = Px(metric::kRow), gap = (line - ImGui::GetFontSize()) * 0.5f, x = from.x + Px(metric::kMargin + metric::kTwistie), end = from.x + width - Px(24);
    const bool isNew = app.pulls.IsNew(pull);
    draw->AddText({from.x + Px(metric::kMargin), from.y + gap}, isNew ? color::kBlue : color::kMuted, isNew ? icon::kCircleDot : icon::kGitPullRequest);
    const auto text = [&](const std::string& words, float top, ImU32 tint) {
        ImGui::PushStyleColor(ImGuiCol_Text, tint);
        ImGui::RenderTextEllipsis(draw, {x, top}, {end, top + line}, end, words.c_str(), nullptr, nullptr);
        ImGui::PopStyleColor();
    };
    text(pull.title, from.y + gap, color::kText);
    text(std::format("#{} by {}", pull.number, pull.author), from.y + line + gap - Px(3), color::kFaint);
    if (pull.checks != PullChecks::None) draw->AddText({from.x + width - Px(20), from.y + gap}, look.tint, look.image);
    if (isPressed) app.OpenDocument(document);
    ImGui::PopID();
}

void Wrapped(const std::string& text, ImU32 tint) {
    ImGui::PushStyleColor(ImGuiCol_Text, tint);
    ImGui::TextWrapped("%s", text.c_str());
    NameItem(text);
    ImGui::PopStyleColor();
}

/// A path in a line of a diff, such as "a/src/main.cpp", without the letter before it. Empty for a file that is not there.
std::string PathIn(std::string_view text) {
    if (text.ends_with('\r')) text.remove_suffix(1);
    if (text.size() > 1 && text.front() == '"' && text.back() == '"') text = text.substr(1, text.size() - 2);
    return text == "/dev/null" ? "" : std::string(text.substr(std::min<size_t>(2, text.size())));
}

/// "-12,3" of a line with @@: the first line and how many. Without a number there is one line.
void ReadRange(std::string_view line, char mark, int& first, int& count) {
    count = 1;
    const size_t at = line.find(mark);
    if (at != std::string_view::npos) std::sscanf(std::string(line.substr(at + 1)).c_str(), "%d,%d", &first, &count);
}

} // namespace

// ─── The list ───────────────────────────────────────────────────────────────

void DrawPulls(App& app) {
    Pulls& pulls = app.pulls;
    if (pulls.Chosen().empty()) {
        if (TextButton(icon::kPlus, "Choose Repositories", true, -1)) app.OpenDocument(kRepositoriesDocument);
        return EmptyState(icon::kGitPullRequest, "No repository chosen", "Choose some to see their pull requests");
    }
    if (TextButton(icon::kSettings, "Repositories")) app.OpenDocument(kRepositoriesDocument);
    ImGui::SameLine();
    if (IconButton("refresh", icon::kRefreshCw, "Ask the servers now", false, !pulls.IsAsking())) pulls.Refresh();
    ImGui::BeginChild("##pulls");
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    for (const ForgeRepository& repository : pulls.Chosen()) {
        const auto problem = pulls.Problems().find(repository.Key());
        const auto count = std::ranges::count(pulls.List(), repository, &PullRequest::repository);
        if (!count && problem == pulls.Problems().end()) continue;
        ImGui::PushID(repository.Key().c_str());
        if (Section(std::format("{} ({})###repository", repository.path, count).c_str())) {
            if (problem != pulls.Problems().end()) Wrapped(problem->second, color::kRed);
            for (const PullRequest& pull : pulls.List())
                if (pull.repository == repository) DrawRow(app, pull);
        }
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    if (pulls.List().empty() && pulls.Problems().empty()) {
        if (pulls.Asked()) EmptyState(icon::kCheck, "Nothing waits for you", "Drafts are left out");
        else EmptyState(icon::kLoaderCircle, "Asking the servers", "");
    }
    ImGui::EndChild();
}

// ─── The page of one ────────────────────────────────────────────────────────

std::vector<ChangedFile> FilesOf(std::string_view diff) {
    std::vector<ChangedFile> files;
    int before = 0, after = 0, leftBefore = 0, leftAfter = 0; // the last two are lines of the part that are still to come
    while (!diff.empty()) {
        const size_t end = std::min(diff.find('\n'), diff.size());
        const std::string_view line = diff.substr(0, end);
        diff.remove_prefix(std::min(end + 1, diff.size()));
        if (line.starts_with('\\')) continue; // there is no new line at the end of the file
        if (leftBefore > 0 || leftAfter > 0) {
            const bool isAdded = line.starts_with('+'), isRemoved = line.starts_with('-');
            std::string text(line.substr(std::min<size_t>(1, line.size())));
            if (text.ends_with('\r')) text.pop_back();
            files.back().lines.push_back({isAdded ? DiffLine::Kind::Added : isRemoved ? DiffLine::Kind::Removed : DiffLine::Kind::Same, isAdded ? 0 : before, isRemoved ? 0 : after, std::move(text)});
            if (!isAdded) ++before, --leftBefore;
            if (!isRemoved) ++after, --leftAfter;
        } else if (line.starts_with("diff --git ")) {
            // A file without changed lines has its name only here, twice: "a/x b/x"
            const std::string_view names = line.substr(11);
            files.push_back({PathIn(names.substr(std::min(names.size(), names.size() / 2 + 1))), "", {}});
        } else if (files.empty()) {
            continue;
        } else if (line.starts_with("rename from ")) {
            files.back().from = line.substr(12);
        } else if (line.starts_with("rename to ")) {
            files.back().path = line.substr(10);
        } else if (line.starts_with("--- ") || line.starts_with("+++ ")) {
            if (const std::string path = PathIn(line.substr(4)); !path.empty()) files.back().path = path;
        } else if (line.starts_with("@@ ")) {
            ReadRange(line, '-', before, leftBefore), ReadRange(line, '+', after, leftAfter);
            if (!files.back().lines.empty()) files.back().lines.push_back({DiffLine::Kind::Gap, 0, 0, ""});
        }
    }
    return files;
}

void PullPage::DrawHead(App& app, const PullRequest& pull) {
    PushText(nullptr, kTitleText);
    Wrapped(pull.title, color::kText);
    ImGui::PopFont();
    Wrapped(std::format("{}#{} by {}: {} into {}, commit {}", pull.repository.path, pull.number, pull.author, pull.branch, pull.target, pull.commit.substr(0, 8)), color::kMuted);
    const Look look = LookOf(pull.checks);
    Wrapped(Labeled(look.image, look.text), look.tint);
    Wrapped(MergeText(pull.merge), color::kMuted);
    ImGui::Spacing();
    if (TextButton(icon::kExternalLink, "Open in the Browser")) OpenOnWeb(app, pull.url);
    ImGui::Spacing();
}

void PullPage::Draw(App& app) {
    const PullRequest* const found = app.pulls.Find(m_key);
    const std::optional<PullRequest> listed = found ? std::optional(*found) : std::nullopt; // a copy: what follows can read the list again
    if (listed) app.pulls.MarkSeen(*listed);
    if (listed && listed->commit != m_commit) { // the first time, and when somebody sent more
        m_commit = listed->commit;
        m_reading.Start([programs = app.pulls.Programs(), pull = *listed] { return ReadPull(programs, pull); });
    }
    if (std::optional<PullContent> content = m_reading.Take()) {
        m_content = std::move(*content);
        m_body = ReadMarkdown(m_content.body);
        m_files = FilesOf(m_content.diff);
    }
    if (!listed && !m_content.pull.number) return EmptyState(icon::kGitPullRequest, "Not in the list", "It was merged or closed, or its repository is not chosen any more");
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(24), Px(16)));
    ImGui::BeginChild("##pull", {0, 0}, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    const float width = std::min(ImGui::GetContentRegionAvail().x, Px(kMostWidth));
    DrawHead(app, listed ? *listed : m_content.pull);
    if (!listed) Wrapped("It is not open any more.", color::kGold);
    if (m_reading.IsWorking()) Muted("Reading the changes...");
    if (!m_content.problem.empty()) Wrapped(m_content.problem, color::kRed);
    m_page.Begin();
    m_page.StartPart(0);
    if (!m_body.empty()) OpenOnWeb(app, DrawMarkdown(m_page, m_body, width));
    else if (!m_reading.IsWorking() && m_content.problem.empty()) Muted("It has no description.");
    ImGui::Spacing();
    for (size_t i = 0; i < m_files.size(); ++i) {
        const ChangedFile& file = m_files[i];
        ImGui::PushID(static_cast<int>(i));
        const std::string name = (file.from.empty() ? "" : file.from + " -> ") + file.path;
        const bool isOpen = Section(std::format("{}  +{} -{}###file", name, CountOf(file.lines, DiffLine::Kind::Added), CountOf(file.lines, DiffLine::Kind::Removed)).c_str());
        NameItem(file.path);
        m_page.StartPart(static_cast<uint32_t>(i + 1));
        if (isOpen && file.lines.empty()) Muted("No lines to show: a new name, or a file that is not text");
        else if (isOpen) DrawDiff(m_page, "diff", file.lines, LanguageOf(file.path), kMostLines, width);
        ImGui::PopID();
    }
    m_page.End();
    ImGui::EndChild();
}

std::string PullPage::State() const {
    Json files = Json::array();
    for (const ChangedFile& file : m_files) files.push_back({file.path, CountOf(file.lines, DiffLine::Kind::Added), CountOf(file.lines, DiffLine::Kind::Removed)});
    return "\"pull\":" + OneLine({{"key", m_key}, {"commit", m_content.pull.commit}, {"body", m_content.body}, {"files", files}, {"problem", m_content.problem}, {"reading", m_reading.IsWorking()}});
}

// ─── The repositories ───────────────────────────────────────────────────────

void RepositoriesPage::Draw(App& app) {
    if (!m_hasAsked) m_hasAsked = true, m_reading.Start([programs = app.pulls.Programs()] { return ReadRepositories(programs); });
    if (std::optional<ForgeRepositories> known = m_reading.Take()) m_known = std::move(*known);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(24), Px(16)));
    ImGui::BeginChild("##repositories", {0, 0}, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    PushText(nullptr, kTitleText);
    ImGui::TextUnformatted("Repositories");
    ImGui::PopFont();
    Muted("You are told about each pull request that is ready in those that you choose. The editor asks through gh and glab, with your logins there.");
    ImGui::Spacing();
    SearchField("search", "Search", m_search, std::min(ImGui::GetContentRegionAvail().x, Px(420)));
    ImGui::SameLine();
    if (IconButton("again", icon::kRefreshCw, "Ask the servers again", false, !m_reading.IsWorking())) m_hasAsked = false;
    if (m_reading.IsWorking()) Muted("Asking the servers...");
    for (const std::string& problem : m_known.problems) Wrapped(problem, color::kGold);
    ImGui::Spacing();
    std::vector<ForgeRepository> shown = app.pulls.Chosen(); // first, also when a server does not tell them now
    std::ranges::copy_if(m_known.all, std::back_inserter(shown), [&](const ForgeRepository& each) { return !app.pulls.IsChosen(each); });
    for (const ForgeRepository& each : shown) {
        if (!Matches(each.Key(), m_search)) continue;
        bool isChosen = app.pulls.IsChosen(each);
        if (Checkbox(std::format("{}###{}", each.path, each.Key()).c_str(), &isChosen)) app.pulls.Choose(each, isChosen);
        ImGui::SameLine();
        Tinted(each.host.c_str(), color::kFaint);
    }
    ImGui::EndChild();
}

} // namespace next
