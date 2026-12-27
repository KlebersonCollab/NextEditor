#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace next {

/// Starts the log of this session and the watch for crashes. Everything stays inside `folder`:
///
///   logs/editor_<date>_<process>.log       one line for each thing that happened, written at once
///   crashes/<date>_<process>/crash.txt     what broke, where in the code, and the end of the log
///   crashes/<date>_<process>/crash.dmp     for a debugger
///   crashes/<date>_<process>/editor.log    the whole log of the session
///
/// Another process writes the report, because the memory of the one that broke cannot be trusted. Nothing is sent.
/// `quiet` leaves out the question that offers to open the editor again.
void StartCrashReports(const std::filesystem::path& folder, bool quiet);

/// Project that the editor opens again after a crash.
void OpenAgainAfterCrash(const std::filesystem::path& project);

/// Deletes the oldest logs of `folder`.
void KeepNewestLogs(const std::filesystem::path& folder, int count);

/// Adds a line to the log of the session. Works from any thread, and does nothing before StartCrashReports.
void WriteLog(std::string_view level, std::string_view source, std::string_view text);

/// Breaks the editor for real, to check the report: "memory", "exception", "stack" or "abort".
void CrashOnPurpose(std::string_view kind);

/// The process that writes the report. `request` and `log` come from the editor that broke.
int WriteCrashReport(const std::string& request, const std::filesystem::path& log, const std::filesystem::path& project);

/// The first lines of a report, to show when the editor opens again.
struct CrashSummary {
    std::filesystem::path folder;
    std::string what;
    std::string where;
};
std::optional<CrashSummary> ReadCrashSummary(const std::filesystem::path& folder);

} // namespace next
