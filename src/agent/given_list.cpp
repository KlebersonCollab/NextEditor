#include "agent/given_list.h"
#include "agent/assistant.h"
#include "app/app.h"
#include "app/hands.h"
#include "platform/files.h"
#include "platform/host.h"
#include "ui/icons.h"
#include "ui/widgets.h"
#include <algorithm>
#include <format>
#include <set>
#include <utility>

#include <imgui.h>

namespace next {
namespace {

namespace fs = std::filesystem;

/// Reading two files needs a tenth of a second. After this many seconds the program is ended.
constexpr double kLongest = 20;

void Wrapped(const std::string& text, ImU32 tint) {
    PushText(nullptr, metric::kSmallText);
    ImGui::PushTextWrapPos(0);
    Tinted(text.c_str(), tint);
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
}

/// The name of a server with its state and its button on one line. Returns if the button was pressed.
bool Row(const std::string& name, const char* state, ImU32 tint, const char* button, bool isOff) {
    const FieldRow field; // the button has it too, so the words stand on one line
    const float gap = ImGui::GetStyle().ItemSpacing.x, right = ImGui::CalcTextSize(button).x + 2 * ImGui::GetStyle().FramePadding.x, stateWidth = ImGui::CalcTextSize(state).x;
    const float room = ImGui::GetContentRegionAvail().x - right - gap;
    ImGui::AlignTextToFramePadding();
    PushText(GetFonts().bold, metric::kText);
    ClippedText(name.c_str(), std::max(Px(20), room - (*state ? stateWidth + gap : 0)), color::kText);
    ImGui::PopFont();
    if (*state) {
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        Tinted(state, tint);
    }
    ImGui::SameLine();
    AlignRight(right);
    ImGui::BeginDisabled(isOff || IsAgentInput()); // a server is a program that starts by itself, so only the person turns one on
    const bool isPressed = TextButton("", button);
    ImGui::EndDisabled();
    return isPressed;
}

const char* WhereOf(const std::string& scope) { return scope == "user" ? "in all your projects" : "in this project"; }

} // namespace

bool GivenList::IsFor(const Conversation& tab) { return tab.ProviderId() != "claude" && tab.ProviderId() != "antigravity"; }

void GivenList::Update(App& app, Assistant& assistant) {
    if (m_isReading) {
        app.host.Wake();
        const bool isAlive = m_reader.IsRunning(); // before the last lines are read
        for (const std::string& line : m_reader.ReadLines()) m_text += line;
        if (!isAlive) m_isReading = false, Take(std::exchange(m_text, {}));
        else if (ImGui::GetTime() > m_until) m_reader.Kill(), m_isReading = false, m_text.clear(), m_problem = "The servers of Claude Code could not be read. Look again";
        return;
    }
    const Conversation& tab = assistant.Active();
    const std::string folder = PathText(tab.Folder()), config = PathText(assistant.shared.accounts.ConfigOf(tab.GoesOnWith()));
    if (const std::string place = folder + "|" + config; std::exchange(m_place, place) == place) return;
    m_folder = folder, m_config = config, m_lines.clear(), m_problem.clear(), m_text.clear();
    if (config.empty()) return;
    m_isReading = m_reader.Start(FindPython(), {"-B", "-X", "utf8", PathText(app.ProgramFile("python/nexteditor_given.py")), "--list", "--config", config, "--folder", folder});
    m_until = ImGui::GetTime() + kLongest;
    if (!m_isReading) m_problem = "The servers of Claude Code could not be read. Look again";
    app.host.Wake();
}

void GivenList::Take(const std::string& text) {
    const Json found = Json::parse(text, nullptr, false);
    if (!found.is_array()) return void(m_problem = "The servers of Claude Code could not be read. Look again");
    for (const Json& each : found) m_lines.push_back({TextOf(each, "name"), TextOf(each, "scope"), TextOf(each, "mark"), TextOf(each, "starts"), TextOf(each, "problem"), TextOf(each, "lacks"), ""});
    m_isUnread.clear();
    for (const Line& line : m_lines)
        if (line.name.empty()) m_isUnread.insert(line.scope);
    // Those of the person and those of the project are in one file, whose problem is told once.
    if (m_isUnread.contains("local")) std::erase_if(m_lines, [](const Line& line) { return line.name.empty() && line.scope == "user"; });
}

std::optional<GivenList::Change> GivenList::DrawOne(Assistant& assistant, Line& line, const std::vector<GivenServer>& given) {
    if (line.name.empty()) return line.state = "problem", Wrapped(line.problem, color::kGold), std::nullopt;
    const Conversation& tab = assistant.Active();
    const auto found = std::ranges::find_if(given, [&](const GivenServer& each) { return each.name == line.name && each.scope == line.scope; });
    const bool isThere = found != given.end(), isRight = line.problem.empty(), isOn = isThere && isRight && found->mark == line.mark, hasChanged = isThere && isRight && !isOn;
    // The nearest one with a name counts, as in Claude Code.
    const bool isHidden = isOn && !std::ranges::contains(GivenIn({given.begin(), given.end()}, found->folder), *found);
    const bool waits = isOn && !isHidden && tab.WaitsForServer(*found);
    line.state = hasChanged ? "changed" : !isRight ? "cannot" : waits ? "waits" : isOn ? "on" : "off";
    const bool isPressed = Row(line.name, hasChanged ? "changed" : isOn ? "on" : "", hasChanged ? color::kGold : color::kGreen, isOn || (isThere && !isRight) ? "Turn off" : hasChanged ? "Turn on again" : "Turn on", !isRight && !isThere);
    if (!isRight) Wrapped(line.problem + ".", color::kMuted);
    else {
        PushText(nullptr, metric::kSmallText);
        ClippedText(line.starts.c_str(), ImGui::GetContentRegionAvail().x, color::kMuted);
        ImGui::PopFont();
    }
    if (hasChanged) Wrapped("It changed after you turned it on, so no agent gets it now. Look at it, and turn it on again.", color::kGold);
    if (!line.lacks.empty()) Wrapped("It cannot start now. " + line.lacks + ".", color::kGold);
    if (isHidden) Wrapped("Not used here: another one with this name is nearer.", color::kMuted);
    if (waits) Wrapped("From the next start of this agent.", color::kMuted);
    if (!isPressed) return std::nullopt;
    if (isThere) assistant.GiveServer(*found, false);
    if (isOn || !isRight) return Change{std::format("{} is off for the other agents.", line.name)};
    GivenServer server{line.name, line.scope, m_config, m_folder, line.mark};
    assistant.GiveServer(server, true);
    return Change{std::format("{} is on for the other agents {}.", line.name, WhereOf(line.scope)), tab.HasProgram()};
}

/// One that is on and not in the list: Claude Code forgot it, or it is of another account.
std::optional<GivenList::Change> GivenList::DrawLost(Assistant& assistant, const GivenServer& server) {
    const bool isHere = server.scope == "project" || server.config == m_config;
    const bool isPressed = Row(server.name, isHere ? "not there" : "on", isHere ? color::kGold : color::kGreen, "Turn off", false);
    Wrapped(!isHere ? "It is of another account of Claude Code." : m_isUnread.contains(server.scope) ? "Its file cannot be read, so it does not start." : "Claude Code does not have it any more, so it does not start.", color::kMuted);
    if (!isPressed) return std::nullopt;
    assistant.GiveServer(server, false);
    return Change{server.name + " is off for the other agents."};
}

std::optional<GivenList::Change> GivenList::Draw(Assistant& assistant) {
    ImGui::SeparatorText("Servers of Claude Code");
    Wrapped("Turn one on, and the agents of other makers can use it too. You are asked before each use. Its tools go with every message, which costs tokens.", color::kMuted);
    if (!m_problem.empty()) Wrapped(m_problem, color::kGold);
    if (m_isReading) Muted("Reading...");
    std::vector<GivenServer> given = assistant.GivenFor(assistant.Active().Folder());
    if (!m_isReading && m_problem.empty() && m_lines.empty() && given.empty()) Muted("Claude Code has none here.");
    std::optional<Change> change;
    const auto card = [&](const std::string& id, const auto& draw) {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(10), Px(metric::kMargin)));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, Px(metric::kLargeCorner));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, color::kSurface);
        ImGui::BeginChild(id.c_str(), {ImGui::GetContentRegionAvail().x, 0}, ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        if (auto made = draw()) change = std::move(made);
        ImGui::EndChild();
    };
    for (Line& line : m_lines) {
        // Of a project it is the same file for each account.
        std::vector<GivenServer> here;
        std::ranges::copy_if(given, std::back_inserter(here), [&](const GivenServer& each) { return each.scope == "project" || each.config == m_config; });
        card("given-" + line.scope + "-" + line.name, [&] { return DrawOne(assistant, line, here); });
    }
    if (m_isReading || !m_problem.empty()) return change;
    for (const GivenServer& each : given) {
        const bool isListed = std::ranges::any_of(m_lines, [&](const Line& line) { return line.name == each.name && line.scope == each.scope && (each.scope == "project" || each.config == m_config); });
        if (!isListed) card("lost-" + each.scope + "-" + each.name + "-" + each.config, [&] { return DrawLost(assistant, each); });
    }
    return change;
}

std::string GivenList::State() const {
    std::string text;
    for (const Line& line : m_lines) text += std::format("{}{{\"name\":{},\"scope\":{},\"state\":{},\"problem\":{},\"lacks\":{}}}", text.empty() ? "" : ",", Quoted(line.name), Quoted(line.scope), Quoted(line.state), Quoted(line.problem), Quoted(line.lacks));
    return std::format("{{\"isReading\":{},\"problem\":{},\"lines\":[{}]}}", m_isReading, Quoted(m_problem), text);
}

} // namespace next
