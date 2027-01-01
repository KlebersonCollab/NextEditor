#include "ui/deletion.h"
#include "app/app.h"
#include "platform/host.h"
#include "team_page/page_parts.h"
#include "team_page/shared_deletion.h"
#include "ui/file_work.h"
#include "ui/icons.h"
#include "ui/widgets.h"
#include <algorithm>
#include <imgui_internal.h>

namespace next {
namespace {

/// Seconds that the host may take before the question says that it looks.
constexpr double kSoon = 0.3;
constexpr float kWidth = 480, kFromEdge = 16;

} // namespace

void Deletion::Ask(const App& app, std::string path) {
    std::error_code ignored;
    const bool isFolder = std::filesystem::is_directory(app.Resolve(path), ignored);
    m_path = std::move(path), m_askedAt = ImGui::GetTime();
    m_shared = std::make_shared<SharedDeletion>(app, m_path, isFolder);
}

bool Deletion::DrawButtons(App& app, bool isShared) {
    if (!isShared) {
        if (TextButton(icon::kTrash2, "Move to Recycle Bin", true)) {
            const std::string problem = app.host.MoveToBin(app.Resolve(m_path));
            if (!problem.empty()) app.Notify(LogLevel::Error, "Explorer", m_path + " was not deleted: " + problem);
            else MoveDocuments(app, m_path, ""), app.ScanNow();
            return true;
        }
        ImGui::SameLine();
        return false;
    }
    if (TextButton(icon::kTrash2, "Only on this PC", true)) {
        m_shared->DeleteHere(app);
        app.assets.deletions.push_back(m_shared);
        return true;
    }
    constexpr const char* kForAll = "Delete for the team";
    StayInRow(icon::kUsers, kForAll);
    // Only the person, who saw it there, and not with the key that is for the first button
    m_guard.Begin();
    const ImVec2 from = ImGui::GetCursorScreenPos();
    const bool isOn = m_guard.MayPress(from, {from.x + TextButtonWidth(icon::kUsers, kForAll), from.y + ImGui::GetFrameHeight()}, m_shared->Count()) && app.team.MayPress() && !app.team.IsWaiting();
    if (const double left = m_guard.Left(); left > 0) app.host.WakeIn(left);
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    ImGui::BeginDisabled(!isOn);
    const bool isForAll = TextButton(icon::kUsers, kForAll) && isOn && m_shared->DeleteForAll(app);
    ImGui::EndDisabled();
    ImGui::PopItemFlag();
    if (isForAll) app.assets.deletions.push_back(m_shared);
    else StayInRow(icon::kX, "Cancel");
    return isForAll;
}

void Deletion::Draw(App& app) {
    if (m_path.empty()) return;
    m_shared->Update(app);
    const bool isLooking = m_shared->IsLooking();
    if (const double age = ImGui::GetTime() - m_askedAt; isLooking && age < kSoon) return app.host.WakeIn(kSoon - age);
    constexpr const char* kTitle = "Delete?";
    if (!ImGui::IsPopupOpen(kTitle)) ImGui::OpenPopup(kTitle);
    const ImGuiViewport* const viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({std::min(Px(kWidth), viewport->Size.x - 2 * Px(kFromEdge)), 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(metric::kDialogMargin), Px(metric::kDialogMargin)));
    bool isOver = false;
    if (ImGui::BeginPopupModal(kTitle, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
        const bool isShared = m_shared->IsShared(app);
        if (isLooking) {
            ImGui::TextWrapped("Looking what of %s the team shares...", m_path.c_str());
        } else if (isShared) {
            ImGui::TextWrapped("%s", m_shared->Text().c_str());
            ImGui::TextWrapped("%s", m_shared->Detail().c_str());
            ImGui::Spacing();
            ImGui::TextWrapped("Only on this PC: the team keeps what it shares, and you can download it again.");
            ImGui::TextWrapped("Delete for the team: nobody can download that any more. The others see it under Deleted in the team, and it stays on their disk until they press there.");
        } else {
            ImGui::TextWrapped("%s goes to the Recycle Bin.", m_path.c_str());
        }
        ImGui::Spacing();
        isOver = !isLooking && DrawButtons(app, isShared);
        if (!isOver) isOver = TextButton(icon::kX, "Cancel") || ImGui::Shortcut(ImGuiKey_Escape);
        if (isOver) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
    if (isOver) m_path.clear(), m_shared.reset();
}

} // namespace next
