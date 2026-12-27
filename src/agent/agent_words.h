#pragma once
#include "platform/json_text.h"
#include <string>
#include <string_view>
#include <vector>

namespace next {

class App;

/// A tool that the agent uses, told to a person.
struct AgentUse {
    /// In one line, such as "Change src/main.cpp in the editor".
    std::string title;
    /// Everything that it would change or run, one per line, with "+" or "-" in front for what goes in and out.
    std::vector<std::string> lines;
    /// What the person has to know before a yes, such as a file outside of the project. Usually empty.
    std::string warning;
};

/// What a tool does to the work of the person.
enum class AgentEffect {
    /// Looks, or changes only what the editor shows.
    Looks,
    /// Changes a file that is open in the editor, as one step of undo.
    Changes,
    /// Writes files directly, runs code or commands. It is asked each time, whatever the person chose.
    Reaches,
};

/// If a tool is an operation of this editor.
bool IsOwnTool(std::string_view tool);
AgentUse DescribeUse(const App& app, const std::string& tool, const Json& input);
AgentEffect EffectOf(const std::string& tool, const Json& input);

} // namespace next
