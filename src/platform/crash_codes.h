#pragma once
#include <string_view>

namespace next {

/// Code with which a C++ exception travels through Windows in programs built by Clang or GCC for the GNU target.
inline constexpr unsigned long kCppThrow = 0x20474343;
/// Codes of our own, for ends that Windows does not see as a crash.
inline constexpr unsigned long kUncaughtException = 0xE0555A01;
inline constexpr unsigned long kAborted = 0xE0555A02;

/// Starts of the lines of crash.txt that are read back.
inline constexpr std::string_view kWhat = "What:    ";
inline constexpr std::string_view kWhere = "Where:   ";

} // namespace next
