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

/// A file inside the open folder by its path from there, another one whole.
std::string PathInProject(const App& app, const std::string& text, bool& isInside) {
    std::error_code problem;
    const std::filesystem::path file = std::filesystem::weakly_canonical(app.chat.Folder() / PathFrom(text), problem);
    const std::string relative = PathText(file.lexically_relative(std::filesystem::weakly_canonical(app.chat.Folder(), problem)));
    isInside = !relative.empty() && !relative.starts_with("..");
    return isInside ? relative : text;
}

AgentUse DescribeOwn(std::string_view name, const Json& input) {
    const std::string path = Text(input, "path");
    const auto rest = [&](std::initializer_list<const char*> shown) {
        std::vector<std::string> lines;
        for (const auto& [field, value] : input.items())
            if (std::ranges::find(shown, field, [](const char* each) { return std::string_view(each); }) == shown.end()) AddLines(lines, "  ", field + ": " + Short(value));
        return lines;
    };
    if (name == "python") {
        AgentUse use{"Run Python", {}, "It runs on this computer with the same access as you"};
        AddLines(use.lines, "  ", Text(input, "code"));
        return use;
    }
    if (name == "command") {
        const Command* command = FindCommand(Text(input, "id"));
        return {std::format("Run the command {}", command ? command->title : Text(input, "id")), rest({"id"}), ""};
    }
    if (name == "change_code") {
        AgentUse use{"Change " + path + " in the editor", {}, ""};
        AddLines(use.lines, "+ ", Text(input, "text"));
        if (const auto changes = input.find("changes"); changes != input.end() && changes->is_array())
            for (const Json& change : *changes)
                if (change.is_object()) AddLines(use.lines, "- ", Text(change, "old")), AddLines(use.lines, "+ ", Text(change, "new"));
        return use;
    }
    if (name == "set_settings") {
        AgentUse use{Text(input, "of") == "folder" ? "Change settings of the folder" : "Change settings", {}, ""};
        if (const auto values = input.find("values"); values != input.end() && values->is_object())
            for (const auto& [id, value] : values->items()) use.lines.push_back(std::format("{} {}: {}", value.is_null() ? "-" : "+", id, Short(value)));
        return use;
    }
    if (name == "code") return {"Read " + path, {}, ""};
    if (name == "close_document") return {"Close " + path, {}, Flag(input, "discard") ? "What is not saved in it would be lost" : ""};
    if (name == "plugin") return {std::format("Plugin {}: {}", Text(input, "id"), Text(input, "do")), {}, Text(input, "do") == "remove" ? "Its folder goes to the bin" : ""};
    if (name == "window_input") return {"Use the mouse and the keyboard in the editor", rest({}), "It does what a person does in the window, also what cannot be undone"};
    if (name == "save") return {"Save everything", {}, ""};
    if (name == "send_message") {
        AgentUse use{"Send a message to the window of " + Text(input, "folder") + (Text(input, "editor").empty() ? "" : ", in " + Text(input, "editor")), {}, "The conversation there works on it, with the account and the permissions of that window"};
        AddLines(use.lines, "  ", Text(input, "text"));
        return use;
    }
    if (name == "push_all") {
        if (Flag(input, "rehearsal")) return {"Rehearse the push of this project and its submodules", {}, "Nothing is sent, but the hooks before the push run"};
        return {"Push this project and its submodules", {}, "What is committed goes to the remotes, and that cannot be taken back"};
    }
    if (name == "close") return {"Close the editor", rest({}), Flag(input, "discard") ? "What is not saved would be lost" : ""};
    if (name == "open") return {"Open " + path, rest({"path"}), ""};
    constexpr std::pair<std::string_view, const char*> kLooks[] = {{"status", "Looked at the editor"}, {"files", "Looked for files"}, {"log", "Read the log"}, {"screenshot", "Took a picture"}, {"commands", "Read the commands"},
        {"plugins", "Read the plugins"}, {"documents", "Read what is open"}, {"settings", "Read the settings"}, {"window", "Read what is on the window"}, {"windows", "Looked at the open windows"}, {"push_state", "Looked at what there is to push"}};
    const auto known = std::ranges::find(kLooks, name, &std::pair<std::string_view, const char*>::first);
    return {known == std::end(kLooks) ? std::string(name) : known->second, rest({}), ""};
}

} // namespace

bool IsOwnTool(std::string_view tool) { return tool.starts_with(kOwn); }

AgentUse DescribeUse(const App& app, const std::string& tool, const Json& given) {
    const Json input = given.is_object() ? given : Json::object();
    if (const std::string_view own = OwnName(tool); !own.empty()) return DescribeOwn(own, input);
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
    if (own.empty()) return AgentEffect::Reaches; // Claude Code reads the files of the folder without asking
    if (own == "open" || own == "screenshot") return AgentEffect::Looks;
    if (own == "close_document") return Flag(input, "discard") ? AgentEffect::Reaches : AgentEffect::Looks;
    if (own == "change_code") return AgentEffect::Changes;
    const auto operation = std::ranges::find(RemoteOperations(), own, &RemoteOperation::name);
    return operation != RemoteOperations().end() && operation->effect == RemoteEffect::Reads ? AgentEffect::Looks : AgentEffect::Reaches;
}

} // namespace next
