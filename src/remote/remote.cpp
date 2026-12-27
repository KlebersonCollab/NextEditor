#include "remote/remote.h"
#include "app/app.h"
#include "platform/files.h"
#include "platform/host.h"
#include "remote/operations.h"
#include "settings/settings.h"
#include <algorithm>
#include <format>
#include <imgui.h>
#include <windows.h>

namespace next {
namespace {

/// The program is told by the editor before the channel gives up on the editor.
constexpr double kBeforeChannel = 5;
constexpr double kLongestGoodbye = 1;

std::string Line(const Json& json) { return json.dump(-1, ' ', false, Json::error_handler_t::replace); }
std::string Failure(const std::string& problem) { return Line({{"error", problem}}); }

/// Python finds the module of the editor, and the module finds this editor.
void PrepareScripts(const App& app) {
    const std::wstring folder = std::filesystem::path(app.EngineFile("editor/python")).make_preferred().wstring();
    wchar_t before[32767] = {};
    GetEnvironmentVariableW(L"PYTHONPATH", before, static_cast<DWORD>(std::size(before)));
    if (const std::wstring_view known = before; !known.contains(folder)) SetEnvironmentVariableW(L"PYTHONPATH", (known.empty() ? folder : folder + L";" + before).c_str());
    SetEnvironmentVariableW(L"NEXTEDITOR", std::to_wstring(OwnId()).c_str());
}

} // namespace

struct Remote::Pending {
    std::shared_ptr<RemoteRequest> request;
    const RemoteOperation* operation = nullptr;
    RemoteCall call;
    double arrived = 0;
};

Remote::Remote() = default;
Remote::~Remote() = default;

void Remote::Open(App& app) {
    if (!m_channel.Open([&host = app.host] { host.Wake(); })) return app.Log(LogLevel::Warning, "Remote", "Windows did not open the channel, so scripts and agents cannot control this editor");
    PrepareScripts(app);
}

void Remote::Begin(std::shared_ptr<RemoteRequest> request) {
    if (!GetSettings().On("remote.enabled")) return request->Answer(Failure("The settings of the editor do not let other programs control it"));
    try {
        const Json message = Json::parse(request->text);
        const std::string name = message.at("method").get<std::string>();
        const auto operation = std::ranges::find(RemoteOperations(), name, &RemoteOperation::name);
        if (operation == RemoteOperations().end()) throw std::runtime_error("There is no operation " + name);
        auto pending = std::make_unique<Pending>();
        pending->request = request;
        pending->operation = &*operation;
        pending->call.parameters = message.value("parameters", Json::object());
        pending->call.client = message.value("client", "Script");
        pending->arrived = ImGui::GetTime();
        CheckParameters(*operation, pending->call.parameters);
        if (operation->effect != RemoteEffect::Reads) WriteLog("info", "Remote", pending->call.client + " asks for " + name);
        m_pending.push_back(std::move(pending));
    } catch (const std::exception& problem) {
        request->Answer(Failure(problem.what()));
    }
}

bool Remote::Advance(App& app, Pending& pending) {
    RemoteCall& call = pending.call;
    std::string answer;
    try {
        call.seconds = ImGui::GetTime() - pending.arrived;
        const std::optional<Json> result = pending.operation->run(app, call);
        ++call.frames;
        if (result) answer = Line({{"result", *result}});
        else if (call.seconds > GetSettings().Number("remote.patience")) answer = Failure(std::string(pending.operation->name) + " took too long. " + (app.sceneView.Engine().IsLoading() ? "The engine is still preparing the view of the scene. Ask again in a moment" : "Look at the log"));
    } catch (const std::exception& problem) {
        answer = Failure(problem.what());
    }
    if (answer.empty()) return false;
    if (call.cleanup) call.cleanup(app);
    pending.request->Answer(std::move(answer));
    m_leaving.push_back(pending.request);
    return true;
}

void Remote::EndFrame(App& app) {
    m_channel.SetPatience(GetSettings().Number("remote.patience") + kBeforeChannel);
    for (std::shared_ptr<RemoteRequest>& request : m_channel.Take()) Begin(std::move(request));
    const bool isHeld = ImGui::IsAnyMouseDown() || app.sceneView.IsDragging();
    bool isViewTaken = false;
    std::vector<std::unique_ptr<Pending>> waiting;
    for (std::unique_ptr<Pending>& pending : std::exchange(m_pending, {})) {
        const RemoteEffect effect = pending->operation->effect;
        const bool hasToWait = (effect == RemoteEffect::Changes && isHeld) || (effect == RemoteEffect::UsesView && std::exchange(isViewTaken, true));
        if (hasToWait) pending->arrived = std::max(pending->arrived, ImGui::GetTime()); // its time has not begun
        if (hasToWait || !Advance(app, *pending)) waiting.push_back(std::move(pending));
    }
    m_pending = std::move(waiting);
    m_wantsPictures = std::ranges::any_of(m_pending, [](const auto& pending) { return pending->operation->effect == RemoteEffect::UsesView; });
    if (!m_pending.empty()) app.host.Wake();

    std::erase_if(m_leaving, [](const auto& request) { return request->IsSent(); });
    if (!m_isClosing) return;
    if (!m_closeBy) m_closeBy = ImGui::GetTime() + kLongestGoodbye;
    if (m_leaving.empty() || ImGui::GetTime() > m_closeBy) app.host.CloseNow();
    app.host.Wake();
}

} // namespace next
