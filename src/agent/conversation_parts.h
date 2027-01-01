#pragma once

namespace next {

/// Seconds that a request may still take when its account reached the ceiling of the person, and between two looks if that still holds.
constexpr double kRequestEndsWithin = 60, kLooksAtCeiling = 5;
/// Name of what Claude Code asks the editor before each tool that reads or changes a file.
constexpr const char* kBeforeFile = "before-file";
/// The same after each command, and the seconds that Claude Code waits for a window that stands still.
constexpr const char* kAfterCommand = "after-command";
constexpr const char* kBeforeCommand = "before-command";
constexpr const char* kStop = "The user doesn't want to proceed with this tool use. The tool use was rejected. Stop what you are doing and wait for the user to tell you how to proceed.";

} // namespace next
