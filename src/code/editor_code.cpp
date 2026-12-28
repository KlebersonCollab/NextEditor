#include "code/editor_code.h"
#include "agent/diff.h"
#include "app/app.h"
#include "code/script_run.h"
#include "settings/settings.h"
#include "terminal/terminal.h"
#include "ui/icons.h"
#include "ui/widgets.h"
#include <algorithm>
#include <cstdlib>
#include <format>
#include <imgui_internal.h>
#include <imgui_stdlib.h>

namespace next {
namespace {

constexpr uintmax_t kMegabyte = 1024 * 1024;
constexpr uintmax_t kLargestFile = 50 * kMegabyte;
constexpr std::string_view kMark = "\xEF\xBB\xBF";
constexpr float kGoToWidth = 420;

/// Reads the program from the input and prints "line<tab>message" when its grammar is wrong.
constexpr const char* kPythonCheck = "import sys\n"
                                     "try: compile(sys.stdin.read(), 'file', 'exec')\n"
                                     "except SyntaxError as error: print(error.lineno, error.msg, sep='\\t')\n";

/// The bytes 0 are in no text of UTF-8, and at the start of almost any other file. The same look as git takes.
bool IsText(std::string_view bytes) {
    constexpr size_t kLooked = 8000;
    return !bytes.substr(0, kLooked).contains('\0');
}

bool IsPython(const Language& language) { return std::string_view(language.name) == "Python"; }

long long Letters(std::string_view text) {
    return std::ranges::count_if(text, [](char letter) { return (static_cast<unsigned char>(letter) & 0xC0) != 0x80; });
}

} // namespace

CodeEditor::CodeEditor(App& app, std::string path) : m_path(std::move(path)), m_language(LanguageOf(m_path)), m_view(m_buffer, m_language) { Load(app.Resolve(m_path)); }

// ─── The file ───────────────────────────────────────────────────────────────

std::string_view CodeEditor::TextOfDisk() const { return std::string_view(m_disk.Text()).substr(m_hasMark ? kMark.size() : 0); }

void CodeEditor::Load(const std::filesystem::path& file) {
    std::error_code missing;
    const uintmax_t size = std::filesystem::file_size(file, missing);
    if (!missing && size > kLargestFile) {
        m_refusal = "This file is too large to open";
        m_refusalDetail = std::format("It has {} MB. Files of up to {} MB can be edited", size / kMegabyte, kLargestFile / kMegabyte);
        return;
    }
    m_disk.Open(file);
    if (!IsText(m_disk.Text())) {
        m_refusal = "This file is not shown as text";
        m_refusalDetail = "It is binary, or in an encoding that is not supported";
        return;
    }
    m_hasMark = m_disk.Text().starts_with(kMark);
    m_hasReturns = m_disk.Text().contains("\r\n");
    m_hasTabs = m_disk.Text().starts_with('\t') || m_disk.Text().contains("\n\t");
    m_tab = IndentSize();
    m_buffer = TextBuffer(TextOfDisk());
}

void CodeEditor::Save(App& app) {
    if (!CanSave()) return app.Notify(LogLevel::Warning, "Code", File() + " was not saved: it is not open as text");
    const std::string text = (m_hasMark ? std::string(kMark) : "") + WithTabsOf(m_buffer.Text(), std::string(TextOfDisk()), m_tab);
    if (const std::string problem = m_disk.Write(text); !problem.empty()) return app.Notify(LogLevel::Warning, "Code", File() + " was not saved: " + problem);
    m_buffer.MarkSaved();
    app.Log(LogLevel::Info, "Code", File() + " saved");
    app.FileSaved(m_path);
}

void CodeEditor::FollowFile(App& app) {
    if (!CanSave() || !m_disk.HasChanged(ImGui::GetTime())) return;
    if (IsDirty()) return app.Notify(LogLevel::Warning, "Code", File() + " was changed by another program. Yours stays on the screen, and saving asks before it replaces that version");
    const TextBuffer before = m_buffer;
    Load(app.Resolve(m_path));
    if (!CanSave()) return void(m_buffer = TextBuffer(""));
    const std::string text = m_buffer.Text();
    m_buffer = before; // it keeps the undo and the place of the cursor
    m_buffer.ReplaceAll(text, "Change by another program");
    m_buffer.MarkSaved();
    app.Log(LogLevel::Info, "Code", File() + " was changed by another program and was read again");
}

CodeState CodeEditor::Keep() const {
    CodeState state{m_buffer.cursor, m_buffer.anchor, m_view.FirstLine(), {}, {}};
    if (IsDirty()) state.unsaved = m_buffer.Text(), state.version = m_disk.Version();
    return state;
}

void CodeEditor::Restore(const CodeState& state) {
    if (!CanSave()) return;
    if (state.unsaved && *state.unsaved != m_buffer.Text()) m_buffer.ReplaceAll(*state.unsaved, "Changes that were not saved");
    if (state.unsaved && state.version != m_disk.Version()) m_disk.ComesFromOlder();
    m_buffer.MoveTo(state.anchor, false);
    m_buffer.MoveTo(state.cursor, true);
    m_view.ScrollTo(std::clamp(state.scroll, 0.0f, static_cast<float>(m_buffer.Lines().size())));
}

// ─── Checks ─────────────────────────────────────────────────────────────────

void CodeEditor::BeginFrame(App& app, float seconds) {
    if (ImGui::GetFrameCount() > m_lastFrame + 1) m_view.Focus(); // the document has just come to the front
    m_lastFrame = ImGui::GetFrameCount();
    FollowFile(app);
    if (m_seenRevision != m_buffer.Revision()) m_quietSeconds = 0;
    if (m_seenRevision != m_buffer.Revision() || m_seenCursor != m_buffer.cursor || m_seenAnchor != m_buffer.anchor) m_selected = Letters(m_buffer.SelectedText());
    m_seenCursor = m_buffer.cursor, m_seenAnchor = m_buffer.anchor;
    m_seenRevision = m_buffer.Revision();
    m_quietSeconds += seconds;
    if (m_checkedRevision != m_buffer.Revision() && (m_checkedRevision < 0 || (GetSettings().On("code.check") && m_quietSeconds > GetSettings().Number("code.check-delay") / 1000))) Check();
    ReadPythonCheck();
    RefreshDiffMarks(app);
    m_problems = m_checked;
    for (const Plugin& plugin : app.plugins.all)
        if (plugin.errorPath == m_path && plugin.state == PluginState::Failed && plugin.errorLine > 0 && m_checked.empty()) m_problems.push_back({plugin.errorLine, plugin.error, "Plugin"});
    for (const Mod& mod : app.mods.all)
        if (mod.errorPath == m_path && mod.errorLine > 0 && m_checked.empty()) m_problems.push_back({mod.errorLine, mod.error, "Mod"});
}

void CodeEditor::Check() {
    m_checkedRevision = m_buffer.Revision();
    if (!IsPython(m_language)) return;
    static const std::filesystem::path python = FindPython();
    if (python.empty() || !m_python.Start(python, {"-X", "utf8", "-c", kPythonCheck})) return;
    m_python.SendAllAndClose(m_buffer.Text());
    m_pythonAnswer.clear();
}

void CodeEditor::ReadPythonCheck() {
    if (!m_python.Id()) return;
    const bool isRunning = m_python.IsRunning();
    for (const std::string& line : m_python.ReadLines()) m_pythonAnswer = line;
    if (isRunning) return;
    m_python.Kill();
    m_checked.clear();
    const size_t tab = m_pythonAnswer.find('\t');
    if (tab != std::string::npos) m_checked.push_back({std::atoi(m_pythonAnswer.c_str()), m_pythonAnswer.substr(tab + 1), "Python"});
}

const std::vector<Symbol>& CodeEditor::Symbols() const {
    if (std::exchange(m_symbolsRevision, m_buffer.Revision()) != m_buffer.Revision()) m_symbols = FindSymbols(m_language, m_buffer.Lines());
    return m_symbols;
}

std::string CodeEditor::Status() const {
    if (!CanSave()) return "";
    const Position cursor = m_buffer.cursor;
    const long long column = Letters(std::string_view(m_buffer.Lines()[static_cast<size_t>(cursor.line)]).substr(0, static_cast<size_t>(cursor.column))) + 1;
    const std::string selected = m_buffer.HasSelection() ? std::format(" ({} selected)", m_selected) : "";
    return std::format("Ln {}, Col {}{}    {}: {}    UTF-8{}    {}    {}", cursor.line + 1, column, selected, m_hasTabs ? "Tab Size" : "Spaces", IndentSize(), m_hasMark ? " with BOM" : "", m_hasReturns ? "CRLF" : "LF", m_language.name);
}

std::string CodeEditor::State() const {
    const Position cursor = m_buffer.cursor;
    return std::format("\"line\":{},\"column\":{},\"lines\":{},\"lineText\":{},\"problems\":{},\"firstProblem\":{},\"suggestions\":{},\"symbols\":{},\"refusal\":{},{}", cursor.line + 1, cursor.column + 1,
                       m_buffer.Lines().size(), Quoted(m_buffer.Lines()[static_cast<size_t>(cursor.line)]), m_problems.size(), Quoted(m_problems.empty() ? "" : m_problems.front().text),
                       m_view.Suggestions(), Symbols().size(), Quoted(m_refusal), ScriptState());
}

// ─── Drawing ────────────────────────────────────────────────────────────────

void CodeEditor::Run(App& app) {
    if (IsDirty()) Save(app);
    if (!IsDirty()) RunInTerminal(app, m_path);
}

/// The keys of this document, unless the person is typing in another part of the window.
void CodeEditor::TakeShortcuts(App& app) {
    const bool isTypingElsewhere = !ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && (ImGui::GetActiveID() || TerminalHasKeys());
    if (isTypingElsewhere) return;
    const auto pressed = [](int key) { return ImGui::Shortcut(ImGuiMod_Ctrl | key, ImGuiInputFlags_RouteGlobal); };
    if (pressed(ImGuiKey_F)) m_view.OpenFind(false);
    if (pressed(ImGuiKey_H)) m_view.OpenFind(true);
    if (pressed(ImGuiKey_G)) m_openGoTo = true;
    if (IsPython(m_language) && pressed(ImGuiKey_Enter)) Run(app);
}

/// Asks for a line, or a line and a column as "12:5", at the top of the document.
void CodeEditor::DrawGoToLine(ImVec2 top) {
    if (std::exchange(m_openGoTo, false)) ImGui::OpenPopup("##goto"), m_goTo.clear();
    ImGui::SetNextWindowPos(top, ImGuiCond_Always, {0.5f, 0});
    if (!ImGui::BeginPopup("##goto")) return;
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    {
        const FieldRow row;
        ImGui::SetNextItemWidth(Px(kGoToWidth));
        const bool isDone = ImGui::InputTextWithHint("##line", "Go to line", &m_goTo, ImGuiInputTextFlags_EnterReturnsTrue);
        if (const int line = std::atoi(m_goTo.c_str()); isDone && line > 0) {
            GoToLine(line);
            const size_t colon = m_goTo.find(':');
            const std::string_view text = m_buffer.Lines()[static_cast<size_t>(m_buffer.cursor.line)];
            size_t column = 0;
            for (int left = colon == std::string::npos ? 1 : std::atoi(m_goTo.c_str() + colon + 1); left > 1 && column < text.size(); --left)
                do ++column;
                while (column < text.size() && (static_cast<unsigned char>(text[column]) & 0xC0) == 0x80);
            m_buffer.MoveTo({m_buffer.cursor.line, static_cast<int>(column)}, false);
        }
        if (isDone) {
            ImGui::CloseCurrentPopup();
            for (const ImGuiKey key : {ImGuiKey_Enter, ImGuiKey_KeypadEnter}) ImGui::SetKeyOwner(key, ImGui::GetID("##goto"), ImGuiInputFlags_LockThisFrame); // the text has the keyboard again in this frame
        }
    }
    Muted(std::format("Current line: {}. Type a line number between 1 and {} to navigate to.", m_buffer.cursor.line + 1, m_buffer.Lines().size()).c_str());
    ImGui::EndPopup();
}

void CodeEditor::RefreshDiffMarks(App& app) {
    if (!CanSave()) return;
    if (!app.git.IsRepository()) {
        m_headText.reset();
        m_diffMarks = {};
        return;
    }
    const std::string& branch = app.git.State().branch;
    if (m_diffBranch != branch && !m_headReading.IsWorking()) {
        m_diffBranch = branch;
        const std::string rel = app.git.RelativePath(app.Resolve(m_path));
        if (!rel.empty()) {
            const std::filesystem::path root = app.git.State().root;
            m_headReading.Start([root, spec = "HEAD:" + rel] { return Git::ShowFile(root, spec); });
        }
    }
    if (std::optional<std::optional<std::string>> read = m_headReading.Take()) {
        m_headText = std::move(*read);
        m_diffRevision = -1;
    }
    if (!m_headText || m_diffRevision == m_buffer.Revision()) return;
    m_diffRevision = m_buffer.Revision();
    m_diffMarks = {};
    m_diffMarks.lines.assign(m_buffer.Lines().size(), LineChange::None);

    const std::vector<DiffLine> diff = DiffOf(*m_headText, m_buffer.Text());
    size_t i = 0;
    int lastAfterLine = 0; // 1-based line number of the last non-Removed line seen
    while (i < diff.size()) {
        if (diff[i].kind == DiffLine::Kind::Same) {
            lastAfterLine = diff[i].after;
            ++i;
            continue;
        }
        std::vector<int> addedLines;
        int removedCount = 0;
        while (i < diff.size() && diff[i].kind != DiffLine::Kind::Same) {
            if (diff[i].kind == DiffLine::Kind::Removed) ++removedCount;
            else if (diff[i].kind == DiffLine::Kind::Added) addedLines.push_back(diff[i].after);
            ++i;
        }
        const int modifiedCount = std::min(removedCount, static_cast<int>(addedLines.size()));
        for (int k = 0; k < modifiedCount; ++k) {
            const int idx = addedLines[static_cast<size_t>(k)] - 1;
            if (idx >= 0 && static_cast<size_t>(idx) < m_diffMarks.lines.size()) m_diffMarks.lines[static_cast<size_t>(idx)] = LineChange::Modified;
        }
        for (size_t k = static_cast<size_t>(modifiedCount); k < addedLines.size(); ++k) {
            const int idx = addedLines[k] - 1;
            if (idx >= 0 && static_cast<size_t>(idx) < m_diffMarks.lines.size()) m_diffMarks.lines[static_cast<size_t>(idx)] = LineChange::Added;
        }
        if (removedCount > static_cast<int>(addedLines.size())) {
            const int afterIdx = addedLines.empty() ? (lastAfterLine - 1) : (addedLines.back() - 1);
            m_diffMarks.deletedAfter.push_back(afterIdx);
        }
        if (!addedLines.empty()) lastAfterLine = addedLines.back();
    }
}

void CodeEditor::Draw(App& app) {
    if (!CanSave()) return EmptyState(icon::kFileText, m_refusal.c_str(), m_refusalDetail.c_str());
    ImGui::PushID(m_path.c_str());
    TakeShortcuts(app);
    const ImVec2 corner = ImGui::GetCursorScreenPos();
    DrawGoToLine({corner.x + ImGui::GetContentRegionAvail().x * 0.5f, corner.y + Px(metric::kGap)});
    if (m_view.Draw(m_problems, IsPython(m_language) ? "Run Python File  (Ctrl+Enter)" : nullptr, m_headText ? &m_diffMarks : nullptr)) Run(app);
    ImGui::PopID();
}

} // namespace next
