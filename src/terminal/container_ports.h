#pragma once
#include "machines/port_rules.h"
#include "terminal/container_place.h"
#include <filesystem>
#include <string>

namespace next {

class App;

/// The ports of the containers of this window, and what the person sees of them: docs/specs/remote-machines.md, Ports. Only the person
/// opens one, closes one or opens a page.

/// The container runs, so its ports come here. Nothing changes when they do already.
void BeginPorts(const ContainerPlace& place, const std::filesystem::path& file, const std::string& name, const PortRules& rules);
/// Nothing of this container listens here any more.
void EndPorts(const std::string& container);
void EndAllPorts();
/// Takes what changed, in each frame.
void ReadPorts(App& app);

/// The ports that just opened, each with a button for its page, at the right end below. Returns how high it is, 0 without one.
float DrawPortNotice(App& app);
/// The list of the ports of the container of this file, for a box that is open.
void DrawPorts(App& app, const std::filesystem::path& file);
/// For the checks.
std::string PortsState();

} // namespace next
