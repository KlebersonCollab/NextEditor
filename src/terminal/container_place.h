#pragma once
#include <filesystem>
#include <string>
#include <vector>

/// Where a terminal is inside of a container, and the end of what runs there: docs/specs/remote-machines.md, A terminal.
namespace next {

struct ContainerPlace {
    /// The one of Docker that has the container.
    std::string context;
    std::string container;
    /// Name of what started in this terminal.
    std::string run;
    /// The container stops with the window, when nothing else runs in it.
    bool stops = false;
};

/// A name that no other run has, of letters and digits.
std::string NewRun();
/// From a file that others can write, so nothing in it can be read by docker as another argument.
bool IsWellFormed(const ContainerPlace& place);
/// The container has the label of this project. Asks docker, so never on the thread of the window.
bool IsOfProject(const ContainerPlace& place, const std::filesystem::path& project);
/// Ends what these runs started, also when the editor ends now. All are in one container.
void EndRuns(const ContainerPlace& place, const std::vector<std::string>& runs, bool andContainer);

} // namespace next
