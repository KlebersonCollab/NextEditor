#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace next {

/// Makes Windows start this program when the person signs in, or takes that back. Writes only when it is not so already. Returns
/// what went wrong, empty when nothing did. `place` is the key of the registry, which a check gives so that it has one of its own.
std::string StartWithWindows(bool starts, const std::filesystem::path& program, const std::vector<std::string>& arguments, const std::wstring& place = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run");

} // namespace next
