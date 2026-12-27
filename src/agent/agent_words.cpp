#include "agent/agent_words.h"
#include "app/app.h"
#include "app/commands.h"
#include "platform/files.h"
#include "remote/operations.h"
#include <algorithm>
#include <format>
#include <ranges>

namespace next {
namespace {

/// How Claude Code names the tools of the server of the editor.
constexpr std::string_view kOwn = "mcp__nexteditor__";

std::string_view OwnName(const std::string& tool) { return tool.starts_with(kOwn) ? std::string_view(tool).substr(kOwn.size()) : std::string_view(); }

std::string Text(const Json& json, const char* name) {
    const auto found = json.find(name);
    return found != json.end() && found->is_string() ? found->get<std::string>() : "";
}

bool Flag(const Json& json, const char* name) {
    const auto found = json.find(name);
    return found != json.end() && found->is_boolean() && found->get<bool>();
}

std::string Short(const Json& value) { return value.is_string() ? value.get<std::string>() : value.dump(-1, ' ', false, Json::error_handler_t::replace); }

void AddLines(std::vector<std::string>& lines, const std::string& sign, std::string_view text) {
    for (const auto part : std::views::split(text, '\n')) {
        std::string line(part.begin(), part.end());
        if (line.ends_with('\r')) line.pop_back();
        lines.push_back(sign + line);
    }
}

/// A file inside the project by its path from there, another one whole.
std::string PathInProject(const App& app, const std::string& text, bool& isInside) {
    std::error_code problem;
    const std::filesystem::path file = std::filesystem::weakly_canonical(app.info->folder / PathFrom(text), problem);
    const std::string relative = PathText(file.lexically_relative(std::filesystem::weakly_canonical(app.info->folder, problem)));
    isInside = !relative.empty() && !relative.starts_with("..");
    return isInside ? relative : text;
}

std::string NameOf(const App& app, const Json& entity) {
    if (!entity.is_number_integer()) return Short(entity);
    const Entity* found = app.scene.Find(entity.get<EntityId>());
    return found ? found->name : "entity " + entity.dump();
}

/// "+ Lamp  type Point light  location [0,0,250]" for one change of the operation edit.
void AddChange(const App& app, std::vector<std::string>& lines, const Json& change) {
    if (!change.is_object()) return lines.push_back("  " + Short(change));
    const std::string what = !Text(change, "do").empty() ? Text(change, "do") : change.contains("entity") ? "set" : "add";
    const std::string name = change.contains("entity") ? NameOf(app, change["entity"]) : Text(change, "name").empty() ? "new entity" : Text(change, "name");
    std::string line = std::format("{} {}{}", what == "remove" ? "-" : what == "set" ? " " : "+", what == "duplicate" ? "copy of " : "", name);
    for (const auto& [field, value] : change.items())
        if (field != "do" && field != "entity" && !(field == "name" && what == "add")) line += std::format("   {} {}", field, Short(value));
    lines.push_back(std::move(line));
}

AgentUse DescribeOwn(const App& app, std::string_view name, const Json& input) {
    const std::string path = Text(input, "path");
    const auto rest = [&](std::initializer_list<const char*> shown) {
        std::vector<std::string> lines;
        for (const auto& [field, value] : input.items())
            if (std::ranges::find(shown, field, [](const char* each) { return std::string_view(each); }) == shown.end()) AddLines(lines, "  ", field + ": " + Short(value));
        return lines;
    };
    if (name == "edit") {
        AgentUse use{Text(input, "label").empty() ? "Change the scene" : "Change the scene: " + Text(input, "label"), {}, ""};
        if (const auto changes = input.find("changes"); changes != input.end() && changes->is_array())
            for (const Json& change : *changes) AddChange(app, use.lines, change);
        return use;
    }
    if (name == "material" || name == "material_nodes" || name == "animation") {
        const bool changes = input.contains("set") || input.contains("create");
        if (path.empty()) return {"Read the kinds of node", {}, ""};
        AgentUse use{(changes ? "Change " : "Read ") + path, {}, ""};
        for (const char* part : {"create", "set"})
            if (const auto values = input.find(part); values != input.end() && values->is_object())
                for (const auto& [field, value] : values->items()) use.lines.push_back(std::format("{} {}: {}", value.is_null() ? "-" : "+", field, Short(value)));
        return use;
    }
    if (name == "python") {
        AgentUse use{"Run Python", {}, "It runs on this computer with the same access as you"};
        AddLines(use.lines, "  ", Text(input, "code"));
        return use;
    }
    if (name == "command") {
        const Command* command = FindCommand(Text(input, "id"));
        return {std::format("Run the command {}", command ? command->title : Text(input, "id")), rest({"id"}), ""};
    }
    if (name == "import_files" || name == "import_again") return {name == "import_files" ? "Import files" : "Import again " + Text(input, "mesh"), rest({"mesh"}), ""};
    if (name == "change_code") {
        AgentUse use{"Change " + path + " in the editor", {}, ""};
        AddLines(use.lines, "+ ", Text(input, "text"));
        if (const auto changes = input.find("changes"); changes != input.end() && changes->is_array())
            for (const Json& change : *changes)
                if (change.is_object()) AddLines(use.lines, "- ", Text(change, "old")), AddLines(use.lines, "+ ", Text(change, "new"));
        return use;
    }
    if (name == "set_settings") {
        AgentUse use{Text(input, "of") == "project" ? "Change settings of the project" : "Change settings", {}, ""};
        if (const auto values = input.find("values"); values != input.end() && values->is_object())
            for (const auto& [id, value] : values->items()) use.lines.push_back(std::format("{} {}: {}", value.is_null() ? "-" : "+", id, Short(value)));
        return use;
    }
    if (name == "code") return {"Read " + path, {}, ""};
    if (name == "close_document") return {"Close " + path, {}, Flag(input, "discard") ? "What is not saved in it would be lost" : ""};
    if (name == "plugin") return {std::format("Plugin {}: {}", Text(input, "id"), Text(input, "do")), {}, Text(input, "do") == "remove" ? "Its folder goes to the bin" : ""};
    if (name == "build_engine") return {"Build the engine", {}, ""};
    if (name == "window_input") return {"Use the mouse and the keyboard in the editor", rest({}), "It does what a person does in the window, also what cannot be undone"};
    if (name == "package") return {Flag(input, "checkOnly") ? "Check the project" : "Package the game", {}, Flag(input, "checkOnly") ? "" : "It writes over the last package, in the folder build"};
    if (name == "save") return {"Save everything", {}, ""};
    if (name == "close") return {"Close the editor", rest({}), Flag(input, "discard") ? "What is not saved would be lost" : ""};
    if (name == "open") return {(Flag(input, "create") ? "Make the scene " : "Open ") + path, rest({"path", "create"}), Flag(input, "discard") ? "The changes of the open scene would be lost" : ""};
    constexpr std::pair<std::string_view, const char*> kLooks[] = {{"status", "Looked at the editor"}, {"entities", "Read the scene"}, {"components", "Read the components"}, {"assets", "Looked for files"},
        {"log", "Read the log"}, {"screenshot", "Took a picture"}, {"commands", "Read the commands"}, {"plugins", "Read the plugins"}, {"select", "Selected an entity"}, {"camera", "Moved the camera"},
        {"play", "Played the game"}, {"game_input", "Pressed keys in the game"}, {"game_call", "Called functions in the game"}, {"documents", "Read what is open"},
        {"settings", "Read the settings"}, {"window", "Read what is on the window"}, {"diagnose", "Measured what the engine draws"}};
    const auto known = std::ranges::find(kLooks, name, &std::pair<std::string_view, const char*>::first);
    return {known == std::end(kLooks) ? std::string(name) : known->second, rest({}), ""};
}

} // namespace

bool IsOwnTool(std::string_view tool) { return tool.starts_with(kOwn); }

AgentUse DescribeUse(const App& app, const std::string& tool, const Json& given) {
    const Json input = given.is_object() ? given : Json::object();
    if (const std::string_view own = OwnName(tool); !own.empty()) return DescribeOwn(app, own, input);
    AgentUse use;
    const std::string path = !Text(input, "file_path").empty() ? Text(input, "file_path") : Text(input, "path");
    bool isInside = true;
    const std::string file = path.empty() ? "" : PathInProject(app, path, isInside);
    if (!isInside) use.warning = "This file is outside of the project";
    if (tool == "Read") use.title = "Read " + file;
    else if (tool == "Glob" || tool == "Grep") use.title = "Searched " + Text(input, "pattern");
    else if (tool == "Write") use.title = "Write the file " + file, AddLines(use.lines, "+ ", Text(input, "content"));
    else if (tool == "Edit") {
        use.title = "Change the file " + file;
        AddLines(use.lines, "- ", Text(input, "old_string"));
        AddLines(use.lines, "+ ", Text(input, "new_string"));
        if (Flag(input, "replace_all")) use.lines.push_back("  In every place where it is");
    } else {
        use.title = tool;
        for (const auto& [field, value] : input.items()) AddLines(use.lines, "  ", field + ": " + Short(value));
    }
    return use;
}

AgentEffect EffectOf(const std::string& tool, const Json& input) {
    const std::string_view own = OwnName(tool);
    if (own.empty()) return AgentEffect::Reaches; // Claude Code reads the files of the project without asking
    constexpr std::string_view kShows[] = {"select", "camera", "screenshot", "play", "game_input", "game_call", "diagnose"};
    if (std::ranges::contains(kShows, own)) return AgentEffect::Looks;
    if (own == "open") return Flag(input, "discard") ? AgentEffect::Reaches : Flag(input, "create") ? AgentEffect::Changes : AgentEffect::Looks;
    if (own == "material" || own == "material_nodes" || own == "animation") return input.contains("set") || input.contains("create") ? AgentEffect::Changes : AgentEffect::Looks;
    if (own == "close_document") return Flag(input, "discard") ? AgentEffect::Reaches : AgentEffect::Looks;
    if (own == "edit" || own == "import_files" || own == "import_again" || own == "change_code") return AgentEffect::Changes;
    const auto operation = std::ranges::find(RemoteOperations(), own, &RemoteOperation::name);
    return operation != RemoteOperations().end() && operation->effect == RemoteEffect::Reads ? AgentEffect::Looks : AgentEffect::Reaches;
}

} // namespace next
