#pragma once
#include "machines/port_rules.h"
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
/// What docker says of a container that a session before was in.
struct KnownContainer {
    /// It has the label of this project.
    bool isOurs = false;
    bool isRunning = false;
    /// Of the label of its image and of the file as it is now.
    PortRules ports;
};
/// Asks docker, so never on the thread of the window.
KnownContainer LookAtContainer(const ContainerPlace& place, const std::filesystem::path& project, const std::filesystem::path& file);
/// Ends what these runs started, also when the editor ends now. All are in one container.
void EndRuns(const ContainerPlace& place, const std::vector<std::string>& runs, bool andContainer);

} // namespace next
