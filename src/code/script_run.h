#pragma once
#include <string>

namespace next {

class App;

/// Runs a Python file, as it is on the disk, in a process of its own. The panel Terminal shows what it prints.
void RunInTerminal(App& app, const std::string& path);
/// There is nothing to show before the first one runs.
bool HasScriptOutput();
std::string ScriptName();
void ReadScriptOutput(const App& app);
void DrawScriptOutput(App& app, float width);
/// Members of a JSON object for the checks.
std::string ScriptState();

} // namespace next
