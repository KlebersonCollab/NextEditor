#include "nexthost/assistant/jarvis.h"
#include "bar/run_bar.h"
#include "nexthost/server.h"
#include "platform/files.h"
#include "platform/process.h"
#include "remote/channel.h"
#include "settings/settings.h"
#include <chrono>
#include <windows.h>

namespace next {
namespace {

constexpr const char* kPart = "assistant";
constexpr const char* kFile = "bar.json";
constexpr size_t kMostFalls = 3;
constexpr double kFallsCount = 300, kLongestUpdate = 120; // seconds
/// Seconds after which the bar gets the same state again, before the host says that the operation took too long.
constexpr double kLongestWait = 300;
constexpr const char* kNone = "{}";

/// A bar of the host of before goes on, and asks this one soon.
bool HasBar(const HostBase& host) {
    const HANDLE held = OpenMutexW(SYNCHRONIZE, FALSE, (kBarMutex + PathFrom(HostIdOf(host.Store("").parent_path().parent_path())).wstring()).c_str());
    if (held) CloseHandle(held);
    return held != nullptr;
}

/// The conversations of a window, or the window alone when it has none.
void AddWindow(Json& projects, const HostWindow& window) {
    const auto add = [&](const HostConversation& it) {
        projects.push_back({{"process", window.process}, {"session", it.session}, {"project", window.project.empty() ? "No folder" : window.project}, {"title", it.question ? it.question->title : it.title}, {"state", it.state}});
    };
    if (window.conversations.empty()) add({});
    for (const HostConversation& each : window.conversations) add(each);
}

} // namespace

Jarvis::~Jarvis() { Forget(); }

std::vector<HostOperation> Jarvis::Operations() {
    const auto of = [this](std::optional<Json> (Jarvis::*run)(HostBase&, HostCall&)) { return [this, run](HostBase& host, HostCall& call) { return (this->*run)(host, call); }; };
    return {
        {"bar_state", "What the bar of the assistant shows. Waits until it is another version than `after`.", R"({"after": {"type": "integer"}})", {}, RemoteEffect::Reads, static_cast<HostRoles>(HostRole::Bar), of(&Jarvis::GiveState), true},
        {"show_bar", "Puts the bar of the assistant on the screen.", kNone, {}, RemoteEffect::Changes, kPersonRoles, of(&Jarvis::ShowBar), true},
        {"hide_bar", "Takes the bar of the assistant away until somebody asks for it.", kNone, {}, RemoteEffect::Changes, static_cast<HostRoles>(HostRole::Bar), of(&Jarvis::HideBar), true},
        {"open_window", "Brings a window to the front, with a conversation.", R"({"process": {"type": "integer"}, "session": {"type": "string"}})", {"process"}, RemoteEffect::Reads, static_cast<HostRoles>(HostRole::Bar), of(&Jarvis::OpenWindow), true},
    };
}

void Jarvis::Open(HostBase& host) {
    m_version = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    const Json kept = Json::parse(ReadFile(host.Store(kPart) / kFile), nullptr, false);
    if (kept.is_object() && kept.contains("isShown") && kept["isShown"].is_boolean()) m_isShown = kept["isShown"];
}

void Jarvis::Keep(HostBase& host) const {
    std::error_code failed;
    std::filesystem::create_directories(host.Store(kPart), failed);
    if (const std::string problem = WriteWhole(host.Store(kPart) / kFile, Json{{"isShown", m_isShown}}.dump() + "\n"); !problem.empty()) host.Log(LogLevel::Warning, kPart, "The place of the bar was not kept: " + problem);
}

void Jarvis::Forget() {
    if (m_bar) CloseHandle(m_bar);
    m_bar = nullptr, m_process = 0;
}

void Jarvis::LookAtBar(HostBase& host) {
    DWORD code = 0;
    if (!m_bar || WaitForSingleObject(m_bar, 0) == WAIT_TIMEOUT) return;
    GetExitCodeProcess(m_bar, &code);
    Forget();
    if (code == bar_end::kUpdate) m_waitsUntil = SteadySeconds() + kLongestUpdate;
    if (code == bar_end::kUpdate || code == bar_end::kIsAnother || code == bar_end::kNotWanted) return;
    m_isAsked = false; // it comes back without the keyboard, which the person has somewhere else by now
    m_falls.push_back(SteadySeconds());
    while (m_falls.front() < SteadySeconds() - kFallsCount) m_falls.pop_front();
    m_isStopped = m_falls.size() >= kMostFalls;
    host.Log(LogLevel::Warning, kPart, m_isStopped ? "The bar fell 3 times in 5 minutes and stays closed" : "The bar fell and is opened again");
}

void Jarvis::StartBar(HostBase& host) {
    std::vector<std::string> arguments = host.EditorArguments();
    arguments.insert(arguments.begin(), "--bar");
    m_bar = OpenApart(host.Editor(), arguments, host.Editor().parent_path());
    if (m_bar) return void(m_process = GetProcessId(m_bar));
    m_isStopped = true;
    host.Log(LogLevel::Error, kPart, "The bar did not start");
}

void Jarvis::Update(HostBase& host) {
    LookAtBar(host);
    if (std::exchange(m_settings, GetSettings().Version()) != GetSettings().Version()) m_isStopped = false, m_falls.clear();
    if (host.Setting("assistant.enabled") && !m_bar && !m_isStopped && SteadySeconds() >= m_waitsUntil && !HasBar(host)) StartBar(host);
    Renew(host);
}

void Jarvis::TakeEvent(HostBase&, const HostEvent& event) {
    if (event.kind == "window.opened") m_waitsUntil = 0;
}

void Jarvis::Renew(HostBase& host) {
    // The settings are in it so that a bar at rest wakes up for another size, or to end.
    Json state = {{"opens", m_opens}, {"isShown", m_isShown}, {"isAsked", m_isAsked}, {"microphone", "none"}, {"settings", m_settings}};
    if (m_isShown) { // nobody wakes a bar that is hidden for them
        Json projects = Json::array();
        for (const HostWindow& window : host.Windows()) AddWindow(projects, window);
        state["projects"] = std::move(projects);
    }
    if (state != m_state) m_state = std::move(state), ++m_version;
}

void Jarvis::Describe(Json& status) const { status["bar"] = {{"process", m_process}, {"isShown", m_isShown}, {"isStopped", m_isStopped}}; }

// ─── The operations ─────────────────────────────────────────────────────────

std::optional<Json> Jarvis::GiveState(HostBase& host, HostCall& call) {
    if (call.process != m_process) { // the one of the host of before
        Forget();
        if ((m_bar = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, call.process))) m_process = call.process;
    }
    Renew(host);
    if (call.Get<long long>("after", 0) == m_version && call.seconds < kLongestWait) return std::nullopt;
    Json answer = m_state;
    answer["version"] = m_version;
    return answer;
}

std::optional<Json> Jarvis::ShowBar(HostBase& host, HostCall&) {
    if (!host.Setting("assistant.enabled")) throw std::runtime_error("The assistant is off. The person turns it on in the settings");
    ++m_opens, m_isShown = m_isAsked = true, m_isStopped = false, m_waitsUntil = 0;
    m_falls.clear();
    Keep(host), Renew(host);
    return Json{{"process", m_process}};
}

std::optional<Json> Jarvis::HideBar(HostBase& host, HostCall&) {
    m_isShown = m_isAsked = false;
    Keep(host), Renew(host);
    return Json::object();
}

std::optional<Json> Jarvis::OpenWindow(HostBase& host, HostCall& call) {
    const auto process = call.Get<unsigned long>("process", 0);
    if (std::ranges::none_of(host.Windows(), [&](const HostWindow& window) { return window.process == process; })) throw std::runtime_error("That window is not open any more");
    host.AskWindow(process, "come_forward", {{"session", call.Get<std::string>("session", "")}}, [&host](const Json&, const std::string& problem) {
        if (!problem.empty()) host.Log(LogLevel::Warning, kPart, "A window did not come to the front");
    });
    return Json::object();
}

} // namespace next

namespace {
const next::HostPartEntry kEntry("assistant", [] -> std::unique_ptr<next::HostPart> { return std::make_unique<next::Jarvis>(); });
} // namespace
