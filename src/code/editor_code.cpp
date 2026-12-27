#include "code/editor_code.h"
#include "app/app.h"
#include "ui/blocks.h"
#include "lua/child.h"
#include "ui/icons.h"
#include "settings/settings.h"
#include "ui/widgets.h"
#include <algorithm>
#include <cstdlib>
#include <format>
#include <imgui_internal.h>

namespace next {
namespace {

/// Seconds without typing before the file is checked.

/// Reads the program from the input and prints "line<tab>message" when its grammar is wrong.
constexpr const char* kPythonCheck = "import sys\n"
                                     "try: compile(sys.stdin.read(), 'file', 'exec')\n"
                                     "except SyntaxError as error: print(error.lineno, error.msg, sep='\\t')\n";

} // namespace

CodeEditor::CodeEditor(App& app, std::string path)
    : m_path(std::move(path)), m_language(LanguageOf(m_path)), m_buffer(app.project.ReadText(m_path)), m_view(m_buffer, m_language) {
    if (app.info) m_disk.Open(app.Resolve(m_path));
}

void CodeEditor::BuildLayout(ImGuiID space, ImVec2 size) {
    const Blocks blocks = SplitBlocks(space, size, Kind(), {.left = 280, .bottom = 230, .leftBelow = 0.34f});
    ImGui::DockBuilderDockWindow("Explorer###FilesCode", blocks.left);
    ImGui::DockBuilderDockWindow("Outline", blocks.leftBelow);
    ImGui::DockBuilderDockWindow("Problems###Problems", blocks.bottom);
    ImGui::DockBuilderDockWindow("###CodeView", blocks.center);
}

void CodeEditor::Save(App& app) {
    if (!app.info) app.SaveText(m_path, m_buffer.Text());
    else if (const std::string problem = m_disk.Write(WithTabsOf(m_buffer.Text(), m_disk.Text())); !problem.empty()) return app.Notify(LogLevel::Warning, "Code", File() + " was not saved: " + problem);
    m_buffer.MarkSaved();
    app.Log(LogLevel::Info, "Code", File() + " saved");
}

void CodeEditor::FollowFile(App& app) {
    if (!m_disk.HasChanged(ImGui::GetTime())) return;
    if (IsDirty()) return app.Notify(LogLevel::Warning, "Code", File() + " was changed by another program. Yours stays on the screen, and saving asks before it replaces that version");
    m_disk.Read();
    const Position cursor = m_buffer.cursor;
    m_buffer.ReplaceAll(m_disk.Text(), "Change by another program");
    m_buffer.MoveTo(m_buffer.Clamp(cursor), false);
    m_buffer.MarkSaved();
    app.Log(LogLevel::Info, "Code", File() + " was changed by another program and was read again");
}

// ─── Checks ─────────────────────────────────────────────────────────────────

void CodeEditor::BeginFrame(App& app, float seconds) {
    if (ImGui::GetFrameCount() > m_lastFrame + 1) m_view.Focus(); // the document has just come to the front
    m_lastFrame = ImGui::GetFrameCount();
    if (app.info) FollowFile(app);
    if (m_seenRevision != m_buffer.Revision()) m_quietSeconds = 0;
    m_seenRevision = m_buffer.Revision();
    m_quietSeconds += seconds;
    if (m_checkedRevision != m_buffer.Revision() && (m_checkedRevision < 0 || (GetSettings().On("code.check") && m_quietSeconds > GetSettings().Number("code.check-delay") / 1000))) Check(app);
    ReadPythonCheck();
    m_problems = m_checked;
    const auto error = app.scriptErrors.find(File());
    if (error != app.scriptErrors.end()) m_problems.push_back({error->second.line, error->second.text, "Game"});
    for (const Plugin& plugin : app.plugins.all)
        if (plugin.errorPath == m_path && plugin.state == PluginState::Failed && plugin.errorLine > 0 && m_checked.empty()) m_problems.push_back({plugin.errorLine, plugin.error, "Plugin"});
}

void CodeEditor::Check(App&) {
    m_checkedRevision = m_buffer.Revision();
    m_symbols = FindSymbols(m_language, m_buffer.Lines());
    const std::string_view name = m_language.name;
    if (name == "Lua") {
        m_checked.clear();
        // "orbit_preview.lua:12: 'end' expected near 'x'"
        const std::string message = CheckLua(m_buffer.Text(), File());
        const size_t place = message.find(".lua:");
        if (place != std::string::npos) {
            const size_t text = message.find(": ", place + 5);
            m_checked.push_back({std::atoi(message.c_str() + place + 5), text == std::string::npos ? message : message.substr(text + 2), "Lua"});
        }
    } else if (name == "Python") {
        static const std::filesystem::path python = FindPython();
        if (python.empty() || !m_python.Start(python, {"-X", "utf8", "-c", kPythonCheck})) return;
        m_python.SendAllAndClose(m_buffer.Text());
        m_pythonAnswer.clear();
    }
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

std::string CodeEditor::State() const {
    const Position cursor = m_buffer.cursor;
    return std::format("\"line\":{},\"column\":{},\"lines\":{},\"lineText\":{},\"problems\":{},\"firstProblem\":{},\"suggestions\":{},\"symbols\":{},{}", cursor.line + 1, cursor.column + 1,
                       m_buffer.Lines().size(), Quoted(m_buffer.Lines()[static_cast<size_t>(cursor.line)]), m_problems.size(), Quoted(m_problems.empty() ? "" : m_problems.front().text),
                       m_view.Suggestions(), m_symbols.size(), TerminalState());
}

// ─── Panels ─────────────────────────────────────────────────────────────────

void CodeEditor::Draw(App& app) {
    if (app.ShowsSide() && app.CurrentSide() == SideView::Files) DrawOutline(*this);
    if (app.ShowsBottom()) DrawProblems(app, *this);
    DrawCode(app);
}

void CodeEditor::DrawBar(App& app) {
    const std::string_view name = m_language.name;
    const std::string text = name == "Lua" || name == "Python" ? m_buffer.Text() : "";
    const bool isPlugin = std::ranges::any_of(app.plugins.all, [&](const Plugin& plugin) { return plugin.installed && m_path.starts_with(plugin.folder + "/"); });
    const bool isGameScript = text.find("function on_update") != std::string::npos || text.find("function on_start") != std::string::npos;
    const bool runKeys = ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Enter, ImGuiInputFlags_RouteGlobal);
    if (isPlugin) {
        const std::string label = IsDirty() ? "Save and restart the plugin" : "Restart the plugin";
        if (TextButton(icon::kRefreshCw, label.c_str()) || runKeys) Save(app);
    } else if (isGameScript) {
        const char* playing = app.IsPlayingHere() ? "Save into the running game" : "Save";
        if (TextButton(app.IsPlaying() ? icon::kSave : icon::kPlay, app.IsPlaying() ? playing : "Save and play") || runKeys) {
            Save(app);
            if (!app.IsPlaying()) app.Play();
        }
    } else if (!text.empty()) {
        if (TextButton(icon::kPlay, "Run") || runKeys) RunInTerminal(app, m_path, text);
        Tooltip("Runs in a process of its own  (Ctrl+Enter)");
    } else {
        Muted(m_language.name);
    }
    ImGui::SameLine();
    if (IconButton("find", icon::kSearch, "Find  (Ctrl+F), replace  (Ctrl+H)") || ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_F, ImGuiInputFlags_RouteGlobal)) m_view.OpenFind(false);
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_H, ImGuiInputFlags_RouteGlobal)) m_view.OpenFind(true);
    ImGui::SameLine();
    if (IconButton("goto", icon::kCornerDownRight, "Go to line  (Ctrl+G)") || ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_G, ImGuiInputFlags_RouteGlobal)) m_openGoTo = true;
    const Symbol* inside = nullptr;
    for (const Symbol& symbol : m_symbols)
        if (symbol.line <= m_buffer.cursor.line) inside = &symbol;
    if (!inside) return;
    ImGui::SameLine(0, Px(14));
    ImGui::AlignTextToFramePadding();
    Tinted(inside->name.c_str(), color::kCyan);
}

void CodeEditor::DrawGoToLine() {
    if (m_openGoTo) {
        ImGui::OpenPopup("##goto");
        m_goTo = m_buffer.cursor.line + 1;
        m_openGoTo = false;
    }
    if (!ImGui::BeginPopup("##goto")) return;
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(Px(160));
    if (ImGui::InputInt("Line", &m_goTo, 0, 0, ImGuiInputTextFlags_EnterReturnsTrue)) {
        GoToLine(m_goTo);
        ImGui::CloseCurrentPopup();
        for (const ImGuiKey key : {ImGuiKey_Enter, ImGuiKey_KeypadEnter}) ImGui::SetKeyOwner(key, ImGui::GetID("##goto"), ImGuiInputFlags_LockThisFrame); // the text has the keyboard again in this frame
    }
    ImGui::EndPopup();
}

void CodeEditor::DrawStatus() {
    const Position cursor = m_buffer.cursor;
    const std::string problems = m_problems.empty() ? Labeled(icon::kCircleCheck, "No problems") : Labeled(icon::kCircleAlert, std::to_string(m_problems.size()) + " to fix");
    Tinted(problems.c_str(), m_problems.empty() ? color::kMuted : color::kRed);
    ImGui::SameLine(0, Px(20));
    Muted(std::format("{}    UTF-8    4 spaces", m_language.name).c_str());
    std::string place = std::format("Line {}, column {}", cursor.line + 1, cursor.column + 1);
    if (m_buffer.HasSelection()) place = std::format("{} selected    ", m_buffer.SelectedText().size()) + place;
    ImGui::SameLine();
    AlignRight(ImGui::CalcTextSize(place.c_str()).x);
    Muted(place.c_str());
}

void CodeEditor::DrawCode(App& app) {
    if (BeginPanel("###CodeView", nullptr)) {
        ImGui::PushID(m_path.c_str());
        DrawBar(app);
        DrawGoToLine();
        const float status = ImGui::GetTextLineHeightWithSpacing();
        ImGui::BeginChild("##text", {0, -status});
        m_view.Draw(m_problems);
        ImGui::EndChild();
        DrawStatus();
        ImGui::PopID();
    }
    ImGui::End();
}

} // namespace next
