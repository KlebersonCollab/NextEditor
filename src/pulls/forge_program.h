#pragma once
#include "platform/process.h"
#include <filesystem>
#include <string>
#include <vector>

namespace next {

/// The official programs of GitHub and GitLab, with the logins of the person. The editor asks through them and never sees a token.
struct ForgePrograms {
    /// No server is asked.
    bool isOff = false;
    /// A script in Python that stands for both, for the checks.
    std::filesystem::path script;
};

/// Runs gh or glab. Not in the open folder, because both would take the repository of that one.
ProgramResult RunForge(const ForgePrograms& programs, bool isGitLab, std::vector<std::string> arguments, const std::string& input = {}, size_t mostOutput = 0);
/// The first line that says something, for people.
std::string WhyForgeFailed(const ProgramResult& result, bool isGitLab);

} // namespace next
