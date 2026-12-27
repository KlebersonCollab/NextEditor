#include "rulebook/editor_learning.h"
#include "agent/draw_markdown.h"
#include "app/app.h"
#include "platform/files.h"
#include "platform/host.h"
#include "rulebook/rulebook.h"
#include "ui/icons.h"
#include "ui/item_names.h"
#include "ui/widgets.h"
#include <algorithm>
#include <charconv>
#include <filesystem>
#include <format>
#include <imgui.h>
#include <string_view>
#include <utility>

namespace next {
namespace {

constexpr float kListWidth = 380;
constexpr float kRowHeight = 44;
constexpr float kMostWide = 760;

struct Look {
    const char* icon;
    ImU32 tint;
};

Look LookOf(const Lesson& lesson) {
    if (lesson.kind == Lesson::Kind::Memory) return {icon::kFileText, color::kMuted};
    if (lesson.kind == Lesson::Kind::Reference) return {icon::kFlag, color::kBlue};
    if (lesson.isRetired) return {icon::kArchive, color::kFaint};
    if (lesson.cameBack) return {icon::kCircleAlert, color::kRed};
    return {icon::kLightbulb, lesson.isProven ? color::kGreen : color::kGold};
}

std::string Joined(const std::vector<std::string>& words) {
    std::string text;
    for (const std::string& word : words) text += (text.empty() ? "" : ", ") + word;
    return text;
}

/// What is known of a lesson, in one line.
std::string FactsOf(const Lesson& lesson) {
    std::vector<std::string> facts;
    if (lesson.kind == Lesson::Kind::Reference) facts.emplace_back("accepted result to start from");
    if (lesson.seen > 1) facts.push_back(std::format("seen {} times", lesson.seen));
    if (lesson.cameBack) facts.emplace_back("came back although its skill teaches it");
    else if (lesson.isPromoted) facts.emplace_back("in its skill");
    if (lesson.kind == Lesson::Kind::Lesson) facts.emplace_back(lesson.isProven ? "proven" : "not proven yet");
    if (lesson.isRetired) facts.emplace_back("no longer holds");
    return Joined(facts);
}

/// A row with two lines. Returns true when it is pressed.
bool Row(const char* id, Look look, const std::string& title, const std::string& detail, bool isChosen) {
    const ImVec2 from = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x, height = Px(kRowHeight);
    ImGui::PushID(id);
    const bool isPressed = ImGui::Selectable("##row", isChosen, 0, {0, height});
    NameItem(title);
    ImGui::PopID();
    const ImVec2 next = ImGui::GetCursorScreenPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddText({from.x + Px(metric::kMargin), from.y + Px(5)}, look.tint, look.icon);
    const float left = Px(metric::kMargin + metric::kIcon + 8);
    ImGui::SetCursorScreenPos({from.x + left, from.y + Px(4)});
    ClippedText(title.c_str(), width - left - Px(metric::kMargin), color::kText);
    PushText(nullptr, metric::kSmallText);
    ImGui::SetCursorScreenPos({from.x + left, from.y + Px(23)});
    ClippedText(detail.c_str(), width - left - Px(metric::kMargin), color::kFaint);
    ImGui::PopFont();
    ImGui::SetCursorScreenPos(next);
    return isPressed;
}

/// "Techniques: release (3), painting (2)", as the program says them.
template <typename Technique>
std::vector<Technique> TechniquesIn(std::string_view text) {
    constexpr std::string_view kStart = "Techniques: ";
    std::vector<Technique> techniques;
    if (!text.starts_with(kStart)) return techniques;
    text.remove_prefix(kStart.size());
    while (!text.empty()) {
        const size_t end = std::min(text.find(", "), text.size());
        const std::string_view each = text.substr(0, end);
        if (const size_t count = each.rfind(" ("); count != std::string_view::npos) {
            Technique& technique = techniques.emplace_back();
            technique.name = each.substr(0, count);
            std::from_chars(each.data() + count + 2, each.data() + each.size(), technique.lessons);
        }
        text.remove_prefix(std::min(end + 2, text.size()));
    }
    return techniques;
}

/// The text of a page without its head, which is for programs.
std::string_view BodyOf(std::string_view text) {
    const size_t from = text.find_first_not_of(" \t\r\n");
    if (from == std::string_view::npos) return {};
    text.remove_prefix(from);
    const bool isComment = text.starts_with("<!--");
    if (!isComment && !text.starts_with("---\n") && !text.starts_with("---\r\n")) return text;
    const std::string_view close = isComment ? "-->" : "\n---";
    const size_t end = text.find(close, 3);
    return end == std::string_view::npos ? text : text.substr(end + close.size());
}

} // namespace

std::string LearningEditor::State() const {
    return std::format("\"lessons\":{},\"techniques\":{},\"isReading\":{},\"chosen\":{}", m_lessons.size(), m_techniques.size(), m_reading.IsWorking() || m_asking.IsWorking(), Quoted(m_chosen));
}

void LearningEditor::Read(const App& app) {
    m_version = app.FilesVersion();
    m_textOf.clear();
    m_reading.Start([folder = app.folder] { return ReadLessons(folder); });
}

void LearningEditor::TakeAnswers() {
    if (std::optional<std::vector<Lesson>> lessons = m_reading.Take()) {
        m_lessons = std::move(*lessons);
        if (std::ranges::find(m_lessons, m_chosen, &Lesson::path) == m_lessons.end()) m_chosen.clear();
    }
    if (std::optional<std::vector<Technique>> techniques = m_asking.Take()) m_techniques = std::move(*techniques);
    if (std::optional<std::string> brief = m_briefing.Take()) m_brief = std::move(*brief);
}

void LearningEditor::Draw(App& app) {
    if (!app.HasFolder()) return EmptyState(icon::kLightbulb, "No folder is open", "Open a folder to see what its project learned");
    TakeAnswers();
    const bool isInstalled = m_rulebook.Now() == Rulebook::State::Installed;
    if (m_version != app.FilesVersion() && !m_reading.IsWorking()) Read(app);
    if (isInstalled && !m_wasInstalled && m_rulebook.Program().IsFound())
        m_asking.Start([program = m_rulebook.Program(), folder = app.folder] { return TechniquesIn<Technique>(AskRulebook(program, folder, {"learn", "brief"})); });
    m_wasInstalled = isInstalled;

    const float list = std::min(Px(kListWidth), ImGui::GetContentRegionAvail().x * 0.45f);
    if (ImGui::BeginChild("##list", {list, 0}, ImGuiChildFlags_AlwaysUseWindowPadding)) DrawList(app);
    ImGui::EndChild();
    ImGui::SameLine(0, 0);
    if (ImGui::BeginChild("##text", {0, 0}, ImGuiChildFlags_AlwaysUseWindowPadding)) DrawText(app);
    ImGui::EndChild();
}

void LearningEditor::DrawState(App& app) {
    using enum Rulebook::State;
    const Rulebook::State state = m_rulebook.Now();
    if (state == Installed) return Muted(m_rulebook.Program().IsFound() ? ("Rulebook " + m_rulebook.Program().version).c_str() : "This folder has the rulebook, this computer not");
    if (state == Looking || state == NoFolder) return Muted("Looking for the rulebook...");
    if (state == Installing) return Muted("Installing the rulebook...");
    ImGui::PushStyleColor(ImGuiCol_Text, state == Failed ? color::kRed : color::kMuted);
    if (state == NoProgram) ImGui::TextWrapped("This computer does not have the rulebook. To have it, run this in a terminal:");
    else ImGui::TextWrapped("%s", state == Missing ? "This folder has no rulebook" : m_rulebook.Reason().c_str());
    ImGui::PopStyleColor();
    if (state == NoProgram) {
        ImGui::TextUnformatted(kRulebookSetup);
        ImGui::SameLine();
        if (IconButton("copy", icon::kCopy, "Copy the command")) ImGui::SetClipboardText(kRulebookSetup);
        if (TextButton(icon::kRefreshCw, "Look again")) m_rulebook.Look(app);
    } else if (state != Refused && TextButton(icon::kDownload, state == Failed ? "Try again" : "Install", true)) m_rulebook.Install(app);
}

void LearningEditor::DrawList(App& app) {
    const int chosen = TabRow("lists", static_cast<int>(m_list), {"Lessons", "Techniques", "Memory"});
    if (chosen != static_cast<int>(m_list)) m_list = static_cast<List>(chosen), m_search.clear();
    ImGui::SameLine();
    AlignRight(Px(metric::kAction));
    if (IconButton("again", icon::kRefreshCw, "Read everything again", false, !m_reading.IsWorking())) m_version = -1, m_wasInstalled = false;
    SearchField("search", m_list == List::Memory ? "Search the memory" : m_list == List::Techniques ? "Search techniques" : "Search lessons", m_search, ImGui::GetContentRegionAvail().x);
    DrawState(app);
    ImGui::Spacing();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    if (ImGui::BeginChild("##rows")) m_list == List::Techniques ? DrawTechniques(app) : DrawLessons(app);
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

bool LearningEditor::Shows(const Lesson& lesson) const {
    if ((lesson.kind == Lesson::Kind::Memory) != (m_list == List::Memory)) return false;
    return Matches(lesson.title, m_search) || Matches(lesson.path, m_search) || Matches(Joined(lesson.subjects), m_search);
}

void LearningEditor::DrawLessons(App&) {
    std::vector<const Lesson*> shown;
    for (const Lesson& lesson : m_lessons)
        if (Shows(lesson)) shown.push_back(&lesson);
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(shown.size()), Px(kRowHeight));
    while (clipper.Step())
        for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
            const Lesson& lesson = *shown[static_cast<size_t>(row)];
            std::string detail = Joined(lesson.subjects);
            if (lesson.kind != Lesson::Kind::Memory) detail += (detail.empty() ? "" : "  /  ") + FactsOf(lesson);
            if (Row(lesson.path.c_str(), LookOf(lesson), lesson.title, detail, lesson.path == m_chosen)) m_chosen = lesson.path;
        }
    if (!shown.empty()) return;
    Muted(m_reading.IsWorking() ? "Reading..." : !m_search.empty() ? "None has these words" : m_list == List::Memory ? "No decision and no knowledge yet" : "No lesson yet. The agents write them down after a correction");
}

void LearningEditor::DrawTechniques(App& app) {
    bool isEmpty = true;
    for (const Technique& technique : m_techniques) {
        if (!Matches(technique.name, m_search)) continue;
        isEmpty = false;
        const std::string detail = technique.lessons == 1 ? "1 lesson" : std::format("{} lessons", technique.lessons);
        if (!Row(technique.name.c_str(), {icon::kHammer, color::kMuted}, technique.name, detail, technique.name == m_technique)) continue;
        m_technique = technique.name, m_brief.clear();
        m_briefing.Start([program = m_rulebook.Program(), folder = app.folder, name = technique.name] { return AskRulebook(program, folder, {"learn", "brief", name}); });
    }
    if (isEmpty) Muted(m_asking.IsWorking() ? "Asking the rulebook..." : !m_search.empty() ? "None has these words" : "No technique yet. It is a kind of work that has lessons");
}

void LearningEditor::DrawText(App& app) {
    if (m_list == List::Techniques) return DrawBrief();
    DrawLesson(app);
}

void LearningEditor::DrawBrief() {
    if (m_technique.empty()) return EmptyState(icon::kHammer, "No technique selected", "Choose one to see what an agent reads before that work");
    if (m_briefing.IsWorking()) return Muted("Asking the rulebook...");
    m_page.Begin();
    m_page.Draw({{.text = m_brief.empty() ? "The rulebook did not answer" : m_brief}}, std::min(ImGui::GetContentRegionAvail().x, Px(kMostWide)));
    m_page.End();
}

void LearningEditor::DrawLesson(App& app) {
    const auto found = std::ranges::find(m_lessons, m_chosen, &Lesson::path);
    if (found == m_lessons.end() || (found->kind == Lesson::Kind::Memory) != (m_list == List::Memory)) return EmptyState(icon::kLightbulb, "Nothing selected", "Choose one in the list");
    if (m_textOf != m_chosen) m_textOf = m_chosen, m_text = ReadMarkdown(BodyOf(app.ReadText(m_chosen))), m_page.Clear();
    const float width = std::min(ImGui::GetContentRegionAvail().x, Px(kMostWide));
    if (TextButton(icon::kFileText, "Open file")) app.OpenText(std::string(m_chosen));
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ClippedText(m_chosen.c_str(), width - ImGui::GetCursorPosX(), color::kFaint);
    if (const std::string facts = FactsOf(*found); !facts.empty()) Muted(facts.c_str());
    ImGui::Spacing();
    m_page.Begin();
    const std::string link = DrawMarkdown(m_page, m_text, width);
    m_page.End();
    if (link.empty()) return;
    if (link.starts_with("https://") || link.starts_with("http://")) {
        if (!app.host.IsHidden()) ImGui::GetPlatformIO().Platform_OpenInShellFn(ImGui::GetCurrentContext(), link.c_str());
        return;
    }
    // The others are files beside this one.
    const std::filesystem::path file = (app.Resolve(m_chosen).parent_path() / PathFrom(link.substr(0, link.find('#')))).lexically_normal();
    if (std::error_code problem; std::filesystem::is_regular_file(file, problem)) app.OpenText(app.Relative(file));
}

} // namespace next
