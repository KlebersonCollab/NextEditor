#include "app/app.h"
#include "agent/editor_agent.h"
#include "app/session.h"
#include "code/editor_code.h"
#include "platform/files.h"
#include "platform/host.h"
#include "platform/process.h"
#include "plugins/editor_plugins.h"
#include "rulebook/editor_learning.h"
#include "settings/editor_settings.h"
#include "terminal/terminal.h"
#include "ui/file_icons.h"
#include "ui/icons.h"
#include <algorithm>
#include <chrono>
#include <ctime>
#include <imgui.h>

namespace next {
namespace {

namespace fs = std::filesystem;

constexpr size_t kMaxToasts = 4;
constexpr size_t kMaxClosed = 20;

std::string ClockText() {
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    char text[16] = {};
    std::strftime(text, sizeof text, "%H:%M:%S", std::localtime(&now));
    return text;
}

template <typename T>
std::shared_ptr<Editor> Make(App& app) {
    return std::make_shared<T>(app);
}

/// The pages of the editor itself, by the name in their tab.
std::optional<Document> OwnDocument(const App& app, std::string_view name) {
    if (name == "Settings") return Document{"Settings", icon::kSettings, "Page", "", Make<SettingsEditor>, nullptr, {}};
    if (name == "Plugins") return Document{"Plugins", icon::kPuzzle, "Page", "", Make<PluginsEditor>, nullptr, {}};
    if (name == "Learning") return Document{"Learning", icon::kLightbulb, "Page", "", [](App& app) -> std::shared_ptr<Editor> { return std::make_shared<LearningEditor>(app.rulebook); }, nullptr, {}};
    if (name.starts_with(kAgentDocument) && app.chat.Find(name))
        return Document{std::string(name), icon::kBot, "Agent", "", [chat = std::string(name)](App&) -> std::shared_ptr<Editor> { return std::make_shared<AgentEditor>(chat); }, nullptr, {}};
    return {};
}

Document CodeDocument(const std::string& path) {
    return {path.substr(path.find_last_of('/') + 1), IconOf(path).image, "File", path, [path](App& app) { return std::make_shared<CodeEditor>(app, path); }, nullptr, {}};
}

} // namespace

App::App(Host& hostRef, fs::path root, fs::path opened) : host(hostRef), folder(std::move(opened)), m_root(std::move(root)) {
    host.SetTitle(HasFolder() ? ProjectName() + " - NextEditor" : "NextEditor");
    ssh.Open(*this); // before the first program starts, so that each one has its address
    if (HasFolder()) Log(LogLevel::Info, "Editor", "Folder " + PathText(folder) + " opened"), git.Open(folder);
    remote.Open(*this);
    plugins.OpenProject(*this); // they find the editor through the channel
    mods.Open(*this);
}

App::~App() = default;

// ─── The folder ─────────────────────────────────────────────────────────────

std::string App::ProjectName() const {
    if (!HasFolder()) return "NextEditor";
    return folder.has_filename() ? PathText(folder.filename()) : PathText(folder); // a drive has no name of its own
}

void App::OpenFolder(const fs::path& next) {
    Leave([next](App& app) {
        std::vector<std::string> arguments = app.updates.Carried();
        arguments.push_back(PathText(next));
        if (OpenProgram(OwnProgram(), arguments)) app.host.CloseNow();
        else app.Notify(LogLevel::Error, "Editor", "Another window of the editor could not be opened");
    });
}

fs::path App::Resolve(std::string_view path) const { return folder / PathFrom(std::string(path)); }

std::string App::Relative(const fs::path& file) const {
    if (!HasFolder()) return PathText(file);
    const fs::path inside = file.lexically_normal().lexically_relative(folder.lexically_normal());
    return inside.empty() || *inside.begin() == ".." ? PathText(file) : PathText(inside);
}

std::string App::ReadText(std::string_view path) const { return ReadFile(Resolve(path)); }

void App::ScanNow() {
    ++m_filesVersion;
    git.Refresh();
}

std::vector<std::string> App::Unsaved(const std::string& only) const {
    std::vector<std::string> names;
    for (const Document& document : documents)
        if (IsDirty(document) && (only.empty() || document.Name() == only)) names.push_back(document.Name());
    return names;
}

void App::Leave(std::function<void(App&)> then, const std::string& only) {
    if (Unsaved(only).empty()) then(*this);
    else leaving = Leaving{std::move(then), only};
}

void App::ToggleSide(SideView view) {
    if (panels.side && panels.view == view) panels.side = false;
    else ShowSide(view);
}

// ─── Frame ──────────────────────────────────────────────────────────────────

void App::WatchSettings() {
    Settings& settings = GetSettings();
    settings.Update(ImGui::GetTime(), !ImGui::IsAnyItemActive());
    std::string problems;
    for (const SettingLayer layer : {SettingLayer::Editor, SettingLayer::Project})
        if (!settings.Problem(layer).empty()) problems += PathText(settings.Path(layer)) + " cannot be read, so the values from before stay. ";
    if (problems != m_settingProblems && !problems.empty()) Notify(LogLevel::Error, "Settings", problems);
    m_settingProblems = problems;
}

void App::BeginFrame(float seconds) {
    WatchSettings();
    git.Update(ImGui::GetTime());
    ssh.Update(*this);
    pythonTools.Update(*this);
    ReadTerminals(*this);
    rulebook.Update(*this);
    updates.Update(ImGui::GetTime());
    chat.Update(*this);
    plugins.Update(*this, seconds);
    mods.Update(*this);
    if (const std::optional<fs::path> picked = pickedFolder.Take(); picked && !picked->empty()) OpenFolder(*picked);
    if (const std::optional<fs::path> picked = pickedFile.Take(); picked && !picked->empty()) OpenText(Relative(*picked));
    if (const std::vector<fs::path> dropped = host.TakeDropped(); !dropped.empty() && !chat.TakeDropped(*this, dropped))
        for (const fs::path& file : dropped) {
            std::error_code problem;
            if (!fs::is_directory(file, problem)) OpenText(Relative(file));
            else if (dropped.size() == 1) OpenFolder(file);
        }
    for (Toast& toast : toasts) toast.seconds -= seconds;
    std::erase_if(toasts, [](const Toast& toast) { return toast.seconds <= 0; });
}

// ─── Documents ──────────────────────────────────────────────────────────────

void App::AddDocument(Document document) {
    // A new tab goes beside the active one of its group, as in VS Code. A file opened while a chat is in front goes to the group of
    // the file worked on before, so that it does not cover the chat beside it.
    SettleGroups();
    if (const Document* front = ActiveDocument(); front && front->IsChat() && !document.IsChat())
        if (const Document* worked = chat.WorkedOn(*this)) activeGroup = worked->group;
    document.group = activeGroup;
    const size_t place = HasDocument() ? activeDocument + 1 : documents.size();
    documents.insert(documents.begin() + static_cast<std::ptrdiff_t>(place), std::move(document));
    Activate(place);
}

bool App::OpenMissing(const std::string& path) {
    AddDocument(CodeDocument(path));
    return true;
}

bool App::OpenDocument(std::string_view name) {
    const auto found = std::ranges::find_if(documents, [&](const Document& document) { return document.Name() == name; });
    if (found == documents.end()) {
        std::optional<Document> added = OwnDocument(*this, name);
        std::error_code problem;
        if (!added && fs::is_regular_file(Resolve(name), problem)) added = CodeDocument(std::string(name));
        if (!added) return false;
        AddDocument(std::move(*added));
    } else {
        Activate(static_cast<size_t>(found - documents.begin()));
    }
    selectDocumentTab = true;
    return true;
}

void App::OpenText(const std::string& path, int line) {
    if (!OpenDocument(path)) return Notify(LogLevel::Error, "Editor", path + " does not exist");
    if (CodeEditor* code = dynamic_cast<CodeEditor*>(ActiveEditor()); code && line > 0) code->GoToLine(line);
}

void App::CloseDocument(size_t index) {
    if (index >= documents.size()) return;
    const std::string name = documents[index].Name();
    Leave([name](App& app) {
        const auto found = std::ranges::find_if(app.documents, [&](const Document& document) { return document.Name() == name; });
        if (found == app.documents.end()) return;
        const size_t place = static_cast<size_t>(found - app.documents.begin());
        const int group = found->group;
        // The tab after it comes to the front of the group, or the one before when it was the last.
        const std::vector<size_t> tabs = app.TabsOf(group);
        const size_t at = static_cast<size_t>(std::ranges::find(tabs, place) - tabs.begin());
        if (GroupNode* node = FindGroup(app.groups, group); node && node->active == name)
            node->active = tabs.size() < 2 ? "" : app.documents[tabs[at + 1 < tabs.size() ? at + 1 : at - 1]].Name();
        if (found->IsChat()) app.chat.Close(name); // the conversation ends with its tab
        else app.m_closed.push_back(name);
        if (app.m_closed.size() > kMaxClosed) app.m_closed.erase(app.m_closed.begin());
        app.documents.erase(app.documents.begin() + static_cast<std::ptrdiff_t>(place));
        if (app.TabsOf(group).empty()) app.DropGroup(group);
        app.SettleGroups();
        app.selectDocumentTab = true;
    }, name);
}

void App::ReopenDocument() {
    while (!m_closed.empty()) {
        const std::string name = std::move(m_closed.back());
        m_closed.pop_back();
        if (OpenDocument(name)) return; // a file that is gone is left out
    }
}

void App::MoveDocument(size_t index, const std::string& path) {
    Document moved = CodeDocument(path);
    moved.kept = documents[index].kept;
    moved.group = documents[index].group;
    if (GroupNode* node = FindGroup(groups, moved.group); node && node->active == documents[index].Name()) node->active = moved.Name();
    if (const CodeEditor* code = dynamic_cast<const CodeEditor*>(documents[index].editor.get())) {
        const std::shared_ptr<CodeEditor> editor = std::make_shared<CodeEditor>(*this, path);
        editor->Restore(code->Keep());
        moved.editor = editor;
    }
    documents[index] = std::move(moved);
}

Editor* App::ActiveEditor() { return HasDocument() ? EditorOf(activeDocument) : nullptr; }

Editor* App::EditorOf(size_t index) {
    if (index >= documents.size()) return nullptr;
    Document& document = documents[index];
    if (!document.editor) {
        document.editor = document.create(*this);
        if (!document.kept.empty()) RestoreEditor(document.kept, *document.editor), document.kept.clear();
    }
    return document.editor.get();
}

// ─── Groups of tabs ─────────────────────────────────────────────────────────

std::vector<size_t> App::TabsOf(int group) const {
    std::vector<size_t> tabs;
    for (size_t i = 0; i < documents.size(); ++i)
        if (documents[i].group == group) tabs.push_back(i);
    return tabs;
}

void App::Activate(size_t index) {
    if (index >= documents.size()) return;
    activeGroup = documents[index].group;
    if (GroupNode* node = FindGroup(groups, activeGroup)) node->active = documents[index].Name();
    SettleGroups();
}

void App::FocusGroup(int group) {
    if (!FindGroup(groups, group)) return;
    activeGroup = group;
    SettleGroups();
}

int App::NewGroup(Side side) {
    SettleGroups();
    const int added = std::ranges::max(GroupsOf(groups)) + 1;
    SplitGroup(groups, activeGroup, added, side);
    ++groupsVersion;
    FocusGroup(added);
    return added;
}

void App::SplitActive(Side side) {
    SettleGroups();
    if (HasDocument() && TabsOf(activeGroup).size() > 1) return MoveTabToNewGroup(activeDocument, activeGroup, side);
    const bool isChat = HasDocument() && documents[activeDocument].IsChat();
    NewGroup(side);
    if (isChat) chat.New(), chat.Focus(*this);
}

void App::MoveTab(size_t index, int group, std::optional<size_t> before) {
    if (index >= documents.size() || !FindGroup(groups, group)) return;
    const int from = documents[index].group;
    // The group that it leaves shows the tab beside it, as when it closes.
    const std::vector<size_t> left = TabsOf(from);
    const size_t at = static_cast<size_t>(std::ranges::find(left, index) - left.begin());
    if (GroupNode* node = FindGroup(groups, from); node && node->active == documents[index].Name() && from != group)
        node->active = left.size() < 2 ? "" : documents[left[at + 1 < left.size() ? at + 1 : at - 1]].Name();
    Document moved = std::move(documents[index]);
    documents.erase(documents.begin() + static_cast<std::ptrdiff_t>(index));
    if (before && *before > index) --*before;
    moved.group = group;
    const std::vector<size_t> tabs = TabsOf(group);
    const size_t place = before && *before <= documents.size() ? *before : tabs.empty() ? documents.size() : tabs.back() + 1;
    documents.insert(documents.begin() + static_cast<std::ptrdiff_t>(place), std::move(moved));
    if (from != group && TabsOf(from).empty()) DropGroup(from);
    Activate(place);
    selectDocumentTab = true;
}

void App::MoveTabToNewGroup(size_t index, int beside, Side side) {
    if (index >= documents.size()) return;
    const std::string name = documents[index].Name();
    FocusGroup(beside);
    const int added = NewGroup(side);
    MoveTab(static_cast<size_t>(std::ranges::find(documents, name, &Document::Name) - documents.begin()), added);
}

void App::CloseGroup(int group) {
    const std::vector<size_t> tabs = TabsOf(group);
    if (tabs.empty()) return DropGroup(group), SettleGroups();
    for (size_t i = tabs.size(); i-- > 0;)
        if (!IsDirty(documents[tabs[i]])) CloseDocument(tabs[i]); // the person decides about the others in their tabs
}

void App::DropGroup(int group) {
    const std::vector<int> all = GroupsOf(groups);
    const auto at = std::ranges::find(all, group);
    if (all.size() < 2 || at == all.end()) return;
    const int beside = at == all.begin() ? all[1] : *(at - 1);
    RemoveGroup(groups, group);
    ++groupsVersion;
    if (activeGroup == group) activeGroup = beside;
    for (Document& document : documents)
        if (document.group == group) document.group = beside;
}

void App::SettleGroups() {
    const std::vector<int> all = GroupsOf(groups);
    if (!std::ranges::contains(all, activeGroup)) activeGroup = all.front();
    for (Document& document : documents)
        if (!std::ranges::contains(all, document.group)) document.group = activeGroup;
    for (const int group : all) {
        GroupNode& node = *FindGroup(groups, group);
        const std::vector<size_t> tabs = TabsOf(group);
        if (!std::ranges::any_of(tabs, [&](size_t tab) { return documents[tab].Name() == node.active; })) node.active = tabs.empty() ? "" : documents[tabs.front()].Name();
    }
    const std::string& active = FindGroup(groups, activeGroup)->active;
    const auto found = std::ranges::find_if(documents, [&](const Document& document) { return document.group == activeGroup && document.Name() == active; });
    activeDocument = static_cast<size_t>(found - documents.begin());
}

void App::FileSaved(const std::string& path) {
    plugins.FileSaved(*this, path);
    mods.FileSaved(path);
    ScanNow();
}

// ─── Messages ───────────────────────────────────────────────────────────────

void App::Log(LogLevel level, std::string source, std::string text, std::string file, int line) {
    constexpr const char* kLevels[] = {"info", "warning", "error"};
    WriteLog(kLevels[static_cast<int>(level)], source, text);
    log.push_back({ClockText(), level, std::move(source), std::move(text), std::move(file), line, m_messages++});
    const auto kept = static_cast<size_t>(GetSettings().Number("messages.kept"));
    if (log.size() > kept) log.erase(log.begin(), log.end() - static_cast<std::ptrdiff_t>(kept));
}

void App::Notify(LogLevel level, std::string source, std::string text, std::string file, int line) {
    toasts.push_back({level, text, GetSettings().Number("messages.seconds")});
    if (toasts.size() > kMaxToasts) toasts.erase(toasts.begin());
    Log(level, std::move(source), std::move(text), std::move(file), line);
}

} // namespace next
