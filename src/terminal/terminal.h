#pragma once
#include <string>
#include <string_view>

namespace next {

class App;

/// The panel Terminal: shells where the person types, one or more, and what the scripts of the editor print.

/// The keys go to a shell, so only the commands that VS Code also keeps for itself run from the keyboard.
bool TerminalHasKeys();
/// If a command of the editor runs with these keys while the person types in a shell.
bool PassesTerminal(std::string_view command, int keys);
/// Shows what the script prints, which has just started.
void ShowScriptOutput();
/// For the checks: how many shells there are, and the text of the one on the screen.
std::string ShellState();

} // namespace next
