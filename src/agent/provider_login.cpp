#include "agent/provider_login.h"
#include <chrono>
#include <thread>
#include <vector>

namespace next {
namespace {

namespace fs = std::filesystem;

/// Codex answers in less than a second. A program that says nothing for so long is ended.
constexpr std::chrono::seconds kLongestAnswer{15};
constexpr std::chrono::milliseconds kLookEvery{10};

} // namespace

ProviderLogin::Answer ProviderLogin::Ask(const ProviderSpec& spec, const fs::path& folder) {
    fs::path program = spec.program;
    std::vector<std::string> arguments = spec.statusArgs;
    ChildProcess process;
    const std::wstring variables = VariablesOfAgent(spec.program, spec.envHomeVar, folder);
    if (!PrepareProgramLaunch(program, arguments) || !process.StartWithChildren(program, arguments, HomeOfUser(), variables)) return {State::Failed, spec.name + " could not be started"};
    const auto giveUp = std::chrono::steady_clock::now() + kLongestAnswer;
    std::vector<std::string> said;
    for (bool isRunning = true; isRunning;) {
        isRunning = process.IsRunning(); // before the reading, so that the last words are read too
        for (std::vector<std::string> lines = process.ReadLines(); !lines.empty(); lines = process.ReadLines()) said.insert(said.end(), lines.begin(), lines.end());
        if (!isRunning) break;
        if (std::chrono::steady_clock::now() > giveUp) return {State::Failed, spec.name + " did not answer if it is logged in"};
        std::this_thread::sleep_for(kLookEvery);
    }
    // Warnings can come before the answer.
    for (const std::string& line : said) {
        if (line.starts_with("Not logged in")) return {State::Out, ""};
        if (line.starts_with("Logged in") && !process.ExitCode()) return {State::In, line.substr(0, line.find(" - "))}; // then comes a part of the key
    }
    return {State::Failed, spec.name + " did not say if it is logged in"};
}

void ProviderLogin::Update(const ProviderSpec& spec, const fs::path& folder, bool isOpening) {
    const bool hasEnded = m_isWaiting && !m_login.IsRunning();
    if (hasEnded) m_isWaiting = false, m_answer = {};
    if (!spec.statusArgs.empty() && !m_isWaiting && (hasEnded || isOpening || !m_wasAsked)) {
        m_wasAsked = true;
        m_asked.Start([spec, folder] { return Ask(spec, folder); });
    }
    if (std::optional<Answer> answer = m_asked.Take()) m_answer = std::move(*answer);
}

void ProviderLogin::Open(const ProviderSpec& spec, const fs::path& folder) {
    m_login.Kill();
    m_asked.Drop(); // what it says of before
    m_isWaiting = OpenProviderLogin(m_login, spec, folder, true);
    m_answer = m_isWaiting ? Answer{} : Answer{State::Failed, "The login of " + spec.name + " could not be opened"};
}

std::string ProviderLogin::Text(const ProviderSpec& spec) const {
    if (m_isWaiting) return "Finish the login in the window that opened";
    switch (m_answer.state) {
    case State::Unknown: return "Asking " + spec.name + "...";
    case State::Out: return "Not logged in";
    case State::In:
    case State::Failed: break;
    }
    return m_answer.detail;
}

} // namespace next
