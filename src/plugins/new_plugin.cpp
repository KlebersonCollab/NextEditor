#include "plugins/new_plugin.h"
#include "app/app.h"
#include "ui/icons.h"
#include "ui/widgets.h"
#include <format>
#include <imgui_stdlib.h>

namespace next {
namespace {

constexpr const char* kTitle = "New plugin";

} // namespace

void NewPlugin::Draw(App& app) {
    if (m_open) {
        ImGui::OpenPopup(kTitle);
        m_name.clear(), m_problem.clear();
        m_open = false;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({Px(520), 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(metric::kDialogMargin), Px(metric::kDialogMargin)));
    bool keep = true;
    m_visible = ImGui::BeginPopupModal(kTitle, &keep, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    if (m_visible) {
        DrawQuestion(app);
        if (ImGui::Shortcut(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

void NewPlugin::DrawQuestion(App& app) {
    const FieldRow row;
    Muted("Name");
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(-1);
    const bool entered = ImGui::InputTextWithHint("##name", "Fog tools", &m_name, ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::Spacing();
    if (ImGui::RadioButton("Lua", !m_isPython)) m_isPython = false;
    ImGui::SameLine(0, Px(24));
    if (ImGui::RadioButton("Python", m_isPython)) m_isPython = true;
    ImGui::Spacing();
    const std::string id = PluginIdOf(m_name);
    if (!m_problem.empty()) Tinted(Labeled(icon::kCircleAlert, m_problem).c_str(), color::kRed);
    else Muted(id.empty() ? "It starts with one command and one panel that work" : std::format("Goes to {}/{}", kPluginFolder, id).c_str());
    ImGui::Spacing();
    ImGui::BeginDisabled(id.empty());
    if (TextButton(icon::kPlus, "Make it", true) || (entered && !id.empty())) {
        m_problem = app.plugins.Make(app, m_name, m_isPython);
        if (m_problem.empty()) ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
}

} // namespace next
