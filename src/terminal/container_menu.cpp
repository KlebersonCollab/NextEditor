#include "terminal/container_menu.h"
#include "agent/tool_look.h"
#include "agent/view_parts.h"
#include "app/app.h"
#include "app/hands.h"
#include "app/panels.h"
#include "platform/files.h"
#include "platform/host.h"
#include "platform/json_text.h"
#include "terminal/container_ports.h"
#include "terminal/terminal.h"
#include "ui/icons.h"
#include "ui/item_names.h"
#include "ui/widgets.h"
#include <algorithm>
#include <format>
#include <imgui.h>
#include <imgui_stdlib.h>

namespace next {
namespace {

namespace fs = std::filesystem;

/// A change of the files is in the menu after so long.
constexpr double kLookAgain = 2;
/// A button that says yes is off for so long, so that a click meant for what was there before is no answer.
constexpr double kMayAnswer = 0.4;
constexpr float kBoxWidth = 620;
/// More lines than fit in it can be rolled.
constexpr float kLinesHeight = 300;
constexpr const char* kUsualFile = ".devcontainer/devcontainer.json";
constexpr const char* kDockerPage = "https://docs.docker.com/desktop/setup/install/windows-install/";

/// A line of a file that anybody can have written, as one line that hides nothing of itself.
std::string Plain(std::string text) {
    std::ranges::replace_if(text, [](char each) { return static_cast<unsigned char>(each) < ' ' || each == 0x7f; }, ' ');
    return text;
}

/// The name of a container for a menu, where two # hide the rest.
std::string ForMenu(std::string name) {
    for (size_t at = name.find("##"); at != std::string::npos; at = name.find("##")) name.erase(at, 1);
    return name;
}

/// What docker takes as the name of an image, and never as an option.
bool IsImageName(const std::string& text) {
    const auto isLetter = [](char each) { return (each >= 'a' && each <= 'z') || (each >= 'A' && each <= 'Z') || (each >= '0' && each <= '9'); };
    return !text.empty() && isLetter(text.front()) && std::ranges::all_of(text, [&](char each) { return isLetter(each) || std::string_view("._-/:@").contains(each); });
}

} // namespace

// ─── What there is ──────────────────────────────────────────────────────────

const ContainerMenu::Found& ContainerMenu::Look(const App& app) const {
    const fs::path folder = app.HasFolder() ? app.folder : fs::path();
    if (std::optional<Found> found = m_looking.Take()) m_found = std::move(*found);
    if (m_found.folder != folder) m_found = {folder, {}, false}, m_lookedAt = -1, m_looking.Drop();
    if (folder.empty() || m_looking.IsWorking() || (m_lookedAt >= 0 && ImGui::GetTime() - m_lookedAt < kLookAgain)) return m_found;
    m_lookedAt = ImGui::GetTime();
    m_looking.Start([folder] {
        Found found{folder, {}, false};
        for (const fs::path& file : FindDevcontainers(folder)) found.files.push_back({file, ForMenu(NameOfContainer(folder, file))});
        found.hasDocker = !found.files.empty() && !FindDocker().empty();
        return found;
    });
    return m_found;
}

bool ContainerMenu::HasFile(const App& app) const { return !Look(app).files.empty(); }

bool ContainerMenu::CanUseImage(const App& app) const { return app.HasFolder() && Look(app).files.empty() && !m_looking.IsWorking(); }

bool ContainerMenu::MayStart(App& app) {
    if (IsAgentInput() || isDriven) return app.Log(LogLevel::Warning, "Container", "Only the person starts, stops or changes the container of a project"), false;
    if (app.chat.IsFolderTrusted()) return true;
    app.chat.AskTrust("A devcontainer.json is a program: it says what Docker downloads and runs. After your yes, open the container again.");
    return false;
}

// ─── What the person starts ─────────────────────────────────────────────────

void ContainerMenu::DrawEntries(App& app) {
    const Found& found = Look(app);
    if (found.files.empty()) return;
    ImGui::Separator();
    if (!found.hasDocker) {
        if (MenuEntry("Container (Docker is not installed)", icon::kBox) && !IsAgentInput() && !isDriven) OpenLink(app, kDockerPage);
        ImGui::SetItemTooltip("Opens the page of Docker. NextEditor installs nothing.\nRead the terms there: larger companies need a paid plan.");
        return;
    }
    fs::path opens;
    for (const File& file : found.files) {
        ImGui::PushID(PathText(file.path).c_str());
        if (MenuEntry(std::format("Container ({})", file.name).c_str(), icon::kBox)) opens = file.path;
        ImGui::PopID();
    }
    if (!opens.empty()) Open(app, opens);
}

void ContainerMenu::DrawDeedEntries(App& app, const fs::path& file) {
    const Found& found = Look(app);
    if (file.empty() || !std::ranges::contains(found.files, file, &File::path)) return;
    ImGui::Separator();
    std::optional<ContainerDeed> deed;
    if (MenuEntry("Ports...", icon::kPlug)) ShowPorts(app, file);
    if (MenuEntry("Stop Container...", icon::kSquare)) deed = ContainerDeed::Stop;
    if (MenuEntry("Rebuild Container...", icon::kHammer)) deed = ContainerDeed::Rebuild;
    if (MenuEntry("Take Away Container...", icon::kTrash2)) deed = ContainerDeed::TakeAway;
    if (deed) Ask(app, *deed, file);
}

void ContainerMenu::Open(App& app, const fs::path& path) {
    const Found found = Look(app);
    const auto file = path.empty() ? found.files.begin() : std::ranges::find(found.files, path, &File::path);
    if (file == found.files.end() || !MayStart(app)) return;
    WorkOnContainer(app, ContainerDeed::Open, file->path, file->name);
}

void ContainerMenu::Ask(App& app, ContainerDeed deed, const fs::path& path) {
    const Found found = Look(app);
    auto file = std::ranges::find(found.files, path.empty() ? ContainerInFront() : path, &File::path);
    if (file == found.files.end()) file = found.files.begin();
    if (file != found.files.end() && MayStart(app)) m_deed = Deed{deed, *file};
}

void ContainerMenu::UseImage(App& app) {
    if (CanUseImage(app) && MayStart(app)) m_image = "", m_problem.clear();
}

void ContainerMenu::ShowPorts(App& app, const fs::path& path) {
    const Found found = Look(app);
    auto file = std::ranges::find(found.files, path.empty() ? ContainerInFront() : path, &File::path);
    if (file == found.files.end()) file = found.files.begin();
    if (file != found.files.end() && MayStart(app)) m_ports = *file;
}

// ─── The questions ──────────────────────────────────────────────────────────

bool ContainerMenu::IsAsking() const { return m_deed || m_image || m_ports || AskingContainer().second; }

bool ContainerMenu::BeginBox(const std::string& title, const std::string& key) {
    const std::string name = title + kContainerQuestion;
    if (!ImGui::IsPopupOpen(name.c_str())) ImGui::OpenPopup(name.c_str());
    if (m_shown != key) m_shown = key, m_shownAt = ImGui::GetTime();
    ImGui::SetNextWindowPos(FrontViewport()->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({Px(kBoxWidth), 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(metric::kDialogMargin), Px(metric::kDialogMargin)));
    if (ImGui::BeginPopupModal(name.c_str(), nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) return true;
    ImGui::PopStyleVar();
    return false;
}

void ContainerMenu::EndBox() {
    ImGui::EndPopup();
    ImGui::PopStyleVar();
}

bool ContainerMenu::Yes(App& app, const char* icon, const char* text) {
    const bool isNew = ImGui::GetTime() - m_shownAt < kMayAnswer;
    if (isNew) app.host.Wake(); // so that the button comes on by itself
    m_mayAnswer = !isNew && !IsAgentInput() && !isDriven;
    ImGui::BeginDisabled(!m_mayAnswer);
    const bool isPressed = TextButton(icon, text);
    ImGui::EndDisabled();
    ImGui::SameLine();
    return isPressed && m_mayAnswer;
}

namespace {

/// The button that changes nothing. Enter is it too, wherever the keyboard is.
bool No(const char* text) {
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    bool isPressed = TextButton(icon::kX, text, true);
    for (const ImGuiKey key : {ImGuiKey_Escape, ImGuiKey_Enter, ImGuiKey_KeypadEnter}) isPressed |= ImGui::Shortcut(key);
    return isPressed;
}

void DrawReaches(const std::vector<ContainerReach>& reaches, bool isOfImage) {
    if (std::ranges::none_of(reaches, [&](const ContainerReach& each) { return each.isOfImage == isOfImage; })) return;
    if (isOfImage) Wrapped("From the label of its image, which its maker wrote:", color::kMuted);
    if (!ImGui::BeginTable(isOfImage ? "##image" : "##file", 2)) return;
    ImGui::TableSetupColumn("##what", ImGuiTableColumnFlags_WidthStretch, 0.4f);
    ImGui::TableSetupColumn("##line", ImGuiTableColumnFlags_WidthStretch, 0.6f);
    for (const ContainerReach& each : reaches) {
        if (each.isOfImage != isOfImage) continue;
        ImGui::TableNextColumn();
        Wrapped(each.what, color::kGold);
        ImGui::TableNextColumn();
        Wrapped(Plain(each.line), color::kText);
    }
    ImGui::EndTable();
}

} // namespace

void ContainerMenu::DrawDeed(App& app) {
    const ContainerDeed deed = m_deed->deed;
    const char* verb = deed == ContainerDeed::Stop ? "Stop" : deed == ContainerDeed::Rebuild ? "Rebuild" : "Take Away";
    const std::string title = std::format("{} the container of {}?", deed == ContainerDeed::TakeAway ? "Take away" : verb, m_deed->file.name);
    if (!BeginBox(title, title)) return;
    if (deed == ContainerDeed::Stop) {
        Wrapped("What runs in it ends, also in the terminals of other windows. Its files stay, and the next terminal starts it again.", color::kText);
    } else if (deed == ContainerDeed::Rebuild) {
        Wrapped("What runs in it ends, and what is only inside of it is gone: programs that were installed by hand, and files outside of the project and of its volumes.", color::kText);
        ImGui::Spacing();
        Wrapped("The new one is made first. When that fails, the container of now stays. The project is on this PC and its volumes stay.", color::kMuted);
    } else {
        Wrapped("The container is deleted with what is only inside of it. The project is on this PC and stays.", color::kText);
        ImGui::Spacing();
        Checkbox("Its volumes too. What is in them is gone", &m_deed->andVolumes);
        NameItem("Its volumes too");
    }
    ImGui::Spacing();
    bool goes = Yes(app, deed == ContainerDeed::Stop ? icon::kSquare : deed == ContainerDeed::Rebuild ? icon::kHammer : icon::kTrash2, verb);
    const bool stays = No("Cancel");
    goes &= !stays;
    if (goes || stays) ImGui::CloseCurrentPopup();
    EndBox();
    if (!goes && !stays) return;
    const Deed asked = *std::exchange(m_deed, {});
    if (goes) WorkOnContainer(app, asked.andVolumes ? ContainerDeed::TakeAwayWithVolumes : deed, asked.file.path, asked.file.name);
}

void ContainerMenu::DrawImage(App& app) {
    if (!BeginBox("Use an image", "image")) return;
    Wrapped(std::format("Writes {} with this image, and opens a terminal in its container. Docker downloads an image that is not on this PC.", kUsualFile), color::kText);
    ImGui::Spacing();
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(-FLT_MIN);
    bool goes = ImGui::InputTextWithHint("##name", "debian:12", &*m_image, ImGuiInputTextFlags_EnterReturnsTrue);
    NameItem("Name of the image");
    if (!m_problem.empty()) Wrapped(m_problem, color::kRed);
    ImGui::Spacing();
    goes = (Yes(app, icon::kCheck, "Write and Open") || goes) && m_mayAnswer;
    const bool stays = TextButton(icon::kX, "Cancel", true) || ImGui::Shortcut(ImGuiKey_Escape);
    if (goes && !stays) {
        std::erase(*m_image, ' ');
        std::error_code failed;
        const fs::path file = app.folder / fs::path(kUsualFile);
        if (!IsImageName(*m_image)) m_problem = "This is no name of an image. It looks like debian:12 or ghcr.io/owner/name:tag";
        else if (!FindDevcontainers(app.folder).empty()) m_problem = "The project has a devcontainer.json now";
        else if (fs::create_directories(file.parent_path(), failed); failed) m_problem = "The folder .devcontainer could not be made: " + failed.message();
        else m_problem = WriteWhole(file, Json{{"image", *m_image}}.dump(4) + "\n");
        goes = m_problem.empty();
        if (goes) m_lookedAt = -1;
    }
    if (goes || stays) ImGui::CloseCurrentPopup();
    EndBox();
    if (!goes && !stays) return;
    m_image.reset();
    const fs::path file = app.folder / fs::path(kUsualFile);
    if (goes) WorkOnContainer(app, ContainerDeed::Open, file, ForMenu(NameOfContainer(app.folder, file)));
}

void ContainerMenu::DrawOfWork(App& app) {
    const auto [terminal, work] = AskingContainer();
    const std::optional<ContainerQuestion> question = work ? work->Question() : std::nullopt;
    if (!question) return;
    using Kind = ContainerQuestion::Kind;
    std::string key = std::format("{} {} {}", terminal, static_cast<int>(question->kind), question->text);
    for (const ContainerReach& each : question->reaches) key += "\n" + each.what + "\t" + each.line + "\t" + each.value;
    if (!BeginBox(question->kind == Kind::StartDocker ? "Start Docker?" : question->kind == Kind::Features ? "Start without the features?" : "Let the container reach this PC?", key)) return;
    Wrapped(question->text, color::kText);
    if (!question->reaches.empty()) {
        ImGui::Spacing();
        ImGui::SetNextWindowSizeConstraints({0, 0}, {FLT_MAX, Px(kLinesHeight)});
        ImGui::BeginChild("##lines", {0, 0}, ImGuiChildFlags_AutoResizeY);
        DrawReaches(question->reaches, false);
        DrawReaches(question->reaches, true);
        ImGui::EndChild();
    }
    ImGui::Spacing();
    std::optional<ContainerAnswer> answer;
    if (question->kind == Kind::StartDocker && Yes(app, icon::kPlay, "Start Docker")) answer = ContainerAnswer::Yes;
    if (question->kind == Kind::Features && Yes(app, icon::kPlay, "Start without them")) answer = ContainerAnswer::Without;
    if (question->kind == Kind::Reaches) {
        if (Yes(app, icon::kPlay, "Start it so")) answer = ContainerAnswer::Yes;
        if (Yes(app, icon::kPlay, "Start without these")) answer = ContainerAnswer::Without;
    }
    if (No(question->kind == Kind::Reaches ? "No" : "Not now")) answer = ContainerAnswer::No;
    if (answer) ImGui::CloseCurrentPopup();
    EndBox();
    if (answer) work->Answer(*answer);
}

void ContainerMenu::DrawPortList(App& app) {
    const std::string title = "Ports of " + m_ports->name;
    if (!BeginBox(title, title)) return;
    m_mayAnswer = !IsAgentInput() && !isDriven;
    DrawPorts(app, m_ports->path);
    ImGui::Spacing();
    // Enter is for the field, so only Escape is the button too.
    const bool isDone = TextButton(icon::kX, "Done", true) || ImGui::Shortcut(ImGuiKey_Escape);
    if (isDone) ImGui::CloseCurrentPopup();
    EndBox();
    if (isDone) m_ports.reset();
}

void ContainerMenu::DrawQuestion(App& app) {
    Look(app); // so that the commands know it before the first menu opens
    m_mayAnswer = false;
    if (m_deed) DrawDeed(app);
    else if (m_image) DrawImage(app);
    else if (AskingContainer().second) DrawOfWork(app);
    else if (m_ports) DrawPortList(app);
    else m_shown.clear();
}

std::string ContainerMenu::State() const {
    if (m_found.folder.empty()) return "";
    Json files = Json::array();
    for (const File& each : m_found.files) files.push_back(each.name);
    Json lines = Json::array();
    std::string asks = m_deed ? "deed" : m_image ? "image" : m_ports ? "ports" : "";
    if (const ContainerWork* work = AskingContainer().second)
        if (const std::optional<ContainerQuestion> question = work->Question()) {
            asks = question->kind == ContainerQuestion::Kind::StartDocker ? "docker" : question->kind == ContainerQuestion::Kind::Features ? "features" : "reaches";
            for (const ContainerReach& each : question->reaches) lines.push_back(each.line);
        }
    return std::format("\"containers\":{},\"containerAsks\":{},\"containerLines\":{},\"containerMayAnswer\":{},{}", files.dump(), Quoted(asks), lines.dump(-1, ' ', false, Json::error_handler_t::replace), m_mayAnswer, PortsState());
}

} // namespace next
