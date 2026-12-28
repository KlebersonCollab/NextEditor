#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace next {

/// A program that a new terminal can run.
struct ShellKind {
    std::string name;
    std::filesystem::path program;
    std::vector<std::string> arguments;
};

/// What this computer has now, looked for again in each call: a program can go away while the editor is open. The names are
/// also the options of the setting "terminal.shell".
std::vector<ShellKind> FindShells();
/// The one of the setting, or the first one when this computer does not have it.
ShellKind UsualShell();

} // namespace next
