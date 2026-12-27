#include "app/app.h"
#include "code/editor_code.h"
#include "platform/files.h"
#include "platform/host.h"
#include "terminal/terminal.h"
#include "ui/icons.h"
#include "ui/widgets.h"
#include <algorithm>
#include <cstdlib>
#include <format>
#include <map>

namespace next {
namespace {

namespace fs = std::filesystem;

struct Root {
    const char* name;
    const char* path;
    bool open;
};
constexpr Root kRoots[] = {{"Game scripts", "editor/example/scripts", true},
                           {"Your plugins", "editor/example/plugins", true},
                           {"Official plugins", "editor/example/official", false},
                           {"Sample scripts", "sample/content/Scripts", false},
                           {"Engine", "runtime/engine", false},
                           {"Shaders", "runtime/shaders", false},
                           {"Tools", "scripts", false}};
constexpr size_t kMaxFound = 200;

struct Entry {
    std::string name;
    std::string path;
    bool isFolder = false;
};

/// Seconds that a folder already read stays as it is.
constexpr double kReadAgain = 2;

struct ExplorerState {
    std::string filter;
    double nextRead = 0;
    /// Folders already read. Each one is read when it is first opened.
    std::map<std::string, std::vector<Entry>> folders;
    std::vector<Entry> files;
};

bool IsText(const fs::path& file) {
    constexpr std::string_view kKnown[] = {".lua", ".cpp", ".h", ".hpp", ".c", ".hlsl", ".hlsli", ".py", ".json", ".md", ".txt", ".zig", ".ps1", ".uzmat", ".uzscene", ".uzproj", ".uzproject", ".uzprefab"};
    return std::ranges::find(kKnown, file.extension().string()) != std::end(kKnown);
}

const std::vector<Entry>& Read(App& app, ExplorerState& state, const std::string& folder) {
    const auto [slot, isNew] = state.folders.try_emplace(folder);
    if (!isNew) return slot->second;
    std::error_code problem;
    for (const auto& item : fs::directory_iterator(app.Resolve(folder), problem)) {
        const std::string name = PathText(item.path().filename());
        const bool isFolder = item.is_directory(problem);
        if (name.starts_with(".") || name == "__pycache__" || (!isFolder && !app.info && !IsText(item.path()))) continue;
        slot->second.push_back({name, folder.empty() ? name : folder + "/" + name, isFolder});
    }
    std::ranges::sort(slot->second, [](const Entry& a, const Entry& b) { return a.isFolder != b.isFolder ? a.isFolder : a.name < b.name; });
    return slot->second;
}

/// Every file under a folder, by the same rules.
void AddFiles(App& app, ExplorerState& state, const std::string& folder) {
    for (const Entry& entry : Read(app, state, folder))
        if (entry.isFolder) AddFiles(app, state, entry.path);
        else state.files.push_back(entry);
}

/// Every file of the project or of the roots, read when the person first searches.
const std::vector<Entry>& AllFiles(App& app, ExplorerState& state) {
    if (!state.files.empty()) return state.files;
    if (app.info) AddFiles(app, state, "");
    else
        for (const Root& root : kRoots) AddFiles(app, state, root.path);
    return state.files;
}

const char* IconOf(const std::string& name) { return name.ends_with(".json") ? icon::kBraces : name.ends_with(".md") || name.ends_with(".txt") ? icon::kFileText : icon::kFileCode; }

void DrawFile(App& app, const Entry& file, const std::string& current, bool showPath) {
    const bool opens = IsText(file.name) || file.name.starts_with(".");
    const bool isCurrent = file.path == current;
    const auto document = std::ranges::find(app.documents, file.path, &Document::path);
    const bool isUnsaved = document != app.documents.end() && app.IsDirty(*document);
    const ImU32 tint = !opens ? color::kFaint : isCurrent ? color::kAccent : isUnsaved || app.project.IsChanged(file.path) ? color::kGold : color::kText;
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanFullWidth;
    if (isCurrent) flags |= ImGuiTreeNodeFlags_Selected;
    TreeRow(file.path.c_str(), IconOf(file.name), (file.name + (isUnsaved ? "  *" : "")).c_str(), tint, flags);
    if (opens && ImGui::IsItemClicked()) app.OpenText(std::string(file.path));
    if (showPath || !opens) Tooltip(opens ? file.path.c_str() : "No editor opens this kind of file yet");
    if (BeginContextMenu()) {
        if (MenuEntry("Open", nullptr, nullptr, false, opens)) app.OpenText(std::string(file.path));
        if (MenuEntry("Copy path")) ImGui::SetClipboardText(file.path.c_str());
        if (app.info && MenuEntry("Show in the Explorer of Windows")) app.host.OpenFolder(app.Resolve(file.path).parent_path());
        ImGui::EndPopup();
    }
}

void DrawFolder(App& app, ExplorerState& state, const std::string& path, const std::string& current) {
    for (const Entry& entry : Read(app, state, path)) {
        if (!entry.isFolder) DrawFile(app, entry, current, false);
        else if (TreeRow(entry.path.c_str(), icon::kFolder, entry.name.c_str(), color::kText, ImGuiTreeNodeFlags_SpanFullWidth)) {
            DrawFolder(app, state, entry.path, current);
            ImGui::TreePop();
        }
    }
}

// ─── Output of a script ─────────────────────────────────────────────────────

struct TerminalLine {
    std::string text;
    ImU32 tint = color::kText;
    std::string path;
    int line = 0;
};

struct Terminal {
    ChildProcess process;
    std::string path;
    bool isPython = false;
    bool isRunning = false;
    double started = 0;
    int lastErrorLine = 0;
    std::vector<TerminalLine> lines;
    size_t drawn = 0;
};

Terminal& TheTerminal() {
    static Terminal terminal;
    return terminal;
}

/// Messages of the Lua child, or plain lines of Python.
void ReadTerminal(Terminal& terminal) {
    if (!terminal.isRunning) return;
    const bool isAlive = terminal.process.IsRunning();
    for (const std::string& line : terminal.process.ReadLines()) {
        if (terminal.isPython) {
            // '  File "<stdin>", line 3, in <module>'
            const size_t place = line.find("\", line ");
            if (place != std::string::npos) terminal.lastErrorLine = std::atoi(line.c_str() + place + 8);
            const bool isError = place != std::string::npos || line.starts_with("Traceback") || line.find("Error:") != std::string::npos;
            terminal.lines.push_back({line, isError ? color::kRed : color::kText, isError ? terminal.path : "", terminal.lastErrorLine});
            continue;
        }
        const std::vector<std::string> fields = SplitFields(line);
        if (fields.front() == "log" && fields.size() > 2) terminal.lines.push_back({fields[2], color::kText, "", 0});
        else if (fields.front() == "error" && fields.size() > 3) {
            const int number = std::atoi(fields[2].c_str());
            terminal.lines.push_back({std::format("{}:{}: {}", fields[1], number, fields[3]), color::kRed, terminal.path, number});
        }
    }
    if (isAlive) return;
    terminal.isRunning = false;
    const unsigned long code = terminal.process.ExitCode();
    const double seconds = ImGui::GetTime() - terminal.started;
    terminal.lines.push_back({code ? std::format("Ended with code {} after {:.2f} s", code, seconds) : std::format("Done in {:.2f} s", seconds), code ? color::kRed : color::kGreen, "", 0});
}

} // namespace

// ─── Explorer ───────────────────────────────────────────────────────────────

void DrawExplorer(App& app, const std::string& current, const char* title) {
    static ExplorerState state;
    if (BeginPanel(title, nullptr)) {
        SearchField("filter", "Search files by name", state.filter, -1);
        if (app.info && ImGui::GetTime() > state.nextRead) state.nextRead = ImGui::GetTime() + kReadAgain, state.folders.clear(), state.files.clear();
        ImGui::BeginChild("##files");
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Px(metric::kGap), 0));
        if (state.filter.empty() && app.info) {
            if (TreeRow("##project", "", app.ProjectName().c_str(), color::kText, ImGuiTreeNodeFlags_SpanFullWidth | ImGuiTreeNodeFlags_DefaultOpen)) {
                DrawFolder(app, state, "", current);
                ImGui::TreePop();
            }
        } else if (state.filter.empty()) {
            for (const Root& root : kRoots)
                if (TreeRow(root.path, "", root.name, color::kText, ImGuiTreeNodeFlags_SpanFullWidth | (root.open ? ImGuiTreeNodeFlags_DefaultOpen : 0))) {
                    DrawFolder(app, state, root.path, current);
                    ImGui::TreePop();
                }
        } else {
            size_t found = 0;
            for (const Entry& file : AllFiles(app, state))
                if (Matches(file.name, state.filter) && ++found <= kMaxFound) DrawFile(app, file, current, true);
            if (!found) EmptyState(icon::kSearch, "No file found", "Try part of the name");
        }
        ImGui::PopStyleVar();
        ImGui::EndChild();
    }
    ImGui::End();
}

void DrawOutline(CodeEditor& editor) {
    if (BeginPanel("Outline", nullptr)) {
        const int cursor = editor.Buffer().cursor.line;
        int inside = -1;
        for (const Symbol& symbol : editor.Symbols())
            if (symbol.line <= cursor) inside = symbol.line;
        for (const Symbol& symbol : editor.Symbols()) {
            ImGui::PushID(symbol.line);
            ImGui::Indent(Px(12) * static_cast<float>(symbol.depth) + 0.01f);
            if (ImGui::Selectable(Labeled(icon::kBraces, symbol.name).c_str(), symbol.line == inside)) editor.GoToLine(symbol.line + 1);
            ImGui::Unindent(Px(12) * static_cast<float>(symbol.depth) + 0.01f);
            ImGui::PopID();
        }
        if (editor.Symbols().empty()) EmptyState(icon::kBraces, "Nothing to list", "Functions and types of the file show up here");
    }
    ImGui::End();
}

void DrawProblems(App& app, CodeEditor& editor) {
    const std::string title = editor.Problems().empty() ? "Problems###Problems" : std::format("Problems ({})###Problems", editor.Problems().size());
    if (BeginPanel(title.c_str(), nullptr)) {
        const std::string_view language = editor.Speech().name;
        for (const CodeProblem& problem : editor.Problems()) {
            Tinted(icon::kCircleAlert, color::kRed);
            ImGui::SameLine();
            if (ImGui::Selectable(std::format("{}:{}   {}   ({})", editor.File(), problem.line, problem.text, problem.source).c_str())) app.OpenText(editor.Path(), problem.line);
        }
        if (!editor.Problems().empty()) {
        } else if (language == "Lua" || language == "Python") {
            EmptyState(icon::kCircleCheck, "No problems", "The file is checked while you type");
        } else {
            EmptyState(icon::kInfo, std::format("{} is not checked yet", language).c_str(), "It will use clangd for C++ and the compiler of the engine for shaders");
        }
    }
    ImGui::End();
}

// ─── Output of a script ─────────────────────────────────────────────────────

void RunInTerminal(App& app, const std::string& path, const std::string& text) {
    app.ShowBottom(BottomTab::Terminal);
    ShowScriptOutput();
    Terminal& terminal = TheTerminal();
    terminal.process.Kill();
    terminal.path = path;
    terminal.isPython = path.ends_with(".py");
    terminal.lines.clear();
    terminal.lastErrorLine = 0;
    terminal.started = ImGui::GetTime();
    const std::string file = path.substr(path.find_last_of('/') + 1);
    const fs::path python = terminal.isPython ? FindPython() : fs::path();
    terminal.isRunning = terminal.isPython ? !python.empty() && terminal.process.Start(python, {"-X", "utf8", "-u", "-"}) : terminal.process.Start(OwnProgram(), {"--child", "script"});
    if (!terminal.isRunning) {
        terminal.lines.push_back({terminal.isPython ? "Python was not found on this computer" : "The process could not be started", color::kRed, "", 0});
        return;
    }
    terminal.lines.push_back({std::format("Running {} in process {}", file, terminal.process.Id()), color::kMuted, "", 0});
    if (terminal.isPython) terminal.process.SendAllAndClose(text);
    else terminal.process.Send({"run", file, text});
    app.Log(LogLevel::Info, "Code", file + " started");
}

bool HasScriptOutput() { return !TheTerminal().lines.empty(); }
std::string ScriptName() { return TheTerminal().path.substr(TheTerminal().path.find_last_of('/') + 1); }
void ReadScriptOutput() { ReadTerminal(TheTerminal()); }

void DrawScriptOutput(App& app, float width) {
    Terminal& terminal = TheTerminal();
    ImGui::BeginChild("##output", {width, 0});
    if (terminal.isRunning && TextButton(icon::kCircleStop, "Stop")) {
        terminal.process.Kill();
        terminal.isRunning = false;
        terminal.lines.push_back({"Stopped", color::kGold, "", 0});
    }
    ImGui::BeginChild("##lines");
    PushText(GetFonts().mono, metric::kCodeText);
    for (const TerminalLine& line : terminal.lines) {
        Tinted(line.text.c_str(), line.tint);
        if (line.path.empty()) continue;
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked()) app.OpenText(std::string(line.path), line.line);
    }
    ImGui::PopFont();
    if (terminal.drawn != terminal.lines.size()) ImGui::SetScrollHereY(1);
    terminal.drawn = terminal.lines.size();
    ImGui::EndChild();
    ImGui::EndChild();
}

std::string TerminalState() {
    const Terminal& terminal = TheTerminal();
    return std::format("\"running\":{},\"terminal\":{},\"terminalLines\":{}", terminal.isRunning, Quoted(terminal.lines.empty() ? "" : terminal.lines.back().text), terminal.lines.size());
}

} // namespace next
