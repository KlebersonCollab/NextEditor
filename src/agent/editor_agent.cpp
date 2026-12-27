#include "agent/editor_agent.h"
#include "app/app.h"
#include "ui/blocks.h"
#include "ui/widgets.h"
#include <imgui_internal.h>

namespace next {
namespace {

constexpr const char* kWindow = "Agent###AgentPage";

} // namespace

void AgentEditor::BuildLayout(ImGuiID space, ImVec2 size) {
    const Blocks blocks = SplitBlocks(space, size, Kind(), {});
    ImGui::DockBuilderDockWindow(kWindow, blocks.center);
}

void AgentEditor::Draw(App& app) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    const bool isSeen = BeginPanel(kWindow, nullptr);
    ImGui::PopStyleVar();
    if (isSeen) app.chat.Draw(app);
    ImGui::End();
}

} // namespace next
