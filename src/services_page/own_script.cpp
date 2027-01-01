#include "services_page/own_script.h"
#include "app/app.h"
#include "app/hands.h"
#include "platform/files.h"
#include "platform/host.h"
#include "services_page/key_import.h"
#include "settings/settings.h"
#include "ui/icons.h"
#include "ui/item_names.h"
#include "ui/widgets.h"
#include <algorithm>
#include <format>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>
#include <ranges>
#include <string_view>
#include <utility>

namespace next {
namespace {

/// Where the fields begin, and how many lines of arguments are seen at once.
constexpr float kFields = 190, kNumberField = 90;
constexpr int kLines = 10;
/// The arguments of a script that nobody has, one on each line, to show how they are written.
constexpr const char* kExample = "make_model.py\n{front}\n--left\n{left}\n--back\n{back}\n--right\n{right}\n--out\n{out}";

void Wrapped(const std::string& text, ImU32 tint) {
    ImGui::PushStyleColor(ImGuiCol_Text, tint);
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}

/// What the text has between these letters, without what is empty.
Json Parts(std::string_view text, std::string_view between) {
    Json parts = Json::array();
    while (!text.empty()) {
        const size_t end = std::min(text.find_first_of(between), text.size());
        if (end) parts.push_back(text.substr(0, end));
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    return parts;
}

std::string Joined(const Json& parts, std::string_view between) {
    std::string text;
    for (const Json& each : parts) text += (text.empty() ? "" : std::string(between)) + each.get<std::string>();
    return text;
}

void Label(const char* text) {
    ImGui::AlignTextToFramePadding();
    Muted(text);
    ImGui::SameLine(Px(kFields));
}

void TextField(const char* name, const char* hint, std::string& text, float less = 0) {
    Label(name);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - less);
    ImGui::InputTextWithHint((std::string("##") + name).c_str(), hint, &text);
    NameItem(name);
}

void NumberField(const char* name, int& number) {
    ImGui::SetNextItemWidth(Px(kNumberField));
    ImGui::InputInt((std::string("##") + name).c_str(), &number, 0);
    NameItem(name);
}

} // namespace

bool OwnScript::TakePress(const std::string& number) {
    if (number.empty() || number != m_said->press) return false;
    m_said->press.clear();
    return true;
}

Json OwnScript::State() const { return {{"isOpen", m_isOpen}, {"isWaiting", m_said->isWaiting}, {"problem", m_said->problem}}; }

void OwnScript::Open(const Json& known) {
    m_said = std::make_shared<Said>(), m_isOpen = true;
    m_form = {.arguments = kExample, .gives = ".glb"};
    if (!known.is_object()) return;
    m_form = {.name = known.value("name", ""), .program = known.value("program", ""), .folder = known.value("folder", ""), .arguments = Joined(known.value("arguments", Json::array()), "\n"), .gives = Joined(known.value("gives", Json::array()), " "), .minutes = static_cast<int>(known.value("minutes", 60.0))};
    if (const auto number = known.find("number"); number != known.end() && number->is_array() && number->size() == 2) m_form.from = (*number)[0], m_form.to = (*number)[1];
}

Json OwnScript::Written() const {
    Json entry{{"name", m_form.name}, {"program", m_form.program}, {"folder", m_form.folder}, {"arguments", Parts(m_form.arguments, "\r\n")}, {"gives", Parts(m_form.gives, " ,")}, {"minutes", m_form.minutes}};
    if (m_form.arguments.contains("{number}")) entry["number"] = {m_form.from, m_form.to};
    return entry;
}

void OwnScript::Tell(App& app, Json entry) {
    if (IsAgentInput() || isDriven) return;
    m_said = std::make_shared<Said>();
    m_said->press = NewPress(), m_said->isWaiting = true;
    Json asked{{"press", m_said->press}};
    if (!entry.is_null()) asked["entry"] = std::move(entry);
    app.link.Ask("services.own", std::move(asked), [said = m_said](const Json&, const std::string& problem) { said->press.clear(), said->isWaiting = false, said->isKept = problem.empty(), said->problem = problem; });
}

void OwnScript::DrawForm(App& app) {
    const bool canPick = !app.host.IsHidden();
    const float button = ImGui::CalcTextSize(Labeled(icon::kFolderOpen, "Choose").c_str()).x + 2 * ImGui::GetStyle().FramePadding.x + ImGui::GetStyle().ItemSpacing.x;
    const auto pick = [&](const char* id, bool isWorking) {
        ImGui::SameLine();
        ImGui::PushID(id);
        ImGui::BeginDisabled(!canPick || isWorking);
        const bool isPressed = TextButton(icon::kFolderOpen, "Choose");
        ImGui::EndDisabled();
        ImGui::PopID();
        return isPressed;
    };
    TextField("Name of the script", "Our generator", m_form.name);
    TextField("Program", "D:/Tools/python/python.exe", m_form.program, button);
    if (pick("program", m_program.IsWorking())) app.host.PickFile(m_program, L"Programs", L"*.exe");
    TextField("Starts in the folder", "D:/Tools/generator", m_form.folder, button);
    if (pick("folder", m_folder.IsWorking())) app.host.PickFolder(m_folder);
    Label("Arguments");
    ImGui::InputTextMultiline("##arguments", &m_form.arguments, {ImGui::GetContentRegionAvail().x, ImGui::GetTextLineHeight() * kLines + 2 * ImGui::GetStyle().FramePadding.y});
    NameItem("Arguments");
    ImGui::Indent(Px(kFields));
    Wrapped("One on each line. NextEditor fills in {front}, {left}, {back} and {right} with the pictures, {words-file} with a file that has the words, {number} with another number for each model, and {out} with a new folder for what the script makes. A picture that nobody gave goes away, with the option on the line before it.", color::kMuted);
    ImGui::Unindent(Px(kFields));
    TextField("It makes", ".glb .obj", m_form.gives);
    if (m_form.arguments.contains("{number}")) {
        Label("Number, from and to");
        NumberField("Smallest number", m_form.from);
        ImGui::SameLine();
        NumberField("Largest number", m_form.to);
    }
    Label("Minutes at most");
    NumberField("Minutes at most", m_form.minutes);
    Wrapped("It runs as you do: it can read and write all that you can, and {out} does not keep it inside. Name only a script that you trust.", color::kGold);
}

void OwnScript::DrawNamed(App& app, const Json& known, bool canAsk) {
    Wrapped("On: " + known.value("name", ""), color::kGreen);
    Wrapped(known.value("program", "") + "  " + Joined(known.value("arguments", Json::array()), " "), color::kMuted);
    if (TextButton(icon::kPencil, "Change the script")) Open(known);
    ImGui::SameLine();
    ImGui::BeginDisabled(!canAsk);
    if (TextButton(icon::kPower, "Turn the script off")) Tell(app, nullptr);
    ImGui::EndDisabled();
    Tooltip("What it makes now ends, and what waits for it too");
}

void OwnScript::Draw(App& app, const Json& known) {
    if (const auto program = m_program.Take(); program && !program->empty()) m_form.program = PathText(*program);
    if (const auto folder = m_folder.Take(); folder && !folder->empty()) m_form.folder = PathText(*folder);
    if (std::exchange(m_said->isKept, false)) m_isOpen = false;
    ImGui::PushID("own-script");
    ImGui::Spacing();
    PushText(GetFonts().bold, metric::kText);
    ImGui::TextUnformatted("Your own 3D script");
    ImGui::PopFont();
    Wrapped("A program of yours that makes 3D models on the graphics card of this computer. It is Our 3D in the list of 3D models: a session asks it as it asks Meshy, one model at a time. It costs no money, so nobody asks you before it runs.", color::kMuted);
    if (!m_said->problem.empty()) Wrapped(m_said->problem, color::kGold);
    ImGui::BeginDisabled(IsAgentInput() || isDriven);
    const bool canAsk = GetSettings().On("remote.enabled");
    if (!canAsk) {
        Wrapped("To name it or to turn it off, turn on the setting \"Let other programs control the editor\". With it off, NextEditor cannot make sure that it was you who pressed the button. You can turn it off again afterwards.", color::kGold);
        if (TextButton(icon::kPower, "Turn it on")) GetSettings().layers.editor["remote.enabled"] = true;
    }
    ImGui::BeginDisabled(m_said->isWaiting);
    if (m_isOpen) {
        DrawForm(app);
        ImGui::BeginDisabled(!canAsk);
        if (TextButton(icon::kCheck, "Keep the script", true)) Tell(app, Written());
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (TextButton(icon::kX, "Cancel")) m_isOpen = false, m_said = std::make_shared<Said>();
    } else if (known.is_object()) {
        DrawNamed(app, known, canAsk);
    } else if (TextButton(icon::kPlus, "Name a script")) {
        Open(known);
    }
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    ImGui::PopID();
}

} // namespace next
