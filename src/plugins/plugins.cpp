#include "plugins/plugins.h"
#include "app/app.h"
#include "app/commands.h"
#include "platform/files.h"
#include "platform/host.h"
#include "remote/operations.h"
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

/// The example that waits for the button Install.
constexpr std::string_view kExampleToInstall = "turn-tools";

/// Puts what a manifest says in a plugin, and leaves its state as it is.
void Describe(Plugin& plugin, const PluginPackage& package, const std::string& folder) {
    plugin.id = package.id;
    plugin.folder = folder;
    plugin.path = folder + "/" + package.entry;
    plugin.file = package.entry.substr(package.entry.rfind('/') + 1);
    plugin.language = package.entry.ends_with(".py") ? "Python" : "Lua";
    plugin.name = package.name;
    plugin.description = package.description;
    plugin.version = package.version;
    plugin.origin = package.origin;
    plugin.source = package.source;
}

Plugin FromPackage(const PluginPackage& package) {
    Plugin plugin;
    Describe(plugin, package, std::string(kPluginFolder) + "/" + package.id);
    return plugin;
}

float Number(const std::string& text) { return std::strtof(text.c_str(), nullptr); }

Property* FindProperty(Scene& scene, EntityId id, const std::string& component, const std::string& label) {
    Entity* entity = scene.Find(id);
    Component* target = entity ? entity->Find(component) : nullptr;
    if (!target || entity->locked) return nullptr;
    const auto found = std::ranges::find(target->properties, label, &Property::label);
    return found == target->properties.end() ? nullptr : &*found;
}

/// Carries out one request of a plugin on the scene. Returns false for a request that does not fit.
bool Carry(App& app, Scene& scene, const std::vector<std::string>& fields, EntityId& select) {
    const std::string& kind = fields.front();
    const EntityId id = fields.size() > 1 ? std::atoi(fields[1].c_str()) : kNoEntity;
    if (kind == "set" && fields.size() >= 7) {
        Property* property = FindProperty(scene, id, fields[2], fields[3]);
        if (!property) return false;
        for (size_t i = 0; i < 3; ++i)
            if (!fields[4 + i].empty()) property->number[i] = Number(fields[4 + i]);
        if (property->kind == PropertyKind::Toggle) property->on = fields[4] == "true" || Number(fields[4]) != 0;
        return true;
    }
    if (kind == "add" && fields.size() >= 6) {
        select = scene.Add(scene.entities.empty() ? kNoEntity : scene.entities.front().id, fields[2], fields[1]);
        if (Property* location = FindProperty(scene, select, "Transform", "Location")) location->number = {Number(fields[3]), Number(fields[4]), Number(fields[5])};
        return true;
    }
    Entity* entity = scene.Find(id);
    if (kind == "rename" && fields.size() >= 3 && entity && !entity->locked) return entity->name = fields[2], true;
    if (kind == "delete" && entity && !entity->locked) return scene.Remove(id), true;
    if (kind == "select" && entity) return select = id, true;
    if (kind == "run" && fields.size() >= 2) return RunCommand(app, fields[1]);
    return false;
}

/// The value of a request, which arrives as text: three of them, or one number, switch or text.
Json ValueOf(const std::vector<std::string>& fields) {
    if (!fields[5].empty() && !fields[6].empty()) return {Number(fields[4]), Number(fields[5]), Number(fields[6])};
    if (fields[4] == "true" || fields[4] == "false") return fields[4] == "true";
    char* end = nullptr;
    const float number = std::strtof(fields[4].c_str(), &end);
    return !fields[4].empty() && !*end ? Json(number) : Json(fields[4]);
}

/// A request as a change of the operation "edit". Nothing when it is not one.
Json ChangeOf(const std::vector<std::string>& fields) {
    const std::string& kind = fields.front();
    if (kind == "add" && fields.size() >= 6) return {{"do", "add"}, {"type", fields[1]}, {"name", fields[2]}, {"location", {Number(fields[3]), Number(fields[4]), Number(fields[5])}}};
    const Json entity = fields.size() > 1 ? std::atoi(fields[1].c_str()) : 0;
    if (kind == "set" && fields.size() >= 7) return {{"do", "set"}, {"entity", entity}, {"components", {{fields[2], {{fields[3], ValueOf(fields)}}}}}};
    if (kind == "rename" && fields.size() >= 3) return {{"do", "set"}, {"entity", entity}, {"name", fields[2]}};
    if (kind == "delete") return {{"do", "remove"}, {"entity", entity}};
    return nullptr;
}

/// Runs an operation of scripts and agents that answers at once.
Json Operate(App& app, const Plugin& plugin, std::string_view name, Json parameters) {
    const auto operation = std::ranges::find(RemoteOperations(), name, &RemoteOperation::name);
    RemoteCall call;
    call.client = plugin.name;
    call.parameters = std::move(parameters);
    return operation->run(app, call).value();
}

/// The same requests in a project, with the rules and messages of the operations. All of them happen, or none.
void CarryInProject(App& app, const Plugin& plugin, const std::vector<std::vector<std::string>>& requests, const std::string& title, const std::string& group) {
    Json changes = Json::array(), selected;
    size_t added = 0;
    for (const auto& request : requests) {
        if (request.front() == "select" && request.size() > 1) selected = std::atoi(request[1].c_str());
        Json change = ChangeOf(request);
        if (change.is_null()) continue;
        changes.push_back(std::move(change));
        if (request.front() == "add") added = changes.size();
    }
    try {
        if (!changes.empty()) {
            const Json made = Operate(app, plugin, "edit", {{"changes", std::move(changes)}, {"label", title}, {"group", group}});
            if (added && selected.is_null()) selected = made["entities"][added - 1];
        }
        if (!selected.is_null()) Operate(app, plugin, "select", {{"entity", selected}});
    } catch (const std::exception& problem) {
        app.Log(LogLevel::Warning, plugin.name, title + ": " + problem.what());
    }
    for (const auto& request : requests)
        if (request.front() == "run" && request.size() > 1 && !RunCommand(app, request[1])) app.Log(LogLevel::Warning, plugin.name, request[1] + " is not a command, or is not available now");
}

} // namespace

const char* StateName(const Plugin& plugin) {
    constexpr const char* kStates[] = {"off", "starting", "running", "failed"};
    if (!plugin.installed) return "available";
    return !plugin.isAllowed && plugin.state != PluginState::Failed ? "waiting" : kStates[static_cast<int>(plugin.state)];
}

// ─── List ───────────────────────────────────────────────────────────────────

Plugin* Plugins::Find(std::string_view id) {
    const auto found = std::ranges::find(all, id, &Plugin::id);
    return found == all.end() ? nullptr : &*found;
}

void Plugins::ReadExamples(App& app, const std::string& folder, PluginOrigin origin) {
    std::error_code failure;
    for (const auto& entry : std::filesystem::directory_iterator(app.Resolve(folder), failure)) {
        const std::string own = folder + "/" + entry.path().filename().string();
        std::string problem;
        std::optional<PluginPackage> package = ReadManifest(app.project.ReadText(own + "/" + kPluginManifest), problem);
        if (!package) {
            app.Log(LogLevel::Warning, "Plugins", own + ": " + problem);
            continue;
        }
        package->origin = origin;
        package->source = own;
        Plugin plugin;
        Describe(plugin, *package, own);
        plugin.isExample = true;
        plugin.installed = plugin.id != kExampleToInstall;
        all.push_back(std::move(plugin));
    }
}

void Plugins::LoadExamples(App& app) {
    ReadExamples(app, "editor/example/official", PluginOrigin::Official);
    ReadExamples(app, "editor/example/plugins", PluginOrigin::Zip);
    std::ranges::sort(all, {}, &Plugin::name);
    for (Plugin& plugin : all)
        if (plugin.installed && GetSettings().On("plugins.start")) Restart(app, plugin);
        else plugin.enabled = false;
}

// ─── The folder of a project ────────────────────────────────────────────────

void Plugins::OpenProject(App& app) {
    const std::filesystem::path& settings = GetSettings().Path(SettingLayer::Editor);
    m_permissions.Open(settings.empty() ? settings : settings.parent_path() / "allowed-plugins.json");
    Look(app);
}

void Plugins::Look(App& app) {
    if (ImGui::GetTime() < m_nextLook) return;
    m_nextLook = ImGui::GetTime() + kLookEvery;
    const std::vector<PluginFolder> folders = ReadPluginFolders(app.info->folder);
    std::vector<std::string> gone;
    for (const Plugin& plugin : all)
        if (plugin.installed && std::ranges::find(folders, plugin.folder, &PluginFolder::path) == folders.end()) gone.push_back(plugin.id);
    for (const std::string& id : gone) Drop(id);
    for (const PluginFolder& folder : folders) Follow(app, folder);
    std::ranges::sort(all, {}, &Plugin::name);
}

void Plugins::Follow(App& app, const PluginFolder& folder) {
    const auto same = std::ranges::find_if(all, [&](const Plugin& plugin) { return plugin.installed && plugin.folder == folder.path; });
    Plugin* plugin = same == all.end() ? nullptr : &*same;
    if (plugin && plugin->filesVersion == folder.version) return;
    Plugin* taken = Find(folder.package.id);
    if (taken && taken != plugin && taken->installed) {
        if (std::ranges::contains(m_doubled, folder.path)) return;
        m_doubled.push_back(folder.path);
        return app.Notify(LogLevel::Warning, "Plugins", std::format("{} was left out: {} has the same id, {}", folder.path, taken->folder, folder.package.id));
    }
    const bool isNew = !plugin;
    if (!plugin) plugin = taken ? taken : &all.emplace_back();
    const std::optional<bool> isOn = m_permissions.Of(app.Resolve(folder.path));
    Describe(*plugin, folder.package, folder.path);
    plugin->filesVersion = folder.version;
    plugin->installed = true;
    plugin->isAllowed = isOn.has_value();
    plugin->enabled = isOn.value_or(false);
    if (!folder.problem.empty()) return Fail(app, *plugin, folder.problem, kPluginManifest);
    if (plugin->enabled && (!isNew || GetSettings().On("plugins.start"))) return Restart(app, *plugin);
    plugin->enabled = false;
    plugin->state = PluginState::Off;
    plugin->error.clear();
    if (isNew && !plugin->isAllowed) app.Notify(LogLevel::Info, "Plugins", plugin->name + " is in the project and waits for you to allow it, in Plugins");
}

void Plugins::Drop(const std::string& id) {
    Plugin* plugin = Find(id);
    if (!plugin) return;
    const bool isListed = official && std::ranges::contains(official->plugins, id, &PluginPackage::id);
    if (plugin->origin != PluginOrigin::Official || (!isListed && !plugin->isExample)) return void(std::erase_if(all, [&](const Plugin& other) { return other.id == id; }));
    plugin->process.Kill();
    plugin->state = PluginState::Off;
    plugin->installed = false;
    plugin->newer.clear();
    plugin->error.clear();
    plugin->commands.clear();
    plugin->panels.clear();
}

void Plugins::Allow(App& app, const Plugin& plugin, std::optional<bool> isOn) {
    if (!app.info) return;
    if (const std::string problem = m_permissions.Set(app.Resolve(plugin.folder), isOn); !problem.empty()) app.Notify(LogLevel::Warning, "Plugins", "What you allowed counts only until the editor closes: " + problem);
}

// ─── Adding and removing ────────────────────────────────────────────────────

void Plugins::ReadOfficial() {
    if (!m_reading.IsWorking()) m_reading.Start([github = github] { return github.ReadOfficial(); });
}

void Plugins::Install(App& app, Plugin& plugin) {
    plugin.downloadProblem.clear();
    if (!plugin.isExample) return plugin.download.Start([github = github, source = plugin.source] { return github.Download(source); });
    plugin.installed = plugin.enabled = true;
    Restart(app, plugin);
}

void Plugins::Remove(App& app, const std::string& id) {
    Plugin* plugin = Find(id);
    if (!plugin) return;
    if (app.info) {
        plugin->process.Kill();
        if (const std::string problem = app.host.MoveToBin(app.Resolve(plugin->folder)); !problem.empty()) return app.Notify(LogLevel::Error, "Plugins", plugin->folder + " was not removed: " + problem);
        Allow(app, *plugin, std::nullopt);
        WritePluginSource(app.info->folder, plugin->folder, "");
    }
    app.Log(LogLevel::Info, "Plugins", plugin->name + " removed");
    Drop(id);
}

std::string Plugins::WhyNot(const PluginPackage& package) const {
    const Plugin* old = Find(package.id);
    if (!old || package.origin == PluginOrigin::Official || old->origin != PluginOrigin::Official) return "";
    return std::format("The id {} belongs to the official plugin {}. Choose another one in {}", package.id, old->name, kPluginManifest);
}

bool Plugins::Add(App& app, const PluginPackage& package) {
    if (!WhyNot(package).empty()) return false;
    Plugin* slot = Find(package.id);
    if (!app.info) {
        Plugin plugin = FromPackage(package);
        plugin.installed = true;
        for (const auto& [name, text] : package.files) app.project.SaveText(plugin.folder + "/" + name, text);
        if (!slot) slot = &all.emplace_back();
        *slot = std::move(plugin);
        Restart(app, *slot);
        std::ranges::sort(all, {}, &Plugin::name);
        return true;
    }
    // The new files are complete before the old ones leave.
    const std::string folder = slot && slot->installed ? slot->folder : std::string(kPluginFolder) + "/" + package.id;
    const std::filesystem::path place = app.Resolve(folder), arriving = app.Resolve(std::string(kPluginFolder) + "/.arriving-" + package.id);
    std::error_code failure;
    std::filesystem::remove_all(arriving, failure);
    std::string problem = WritePlugin(arriving, package);
    if (slot) slot->process.Kill();
    if (problem.empty()) problem = app.host.MoveToBin(place);
    if (problem.empty()) std::filesystem::rename(arriving, place, failure), problem = failure ? failure.message() : "";
    if (problem.empty()) problem = WritePluginSource(app.info->folder, folder, package.source);
    if (!problem.empty()) {
        std::filesystem::remove_all(arriving, failure);
        app.Notify(LogLevel::Error, "Plugins", std::format("{} was not written: {}", folder, problem));
        return false;
    }
    m_permissions.Set(place, true);
    if (slot) slot->filesVersion = 0, slot->newer.clear();
    m_nextLook = 0;
    Look(app);
    if (Plugin* added = Find(package.id); added && !added->enabled && added->error.empty()) SetEnabled(app, *added, true); // the person asked for this one
    return true;
}

std::string Plugins::Make(App& app, const std::string& name, bool isPython) {
    std::string problem;
    const std::optional<PluginPackage> package = MakePlugin(app.EngineFile("editor/plugin_template"), name, isPython, problem);
    if (!package) return problem;
    if (const Plugin* old = Find(package->id)) return std::format("{} has the id {} already", old->name, old->id);
    const std::string folder = std::string(kPluginFolder) + "/" + package->id;
    if (std::error_code ignored; std::filesystem::exists(app.Resolve(folder), ignored)) return folder + " exists already";
    if (!Add(app, *package)) return "It could not be written. The log says why";
    app.OpenText(folder + "/" + package->entry);
    return "";
}

void Plugins::ReceiveDownloads(App& app) {
    if (std::optional<OfficialList> list = m_reading.Take()) {
        for (const PluginPackage& package : list->plugins) {
            Plugin* known = Find(package.id);
            if (!known) all.push_back(FromPackage(package));
            else if (known->installed && known->source == package.source && known->version != package.version) known->newer = package.version;
        }
        std::ranges::sort(all, {}, &Plugin::name);
        official = std::move(list);
    }
    std::vector<PluginPackage> ready;
    for (Plugin& plugin : all) {
        std::optional<PluginDownload> result = plugin.download.Take();
        if (!result) continue;
        if (result->package && result->package->id != plugin.id) result->problem = "The repository changed its id. Read the list again";
        plugin.downloadProblem = result->problem;
        if (result->problem.empty()) ready.push_back(std::move(*result->package));
        else app.Log(LogLevel::Error, "Plugins", plugin.name + ": " + result->problem);
    }
    for (const PluginPackage& package : ready) Add(app, package);
}

// ─── Processes ──────────────────────────────────────────────────────────────

void Plugins::Restart(App& app, Plugin& plugin) {
    plugin.commands.clear();
    plugin.requests.clear();
    plugin.error.clear();
    plugin.errorPath.clear();
    plugin.errorLine = 0;
    plugin.isCalling = false;
    std::vector<std::string> opened;
    for (const PluginPanel& panel : plugin.panels)
        if (panel.open) opened.push_back(panel.title);
    plugin.panels.clear();
    for (const std::string& title : opened) plugin.panels.push_back({title, true, {}, {}, {}, false, -1});
    plugin.state = PluginState::Starting;
    plugin.waiting = 0;
    bool started = false;
    if (plugin.language == "Python") {
        const std::filesystem::path python = FindPython();
        if (python.empty()) return Fail(app, plugin, "Python was not found on this computer");
        // -B leaves no folders with compiled files in the project.
        started = plugin.process.Start(python, {"-X", "utf8", "-u", "-B", PathText(app.EngineFile("editor/python/nexteditor_plugin.py"))}, app.Resolve(""));
    } else {
        started = plugin.process.Start(OwnProgram(), {"--child", "plugin"}, app.Resolve(""));
    }
    if (!started) return Fail(app, plugin, "The process could not be started");
    plugin.process.Send({"plugin", plugin.path.substr(plugin.folder.size() + 1), app.project.ReadText(plugin.path), plugin.folder, plugin.name});
}

void Plugins::SetEnabled(App& app, Plugin& plugin, bool enabled) {
    plugin.enabled = enabled;
    plugin.isAllowed = true;
    Allow(app, plugin, enabled);
    if (enabled) return Restart(app, plugin);
    plugin.process.Kill();
    plugin.state = PluginState::Off;
    plugin.commands.clear();
    plugin.panels.clear();
    app.Log(LogLevel::Info, "Plugins", plugin.name + " turned off");
}

void Plugins::FileSaved(App& app, const std::string& path) {
    for (Plugin& plugin : all)
        if (plugin.path == path && plugin.installed && plugin.enabled) Restart(app, plugin);
}

void Plugins::Fail(App& app, Plugin& plugin, std::string message, const std::string& file, int line) {
    const std::string place = plugin.folder + "/" + file;
    std::error_code problem;
    const bool isOwn = app.info && !file.empty() && std::filesystem::is_regular_file(app.Resolve(place), problem);
    plugin.process.Kill();
    plugin.state = PluginState::Failed;
    plugin.error = std::move(message);
    plugin.errorPath = isOwn ? place : plugin.path;
    plugin.errorLine = line;
    plugin.commands.clear();
    plugin.requests.clear();
    app.Log(LogLevel::Error, "Plugins", (app.info ? plugin.errorPath : plugin.file) + (line ? ":" + std::to_string(line) : "") + ": " + plugin.error, plugin.errorPath, line);
}

void Plugins::Update(App& app, float seconds) {
    ReceiveDownloads(app);
    if (app.info) Look(app);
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
        if (std::ranges::find(plugin.panels, field(1), &PluginPanel::title) == plugin.panels.end()) plugin.panels.push_back({field(1), false, {}, {}, {}, false, -1});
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
        Apply(app, plugin, field(1), field(2));
    } else {
        plugin.requests.push_back(fields);
    }
}

/// Everything that a plugin asked for in one go is one step of undo.
void Plugins::Apply(App& app, Plugin& plugin, const std::string& title, const std::string& group) {
    const std::vector<std::vector<std::string>> requests = std::move(plugin.requests);
    plugin.requests.clear();
    if (requests.empty()) return;
    if (app.info) return CarryInProject(app, plugin, requests, title, group);
    EntityId select = kNoEntity;
    int refused = 0;
    const bool changes = std::ranges::any_of(requests, [](const auto& r) { return r.front() != "select" && r.front() != "run"; });
    const auto carry = [&](Scene& scene) {
        for (const auto& request : requests) refused += Carry(app, scene, request, select) ? 0 : 1;
    };
    if (changes) app.Edit(title, carry);
    else carry(app.scene);
    if (select != kNoEntity) app.Select(select, true);
    if (refused) app.Log(LogLevel::Warning, plugin.name, std::format("{} of {} requests did not fit: the entity is gone, locked or has no such value", refused, requests.size()));
}

void Plugins::SendScene(App& app, Plugin& plugin) {
    plugin.process.Send({"scene", std::to_string(app.selection)});
    for (const Entity& entity : app.scene.entities) {
        std::vector<std::string> fields{"entity", std::to_string(entity.id), entity.name, entity.type, std::to_string(entity.parent)};
        const auto transform = std::ranges::find(entity.components, "Transform", &Component::name);
        for (size_t part = 0; part < 2; ++part)
            for (size_t axis = 0; axis < 3; ++axis)
                fields.push_back(transform == entity.components.end() ? "0" : std::to_string(transform->properties[part].number[axis]));
        plugin.process.Send(fields);
    }
}

bool Plugins::RunCommand(App& app, std::string_view id) {
    for (Plugin& plugin : all) {
        if (plugin.state != PluginState::Running || std::ranges::find(plugin.commands, id, &PluginCommand::id) == plugin.commands.end()) continue;
        SendScene(app, plugin);
        plugin.process.Send({"run", std::string(id)});
        plugin.waiting = 0;
        return true;
    }
    return false;
}

void Plugins::AskToDraw(App& app, Plugin& plugin, PluginPanel& panel, int pressed) {
    SendScene(app, plugin);
    std::vector<std::string> fields{"draw", panel.title, std::to_string(pressed)};
    for (const auto& [index, value] : panel.values) {
        fields.push_back(std::to_string(index));
        fields.push_back(std::to_string(value));
    }
    plugin.process.Send(fields);
    panel.waiting = true;
    panel.arriving.clear();
    panel.drawnRevision = app.SceneVersion();
    plugin.waiting = 0;
}

void Plugins::DrawPanels(App& app) {
    for (Plugin& plugin : all)
        for (PluginPanel& panel : plugin.panels)
            if (panel.open) Draw(app, plugin, panel);
}

void Plugins::Draw(App& app, Plugin& plugin, PluginPanel& panel) {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize({Px(300), Px(320)}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos({viewport->GetCenter().x - Px(150), viewport->GetCenter().y - Px(160)}, ImGuiCond_FirstUseEver);
    if (BeginPanel(std::format("{}###{}/{}", panel.title, plugin.id, panel.title).c_str(), &panel.open)) {
        if (ImGui::IsWindowAppearing()) ImGui::SetWindowFocus();
        int pressed = 0;
        bool changed = false;
        for (size_t i = 0; i < panel.widgets.size(); ++i) {
            PluginWidget& widget = panel.widgets[i];
            ImGui::PushID(static_cast<int>(i));
            if (widget.kind == "text") ImGui::TextWrapped("%s", widget.label.c_str());
            else if (widget.kind == "value") ReadOnlyField(widget.label.c_str(), widget.text.c_str());
            else if (widget.kind == "button" && ImGui::Button(widget.label.c_str(), {-1, 0})) pressed = static_cast<int>(i) + 1;
            else if (widget.kind == "slider") {
                FieldLabel(widget.label.c_str());
                if (ImGui::SliderFloat("##slider", &widget.value, widget.minimum, widget.maximum, "%.1f")) panel.values[static_cast<int>(i) + 1] = widget.value, changed = true;
            }
            ImGui::PopID();
        }
        const bool isRunning = plugin.state == PluginState::Running;
        if (plugin.state == PluginState::Failed) EmptyState(icon::kCircleAlert, (plugin.name + " stopped").c_str(), "Open Plugins to see why and to start it again");
        const bool isOld = panel.drawnRevision != app.SceneVersion();
        if (isRunning && !panel.waiting && (pressed || changed || isOld)) AskToDraw(app, plugin, panel, pressed);
    }
    ImGui::End();
}

} // namespace next
