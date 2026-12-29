#include "plugins/plugins.h"
#include "app/app.h"
#include "app/commands.h"
#include "platform/files.h"
#include "platform/host.h"
#include "settings/settings.h"
#include "ui/icons.h"
#include "ui/widgets.h"
#include <algorithm>
#include <cstdlib>
#include <format>

namespace next {
namespace {

constexpr double kLookEvery = 1;
/// Python and its modules take long to start on a busy computer.
constexpr float kLongestStart = 30;
/// A frame longer than this was the editor's fault.
constexpr float kLongestFrame = 0.25f;

/// Between two drawings of a panel that nobody touched.
constexpr double kDrawEvery = 1;

/// The plugins of the open folder, one folder for each.
constexpr const char* kPluginFolder = ".nexteditor/plugins";

/// Folder with the plugins of a place, as the path of a document. Empty when there is no such place now.
std::string RootOf(const App& app, PluginPlace place) {
    if (place == PluginPlace::Folder) return app.HasFolder() ? kPluginFolder : "";
    const std::filesystem::path& settings = GetSettings().Path(SettingLayer::Editor);
    return settings.empty() ? "" : PathText(settings.parent_path() / "plugins");
}

float Number(const std::string& text) { return std::strtof(text.c_str(), nullptr); }

} // namespace

const char* StateName(const Plugin& plugin) {
    constexpr const char* kStates[] = {"off", "starting", "running", "failed"};
    return !plugin.isAllowed && plugin.state != PluginState::Failed ? "waiting" : kStates[static_cast<int>(plugin.state)];
}

bool AsksForMore(const std::vector<std::string>& asked, const std::vector<std::string>& given) {
    return std::ranges::any_of(asked, [&](const std::string& name) { return !std::ranges::contains(given, name); });
}

// ─── List ───────────────────────────────────────────────────────────────────

Plugin* Plugins::Find(std::string_view id) {
    const auto found = std::ranges::find(all, id, &Plugin::id);
    return found == all.end() ? nullptr : &*found;
}

void Plugins::OpenProject(App& app) {
    const std::filesystem::path& settings = GetSettings().Path(SettingLayer::Editor);
    m_permissions.Open(settings.empty() ? settings : settings.parent_path() / "allowed-plugins.json");
    Look(app);
}

void Plugins::Look(App& app) {
    if (ImGui::GetTime() < m_nextLook) return;
    m_nextLook = ImGui::GetTime() + kLookEvery;
    for (const PluginPlace place : {PluginPlace::Folder, PluginPlace::User}) {
        const std::string root = RootOf(app, place);
        if (root.empty()) continue;
        const std::vector<PluginFolder> folders = ReadPluginFolders(app.Resolve(root));
        std::erase_if(all, [&](const Plugin& plugin) { return plugin.place == place && std::ranges::none_of(folders, [&](const PluginFolder& folder) { return root + "/" + folder.name == plugin.folder; }); });
        for (const PluginFolder& folder : folders) Follow(app, folder, place);
    }
    std::ranges::sort(all, {}, &Plugin::name);
}

void Plugins::Follow(App& app, const PluginFolder& folder, PluginPlace place) {
    const std::string path = RootOf(app, place) + "/" + folder.name;
    const auto same = std::ranges::find(all, path, &Plugin::folder);
    Plugin* plugin = same == all.end() ? nullptr : &*same;
    if (plugin && plugin->filesVersion == folder.version) return;
    const PluginPackage& package = folder.package;
    if (const Plugin* taken = Find(package.id); taken && taken != plugin) {
        if (std::ranges::contains(m_doubled, path)) return;
        m_doubled.push_back(path);
        return app.Notify(LogLevel::Warning, "Plugins", std::format("{} was left out: {} has the same id, {}", path, taken->folder, package.id));
    }
    const bool isNew = !plugin;
    if (isNew) plugin = &all.emplace_back();
    const std::optional<bool> isOn = m_permissions.Of(app.Resolve(path));
    plugin->id = package.id;
    plugin->place = place;
    plugin->folder = path;
    plugin->path = path + "/" + package.entry;
    plugin->name = package.name;
    plugin->description = package.description;
    plugin->version = package.version;
    plugin->source = package.source;
    plugin->filesVersion = folder.version;
    plugin->permissions = package.permissions;
    plugin->given = m_permissions.Given(app.Resolve(path));
    const bool asksForMore = isOn && AsksForMore(plugin->permissions, plugin->given);
    plugin->isAllowed = isOn && !asksForMore;
    plugin->enabled = plugin->isAllowed && *isOn;
    if (!folder.problem.empty()) return Fail(app, *plugin, folder.problem, kPluginManifest);
    if (plugin->enabled && (!isNew || GetSettings().On("plugins.start"))) return Restart(app, *plugin);
    Stop(*plugin);
    plugin->enabled = false;
    plugin->error.clear();
    if (asksForMore) app.Notify(LogLevel::Info, "Plugins", plugin->name + " asks for more than you gave it, so it waits for you, in Plugins");
    else if (isNew && !plugin->isAllowed) app.Notify(LogLevel::Info, "Plugins", plugin->name + " waits for you to allow it, in Plugins");
}

void Plugins::Allow(App& app, const Plugin& plugin, std::optional<bool> isOn) {
    if (const std::string problem = m_permissions.Set(app.Resolve(plugin.folder), isOn, plugin.given); !problem.empty()) app.Notify(LogLevel::Warning, "Plugins", "What you allowed counts only until the editor closes: " + problem);
}

// ─── Adding and removing ────────────────────────────────────────────────────

std::string Plugins::FolderOf(const App& app, const std::string& id, PluginPlace place) const {
    if (const Plugin* known = Find(id)) return known->folder;
    const std::string root = RootOf(app, place);
    return root.empty() ? "" : root + "/" + id;
}

void Plugins::Remove(App& app, const std::string& id) {
    Plugin* plugin = Find(id);
    if (!plugin) return;
    plugin->process.Kill();
    const std::filesystem::path folder = app.Resolve(plugin->folder);
    if (const std::string problem = app.host.MoveToBin(folder); !problem.empty()) return app.Notify(LogLevel::Error, "Plugins", plugin->folder + " was not removed: " + problem);
    Allow(app, *plugin, std::nullopt);
    WritePluginSource(folder, "");
    app.Log(LogLevel::Info, "Plugins", plugin->name + " removed");
    all.erase(all.begin() + (plugin - all.data()));
}

bool Plugins::Add(App& app, const PluginPackage& package, PluginPlace place, bool isUpdate) {
    const std::string folder = FolderOf(app, package.id, place);
    if (folder.empty()) return app.Notify(LogLevel::Error, "Plugins", "Open a folder first"), false;
    // The new files are complete before the old ones leave.
    const std::filesystem::path target = app.Resolve(folder), arriving = target.parent_path() / (".arriving-" + package.id);
    std::error_code failure;
    std::filesystem::remove_all(arriving, failure);
    std::string problem = WritePlugin(arriving, package);
    Plugin* old = Find(package.id);
    const bool isOn = !isUpdate || !old || old->enabled;
    if (old) old->process.Kill();
    if (problem.empty()) problem = app.host.MoveToBin(target);
    if (problem.empty()) std::filesystem::rename(arriving, target, failure), problem = failure ? failure.message() : "";
    if (problem.empty()) problem = WritePluginSource(target, package.source);
    if (!problem.empty()) {
        std::filesystem::remove_all(arriving, failure);
        app.Notify(LogLevel::Error, "Plugins", std::format("{} was not written: {}", folder, problem));
        return false;
    }
    m_permissions.Set(target, isOn, package.permissions);
    if (old) old->filesVersion = 0;
    m_nextLook = 0;
    Look(app);
    if (Plugin* added = Find(package.id); added && isOn && !added->enabled && added->error.empty()) SetEnabled(app, *added, true); // the person asked for this one
    if (isUpdate) app.Log(LogLevel::Info, "Plugins", std::format("{} is version {} now", package.name, package.version));
    return true;
}

void Plugins::LookForVersions() {
    if (m_looking.IsWorking()) return;
    std::vector<std::string> repositories;
    for (const Plugin& plugin : all) // a folder of someone else can say anything about where its plugins come from
        if (plugin.isAllowed && RepositoryOf(plugin.source) == plugin.source && !plugin.source.empty() && !std::ranges::contains(repositories, plugin.source)) repositories.push_back(plugin.source);
    if (!repositories.empty()) m_looking.Start([github = github, repositories] { return github.ReadNewest(repositories); });
}

std::string Plugins::NewerOf(const Plugin& plugin) const {
    const auto found = m_newest.found.find(plugin.source);
    return found != m_newest.found.end() && found->second.id == plugin.id && IsNewerVersion(found->second.version, plugin.version) ? found->second.version : "";
}

std::string Plugins::Make(App& app, const std::string& name, PluginPlace place) {
    std::string problem;
    const std::optional<PluginPackage> package = MakePlugin(app.ProgramFile("plugin_template"), name, problem);
    if (!package) return problem;
    if (const Plugin* old = Find(package->id)) return std::format("{} has the id {} already", old->name, old->id);
    const std::string folder = FolderOf(app, package->id, place);
    if (std::error_code ignored; std::filesystem::exists(app.Resolve(folder), ignored)) return folder + " exists already";
    if (!Add(app, *package, place)) return "It could not be written. The log says why";
    app.OpenText(folder + "/" + package->entry);
    return "";
}

void ChoosePluginPlace(const App& app, PluginPlace& place) {
    if (!app.HasFolder()) return void(place = PluginPlace::User);
    if (ImGui::RadioButton("For this folder", place == PluginPlace::Folder)) place = PluginPlace::Folder;
    Tooltip("For everyone who works on it");
    ImGui::SameLine(0, Px(24));
    if (ImGui::RadioButton("For you", place == PluginPlace::User)) place = PluginPlace::User;
    Tooltip("In every folder of this computer");
}

// ─── Processes ──────────────────────────────────────────────────────────────

void Plugins::Restart(App& app, Plugin& plugin) {
    plugin.commands.clear();
    plugin.error.clear();
    plugin.errorPath.clear();
    plugin.errorLine = 0;
    plugin.isCalling = false;
    std::vector<std::string> opened;
    for (const PluginPanel& panel : plugin.panels)
        if (panel.open) opened.push_back(panel.title);
    plugin.panels.clear();
    for (const std::string& title : opened) plugin.panels.emplace_back(title, true);
    plugin.state = PluginState::Starting;
    plugin.waiting = 0;
    const std::filesystem::path python = FindPython();
    if (python.empty()) return Fail(app, plugin, "Python was not found on this computer");
    // -B leaves no folders with compiled files beside the code.
    if (!plugin.process.Start(python, {"-X", "utf8", "-u", "-B", PathText(app.ProgramFile("python/nexteditor_plugin.py"))}, app.folder)) return Fail(app, plugin, "The process could not be started");
    plugin.process.Send({"plugin", plugin.path.substr(plugin.folder.size() + 1), app.ReadText(plugin.path), PathText(app.Resolve(plugin.folder)), plugin.name});
}

void Plugins::SetEnabled(App& app, Plugin& plugin, bool enabled) {
    plugin.enabled = enabled;
    plugin.isAllowed = true;
    if (enabled) plugin.given = plugin.permissions; // the page shows them beside the button
    Allow(app, plugin, enabled);
    if (enabled) return Restart(app, plugin);
    Stop(plugin);
    app.Log(LogLevel::Info, "Plugins", plugin.name + " turned off");
}

void Plugins::Stop(Plugin& plugin) {
    plugin.process.Kill();
    plugin.state = PluginState::Off;
    plugin.commands.clear();
    plugin.panels.clear();
}

void Plugins::FileSaved(App&, const std::string& path) {
    if (!IsPluginCode(PathFrom(path))) return;
    for (Plugin& plugin : all)
        if (path.starts_with(plugin.folder + "/")) plugin.filesVersion = 0, m_nextLook = 0; // the next Update starts it again
}

void Plugins::Fail(App& app, Plugin& plugin, std::string message, const std::string& file, int line) {
    const std::string place = plugin.folder + "/" + file;
    std::error_code problem;
    const bool isOwn = !file.empty() && std::filesystem::is_regular_file(app.Resolve(place), problem);
    plugin.process.Kill();
    plugin.state = PluginState::Failed;
    plugin.error = std::move(message);
    plugin.errorPath = isOwn ? place : plugin.path;
    plugin.errorLine = line;
    plugin.commands.clear();
    app.Log(LogLevel::Error, "Plugins", plugin.errorPath + (line ? ":" + std::to_string(line) : "") + ": " + plugin.error, plugin.errorPath, line);
}

void Plugins::Update(App& app, float seconds) {
    Look(app);
    if (std::optional<NewestPlugins> newest = m_looking.Take()) m_newest = std::move(*newest);
    for (Plugin& plugin : all) {
        if (plugin.state != PluginState::Starting && plugin.state != PluginState::Running) continue;
        const bool isRunning = plugin.process.IsRunning();
        for (const std::string& line : plugin.process.ReadLines()) {
            Receive(app, plugin, SplitFields(line));
            if (plugin.state == PluginState::Failed) break;
        }
        if (plugin.state == PluginState::Failed) continue;
        if (plugin.waiting >= 0 && !plugin.isCalling) plugin.waiting += std::min(seconds, kLongestFrame);
        const float patience = std::max(GetSettings().Number("plugins.patience"), plugin.state == PluginState::Starting ? kLongestStart : 0);
        if (!isRunning) Fail(app, plugin, std::format("The process ended with code 0x{:08X}", plugin.process.ExitCode()));
        else if (plugin.waiting > patience) Fail(app, plugin, std::format("No answer for {:.0f} s, so it was ended", patience));
    }
}

void Plugins::Receive(App& app, Plugin& plugin, const std::vector<std::string>& fields) {
    const std::string& kind = fields.front();
    const auto field = [&](size_t i) { return i < fields.size() ? fields[i] : std::string(); };
    PluginPanel* drawing = nullptr;
    for (PluginPanel& panel : plugin.panels)
        if (panel.waiting) drawing = &panel;

    const auto isTaken = [&](const std::string& id) {
        return FindCommand(id) || std::ranges::any_of(all, [&](const Plugin& other) { return std::ranges::contains(other.commands, id, &PluginCommand::id); });
    };

    if (kind == "about") plugin.description = field(2).empty() ? plugin.description : field(2);
    else if (kind == "command") {
        if (isTaken(field(1))) app.Log(LogLevel::Warning, plugin.name, std::format("The command {} was left out: its id is taken", field(1)));
        else plugin.commands.push_back({field(1), field(2), field(3)});
    } else if (kind == "calling" || kind == "called") {
        plugin.isCalling = kind == "calling";
        if (plugin.waiting > 0) plugin.waiting = 0;
    } else if (kind == "panel") {
        if (std::ranges::find(plugin.panels, field(1), &PluginPanel::title) == plugin.panels.end()) plugin.panels.emplace_back(field(1));
    } else if (kind == "ready") {
        plugin.state = PluginState::Running;
        plugin.waiting = -1;
        app.Log(LogLevel::Info, "Plugins", plugin.name + " is running");
    } else if (kind == "error") {
        Fail(app, plugin, field(3), field(1), std::atoi(field(2).c_str()));
    } else if (kind == "log") {
        app.Log(field(1) == "warning" ? LogLevel::Warning : LogLevel::Info, plugin.name, field(2));
    } else if (kind == "widget" && drawing) {
        PluginWidget widget{field(1), field(2), field(3), 0, 0, 1};
        if (widget.kind == "slider") widget.value = Number(field(3)), widget.minimum = Number(field(4)), widget.maximum = Number(field(5));
        drawing->arriving.push_back(std::move(widget));
    } else if (kind == "drawn" || kind == "done") {
        plugin.waiting = -1;
        if (drawing && kind == "drawn") {
            drawing->widgets = std::move(drawing->arriving);
            drawing->arriving.clear();
            drawing->waiting = false;
        }
    } else {
        app.Log(LogLevel::Info, plugin.name, kind); // written by something that goes around print()
    }
}

bool Plugins::RunCommand(App&, std::string_view id) {
    for (Plugin& plugin : all) {
        if (plugin.state != PluginState::Running || std::ranges::find(plugin.commands, id, &PluginCommand::id) == plugin.commands.end()) continue;
        plugin.process.Send({"run", std::string(id)});
        plugin.waiting = 0;
        return true;
    }
    return false;
}

void Plugins::AskToDraw(Plugin& plugin, PluginPanel& panel) {
    std::vector<std::string> fields{"draw", panel.title, std::to_string(std::exchange(panel.pressed, 0))};
    for (const auto& [index, value] : panel.values) {
        fields.push_back(std::to_string(index));
        fields.push_back(std::to_string(value));
    }
    plugin.process.Send(fields);
    panel.waiting = true;
    panel.arriving.clear();
    panel.nextDraw = ImGui::GetTime() + kDrawEvery;
    plugin.waiting = 0;
}

void Plugins::DrawPanels(App&) {
    for (Plugin& plugin : all)
        for (PluginPanel& panel : plugin.panels)
            if (panel.open) Draw(plugin, panel);
}

void Plugins::Draw(Plugin& plugin, PluginPanel& panel) {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize({Px(300), Px(320)}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos({viewport->GetCenter().x - Px(150), viewport->GetCenter().y - Px(160)}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin(std::format("{}###{}/{}", panel.title, plugin.id, panel.title).c_str(), &panel.open, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse)) {
        for (size_t i = 0; i < panel.widgets.size(); ++i) {
            PluginWidget& widget = panel.widgets[i];
            const int number = static_cast<int>(i) + 1;
            ImGui::PushID(number);
            if (widget.kind == "text") ImGui::TextWrapped("%s", widget.label.c_str());
            else if (widget.kind == "value") ReadOnlyField(widget.label.c_str(), widget.text.c_str());
            else if (widget.kind == "button" && ImGui::Button(widget.label.c_str(), {-1, 0})) panel.pressed = number, panel.nextDraw = 0;
            else if (widget.kind == "slider") {
                FieldLabel(widget.label.c_str());
                if (ImGui::SliderFloat("##slider", &widget.value, widget.minimum, widget.maximum, "%.1f")) panel.values[number] = widget.value, panel.nextDraw = 0;
            }
            ImGui::PopID();
        }
        if (plugin.state == PluginState::Failed) EmptyState(icon::kCircleAlert, (plugin.name + " stopped").c_str(), "Open Plugins to see why and to start it again");
        if (plugin.state == PluginState::Running && !panel.waiting && ImGui::GetTime() >= panel.nextDraw) AskToDraw(plugin, panel);
    }
    ImGui::End();
}

} // namespace next
