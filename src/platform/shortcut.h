#pragma once
#include <filesystem>
#include <string>

namespace next {

/// Windows puts the windows of a program and its shortcut together in the task bar when both have this name. For the windows of
/// this process, before the first one opens.
void NameProgramForWindows();

/// The folder "Programs" in the Start menu of the current user, which the search of Windows reads. Empty when Windows has none.
std::filesystem::path StartMenuOfUser();

/// Makes sure that `menu` has a shortcut to this program, which starts in `folder`. One that is right stays as it is, and one
/// that leads elsewhere is corrected. Returns what went wrong, or nothing. Not on the thread of the interface.
std::string KeepShortcut(const std::filesystem::path& menu, const std::filesystem::path& folder);

} // namespace next
