#include "app/app.h"
#include "app/commands.h"
#include "geometry/mesh.h"
#include "platform/files.h"
#include "platform/host.h"
#include "remote/operations.h"
#include "scene/scene_file.h"
#include "ui/widgets.h"
#include <algorithm>
#include <format>
#include <stdexcept>

/// The editor itself: its state, its files, its commands and its log.
namespace next {
namespace {

/// Frames until a command shows what it did.
constexpr int kSettled = 3;
/// Seconds that a plugin has to start.
constexpr double kLongestStart = 10;

Json Status(App& app) {
    constexpr const char* kPlay[] = {"editing", "playing", "paused"};
    const LiveEngine& engine = app.sceneView.Engine();
    const Entity* selected = app.Selected();
    Json status = {{"project", app.info->name}, {"folder", PathText(app.info->folder)}, {"process", OwnId()}, {"scene", app.documents.front().path}, {"entities", app.scene.entities.size()},
                   {"document", app.ActiveDocument().path.empty() ? app.ActiveDocument().file : app.ActiveDocument().path}, {"unsaved", app.Unsaved(false)}, {"selected", selected ? Json(selected->id) : Json()},
                   {"game", kPlay[static_cast<int>(app.playState)]}};
    if (app.IsPlaying()) status["gameStartedBy"] = app.engineGame.probe.IsInGame() ? "the operation play" : "the person";
    status["view"] = LiveEngine::IsOff() ? "off" : !engine.Problem().empty() ? engine.Problem() : engine.IsLoading() || !engine.IsRunning() ? "loading" : "ready";
    status["viewLoads"] = engine.Output().loads;
    if (app.engineUpdate.IsWorking()) status["engine"] = "being built with the last changes";
    else if (!app.engineUpdate.Problem().empty()) status["engine"] = "the one of " + app.engineUpdate.BuiltAt() + ", because the source does not compile: " + app.engineUpdate.Problem();
    const std::string* undo = app.sceneHistory.UndoLabel();
    status["undo"] = undo ? Json(*undo) : Json();
    if (!app.SceneProblem().empty()) status["sceneProblem"] = app.SceneProblem();
    if (app.host.IsHidden()) status["hidden"] = true;
    if (app.leaving) status["asksThePerson"] = "what to do with the unsaved work";
    if (!app.importer.question.files.empty()) status["asksThePerson"] = "how to import files";
    if (const size_t left = app.importer.Count() - app.importer.Finished()) status["importing"] = left;
    if (app.packager.Current()) status["packaging"] = app.packager.Current()->doing;
    status["log"] = app.NextMessage();
    return status;
}

/// Refuses to lose what is not saved, unless that is what was asked for.
void MindUnsaved(App& app, const RemoteCall& call, bool onlyScene) {
    const std::vector<std::string> unsaved = app.Unsaved(onlyScene);
    if (unsaved.empty() || call.Get("discard", false)) return;
    throw std::runtime_error(Listed(unsaved) + " would lose changes. Save first, or pass discard");
}

/// An empty scene, for `open` with create.
void MakeScene(App& app, const std::string& path) {
    const std::filesystem::path plain = PathFrom(path).lexically_normal();
    const std::string content = PathText(PathFrom(app.info->content).lexically_normal()) + "/";
    if (!path.ends_with(".uzscene") || plain.is_absolute() || !PathText(plain).starts_with(content)) throw std::runtime_error("create makes a scene inside " + content + ", such as " + content + "Maps/cave.uzscene");
    if (std::error_code problem; std::filesystem::exists(app.Resolve(path), problem)) throw std::runtime_error(path + " exists already. Open it without create");
    MindUnsaved(app, RemoteCall{}, true);
    if (const std::string problem = WriteWhole(app.Resolve(path), WriteScene(Scene{})); !problem.empty()) throw std::runtime_error(path + " was not made: " + problem);
    app.ScanNow();
}

std::optional<Json> Open(App& app, RemoteCall& call) {
    const std::string path = call.Get<std::string>("path", "");
    if (call.Get("create", false)) MakeScene(app, path);
    if (std::error_code problem; !std::filesystem::is_regular_file(app.Resolve(path), problem)) throw std::runtime_error("There is no file " + path + ". Paths start at the folder of the project");
    if (path.ends_with(".uzscene") && path != app.documents.front().path) {
        MindUnsaved(app, call, true);
        app.sceneHistory.MarkSaved();
    }
    app.OpenText(path, call.Get("line", 0));
    return Status(app);
}

std::optional<Json> Save(App& app, RemoteCall&) {
    RunCommand(app, "file.save-all");
    if (const std::vector<std::string> left = app.Unsaved(false); !left.empty()) throw std::runtime_error(std::format("{} not saved: {}", Listed(left), app.log.empty() ? "" : app.log.back().text));
    return Status(app);
}

std::optional<Json> ListCommands(App& app, RemoteCall&) {
    Json list = Json::array();
    for (const Command& command : Commands()) {
        Json each = {{"id", command.id}, {"title", command.title}};
        if (!IsAvailable(app, command)) each["available"] = false;
        if (command.checked) each["on"] = command.checked(app);
        list.push_back(std::move(each));
    }
    for (const PythonTool& tool : app.pythonTools.All(app)) list.push_back({{"id", tool.path}, {"title", tool.title}, {"detail", tool.detail}, {"on", app.pythonTools.IsRunning(tool.path)}});
    for (const Plugin& plugin : app.plugins.all)
        for (const PluginCommand& command : plugin.commands) list.push_back({{"id", command.id}, {"title", command.title}, {"detail", command.detail}, {"plugin", plugin.id}});
    return list;
}

/// Only the person allows a plugin to run, so nothing here starts one.
std::optional<Json> ListPlugins(App& app, RemoteCall&) {
    Json list = Json::array();
    for (const Plugin& plugin : app.plugins.all) {
        Json each = {{"id", plugin.id}, {"name", plugin.name}, {"version", plugin.version}, {"state", StateName(plugin)}, {"commands", Json::array()}, {"panels", Json::array()}};
        if (plugin.installed) each["path"] = plugin.path;
        for (const PluginCommand& command : plugin.commands) each["commands"].push_back(command.id);
        for (const PluginPanel& panel : plugin.panels) each["panels"].push_back(panel.title);
        if (!plugin.error.empty()) each["error"] = plugin.errorLine ? std::format("{}:{}: {}", plugin.errorPath, plugin.errorLine, plugin.error) : plugin.error;
        list.push_back(std::move(each));
    }
    return list;
}

/// Never starts one that the person did not allow, or that somebody turned off.
std::optional<Json> ManagePlugin(App& app, RemoteCall& call) {
    const std::string id = call.Get<std::string>("id", ""), what = call.Get<std::string>("do", "");
    Plugin* plugin = app.plugins.Find(id);
    if (!plugin || !plugin->installed) throw std::runtime_error("The project has no plugin " + id + ". The operation plugins lists them");
    if (!call.frames) {
        if (what != "remove" && !plugin->isAllowed) throw std::runtime_error("Only the person allows a plugin to run, in the page of the plugins");
        if (what == "restart" && !plugin->enabled) throw std::runtime_error(id + " is off, and only the person turns it on, in the page of the plugins");
        if (what == "restart") app.plugins.Restart(app, *plugin);
        else if (what == "off") app.plugins.SetEnabled(app, *plugin, false);
        else if (what == "remove") return app.plugins.Remove(app, id), ListPlugins(app, call);
        else throw std::runtime_error("do has to be restart, off or remove");
    }
    if (plugin->state == PluginState::Starting && call.seconds < kLongestStart) return std::nullopt;
    return ListPlugins(app, call);
}

std::optional<Json> Run(App& app, RemoteCall& call) {
    const std::string id = call.Get<std::string>("id", "");
    if (!call.frames) {
        call.notes["log"] = app.NextMessage();
        const auto has = [&](const Plugin& plugin) { return std::ranges::contains(plugin.commands, id, &PluginCommand::id); };
        if (!FindCommand(id) && !app.pythonTools.Find(app, id) && !std::ranges::any_of(app.plugins.all, has)) throw std::runtime_error("There is no command " + id + ". The operation commands lists them");
        if (!RunCommand(app, id)) throw std::runtime_error(id + " is not available now");
    }
    if (call.frames < kSettled) return std::nullopt;
    Json status = Status(app);
    status["messages"] = MessagesSince(app, call.notes["log"].get<long long>(), LogLevel::Info, 50);
    return status;
}

std::optional<Json> ReadLog(App& app, RemoteCall& call) {
    const std::string level = call.Get<std::string>("level", "info");
    const LogLevel lowest = level == "error" ? LogLevel::Error : level == "warning" ? LogLevel::Warning : LogLevel::Info;
    return Json{{"messages", MessagesSince(app, call.Get("since", 0LL), lowest, static_cast<size_t>(std::max(1, call.Get("limit", 50))))}, {"next", app.NextMessage()}};
}

std::optional<Json> ListAssets(App& app, RemoteCall& call) {
    const std::string type = call.Get<std::string>("type", ""), search = call.Get<std::string>("search", "");
    const auto limit = static_cast<size_t>(std::max(1, call.Get("limit", 200)));
    app.ScanNow(); // a script may have just made one
    Json list = Json::array();
    size_t found = 0;
    for (const Asset& asset : app.assets) {
        if ((!type.empty() && Plain(asset.type) != Plain(type)) || !Matches(asset.path, search)) continue;
        if (++found <= limit) list.push_back({{"path", asset.path}, {"type", asset.type}});
    }
    if (found > kMeasuredMeshes) return Json{{"found", found}, {"assets", std::move(list)}};
    for (Json& each : list) {
        const Mesh* mesh = each["type"] == "Mesh" ? app.MeshAt(app.info->content + "/" + each["path"].get<std::string>()) : nullptr;
        if (mesh) each["box"] = DescribeBox(mesh->minimum, mesh->maximum), each["elements"] = mesh->materialSlots;
    }
    return Json{{"found", found}, {"assets", std::move(list)}};
}

std::optional<Json> Close(App& app, RemoteCall& call) {
    MindUnsaved(app, call, false);
    app.remote.CloseSoon();
    return Json{{"closing", true}};
}

} // namespace

std::vector<RemoteOperation> EditorOperations() {
    return {
        {"status", "What is open in the editor: project, scene, selection, unsaved files, the game, and if the view of the scene is ready.", "{}", {}, RemoteEffect::Reads,
         [](App& app, RemoteCall&) -> std::optional<Json> { return Status(app); }},
        {"open", "Shows a file of the project in its editor: a scene, a material, or any text at a line.",
         R"({"path": {"type": "string", "description": "From the folder of the project, such as content/Maps/main.uzscene"}, "line": {"type": "integer"},
             "discard": {"type": "boolean", "description": "Lose the unsaved changes of the scene that is open"},
             "create": {"type": "boolean", "description": "Make a new empty scene at this path first"}})",
         {"path"}, RemoteEffect::Changes, Open},
        {"save", "Saves every unsaved file: the scene, materials and text.", "{}", {}, RemoteEffect::Changes, Save},
        {"close", "Closes the editor. Refuses when something is not saved. Close it before building the editor or the engine, because Windows locks files in use.",
         R"({"discard": {"type": "boolean", "description": "Lose what is not saved"}})", {}, RemoteEffect::Changes, Close},
        {"commands", "Every command of the menus and shortcuts, with its id, the tools in Python and the commands of the plugins of the project.", "{}", {}, RemoteEffect::Reads, ListCommands},
        {"command", "Runs one command by its id, such as edit.undo, edit.redo, scene.pause or view.redraw. Returns the state and the new messages of the log.",
         R"({"id": {"type": "string"}})", {"id"}, RemoteEffect::Changes, Run},
        {"plugins", "The plugins of the project, in the folder plugins: state, commands, panels and the error that stopped one. Each folder has an uzplugin.json. "
                    "One in the state 'waiting' runs only after the person allows it in the editor. Saving a file of one that runs starts it again.",
         "{}", {}, RemoteEffect::Reads, ListPlugins},
        {"plugin", "Starts a plugin again, turns it off, or takes it out of the project, which moves its folder to the bin of Windows. Only the person allows one to run or turns it on.",
         R"({"id": {"type": "string"}, "do": {"type": "string", "enum": ["restart", "off", "remove"]}})", {"id", "do"}, RemoteEffect::Changes, ManagePlugin},
        {"log", "Messages of the editor, of the engine and of the scripts of the game. Pass the 'next' of the last answer as 'since' to get only the new ones.",
         R"({"since": {"type": "integer"}, "level": {"type": "string", "enum": ["info", "warning", "error"], "description": "The lowest level"}, "limit": {"type": "integer", "description": "The newest ones, 50 by default"}})",
         {}, RemoteEffect::Reads, ReadLog},
        {"assets", "Files of the content that a scene or a material can use, by their path from the content. In a list of 20 or fewer, a mesh has its box at scale 1 in centimeters (minimum, maximum and size, from its own origin) and how many elements take a material.",
         R"({"type": {"type": "string", "description": "Mesh, Material, Texture, Scene, Script or another type"}, "search": {"type": "string", "description": "Part of the path"}, "limit": {"type": "integer"}})",
         {}, RemoteEffect::Reads, ListAssets},
    };
}

} // namespace next
