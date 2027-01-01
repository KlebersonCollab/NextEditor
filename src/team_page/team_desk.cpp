#include "team_page/team_desk.h"
#include "app/app.h"
#include "app/hands.h"
#include "platform/host.h"
#include "services_page/key_import.h"
#include "settings/settings.h"
#include "ui/icons.h"
#include "ui/widgets.h"
#include <algorithm>
#include <format>
#include <imgui.h>

namespace next {
namespace {

/// Seconds that the host may keep the window waiting for news, and before the next try after an error.
constexpr int kWaitsForNews = 30;
constexpr double kTriesAgain = 2;
/// A click that was meant for something else is no answer.
constexpr double kMayBePressed = 0.7;

void Wrapped(const std::string& text, ImU32 tint) {
    ImGui::PushStyleColor(ImGuiCol_Text, tint);
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}

} // namespace

void TeamDesk::NoteDrawn() { m_drawnIn = ImGui::GetFrameCount(); }

bool TeamDesk::IsOnScreen() const { return m_question || m_drawnIn >= ImGui::GetFrameCount() - 1; }

bool TeamDesk::MayPress() const { return !IsAgentInput() && !isDriven && GetSettings().On("remote.enabled"); }

bool TeamDesk::TakePress(const std::string& number) {
    if (number.empty() || number != m_said->press) return false;
    m_said->press.clear();
    return true;
}

void TeamDesk::Say(const std::string& problem) {
    m_said = std::make_shared<Said>();
    m_said->problem = problem;
}

void TeamDesk::Refresh(App& app) {
    if (app.link.Now() != HostLink::State::On) return void(m_known->board = Json::object());
    if (!GetSettings().On("team.enabled") && !IsOnScreen()) return; // the bar says nothing then
    if (m_known->isAsking || ImGui::GetTime() < m_known->nextTry) return;
    m_known->isAsking = true;
    app.link.Ask("team.board", {{"after", m_known->board.value("version", 0LL)}, {"seconds", kWaitsForNews}}, [known = std::weak_ptr(m_known), &host = app.host](Json answer, const std::string& problem) {
        const auto now = known.lock();
        if (!now) return;
        now->isAsking = false, now->problem = problem;
        if (problem.empty() && answer.is_object()) now->board = std::move(answer);
        else now->nextTry = ImGui::GetTime() + kTriesAgain, now->board = Json::object();
        host.Wake();
    });
}

bool TeamDesk::Press(App& app, const char* operation, Json parameters, Reply then) {
    if (!MayPress()) return false;
    Say("");
    m_said->press = NewPress();
    if (m_said->press.empty()) return m_said->problem = "Windows gave no number for this press, so nothing was done", false;
    m_said->isWaiting = true;
    parameters["press"] = m_said->press;
    app.link.Ask(operation, std::move(parameters), [said = std::weak_ptr(m_said), then = std::move(then), &host = app.host](const Json& answer, const std::string& problem) {
        const auto known = said.lock();
        if (!known) return; // the person pressed something else since
        known->press.clear(), known->isWaiting = false, known->problem = problem;
        if (problem.empty() && then) then(answer);
        host.Wake();
    });
    return true;
}

void TeamDesk::Tell(App& app, const char* operation) {
    if (IsAgentInput() || isDriven) return;
    Say("");
    app.link.Ask(operation, Json::object(), [said = std::weak_ptr(m_said)](const Json&, const std::string& problem) {
        if (const auto known = said.lock()) known->problem = problem;
    });
}

void TeamDesk::Ask(TeamQuestion question) {
    if (!MayPress()) return;
    m_question = std::move(question), m_askedAt = ImGui::GetTime();
}

std::string TeamDesk::BarText() const {
    const Json& board = Board();
    if (!GetSettings().On("team.enabled") || !board.contains("state")) return "";
    const size_t knocks = board["can"].value("answer", false) ? board["knocks"].size() : 0;
    if (knocks) return std::format("Team: {} {} to enter", knocks, knocks == 1 ? "wants" : "want");
    if (board["note"].is_object() && board["note"]["why"] == "taken-out") return "Team: taken out";
    return board["link"] == "stopped" ? "Team stopped" : "";
}

Json TeamDesk::State() const {
    return {{"board", Board()}, {"isWaiting", m_said->isWaiting}, {"problem", m_said->problem}, {"box", secrets.Title()}, {"question", m_question ? Json(m_question->text + " " + m_question->detail) : Json()}, {"bar", BarText()}, {"projects", projects.State()}, {"lending", lending.State()}};
}

void TeamDesk::Draw(App& app) {
    Refresh(app);
    secrets.Draw(app);
    projects.Update(app);
    lending.Update(app);
    DrawQuestion(app);
}

void TeamDesk::DrawQuestion(App& app) {
    if (!m_question) return;
    // Whom it is about may be gone by now, and so may the network.
    const Json& board = Board();
    const std::string person = m_question->parameters.value("person", "");
    if (board.value("state", "") != "member" || (!person.empty() && std::ranges::none_of(board["people"], [&](const Json& each) { return each["person"] == person; }))) return m_question.reset();
    constexpr float kWidth = 440, kFromEdge = 16;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({viewport->Pos.x + viewport->Size.x - Px(kFromEdge), viewport->Pos.y + Px(metric::kTitleBar + kFromEdge)}, ImGuiCond_Always, {1, 0});
    ImGui::SetNextWindowSize({std::min(Px(kWidth), viewport->Size.x - 2 * Px(kFromEdge)), 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(metric::kDialogMargin), Px(metric::kDialogMargin)));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, color::kSurface);
    ImGui::Begin(kTeamQuestion, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNavFocus);
    Wrapped(m_question->text, color::kGold);
    Wrapped(m_question->detail, color::kText);
    ImGui::Spacing();
    const double age = ImGui::GetTime() - m_askedAt;
    const bool isNew = age < kMayBePressed, isOff = isNew || !MayPress();
    if (isNew) app.host.Wake(); // so that the buttons come on by themselves
    ImGui::BeginDisabled(isOff);
    const bool isYes = TextButton(m_question->icon, m_question->yes) && !isOff;
    ImGui::SameLine();
    bool isNo = TextButton(icon::kX, "No", true);
    ImGui::EndDisabled();
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    // The key that pressed the button of the page is no answer to what came by it.
    if (age > 0 && !ImGui::GetIO().WantTextInput)
        for (const ImGuiKey key : {ImGuiKey_Escape, ImGuiKey_Enter, ImGuiKey_KeypadEnter}) isNo |= ImGui::IsKeyPressed(key, false);
    if (!isYes && !isNo) return;
    const TeamQuestion answered = *m_question;
    m_question.reset();
    if (!isNo) Press(app, answered.operation, answered.parameters, answered.then);
}

} // namespace next
