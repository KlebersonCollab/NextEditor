#include "app/app.h"
#include "app/panels.h"
#include "ui/icons.h"
#include "ui/widgets.h"

namespace next {
namespace {

/// Saves what is listed. What cannot be saved stays open, with its message.
void SaveAll(App& app, const std::string& only) {
    for (size_t i = 0; i < app.documents.size(); ++i)
        if (!only.empty() && app.documents[i].Name() != only) continue;
        else if (const std::shared_ptr<Editor> editor = app.documents[i].editor; editor && editor->IsDirty() && editor->CanSave()) editor->Save(app);
}

} // namespace

void DrawUnsaved(App& app) {
    if (!app.leaving) return;
    constexpr const char* kTitle = "Do you want to save the changes?";
    if (!ImGui::IsPopupOpen(kTitle)) ImGui::OpenPopup(kTitle);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({Px(560), 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(metric::kDialogMargin), Px(metric::kDialogMargin)));
    bool goes = false, stays = false;
    if (ImGui::BeginPopupModal(kTitle, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
        Muted("Your changes will be lost if you do not save them:");
        for (const std::string& name : app.Unsaved(app.leaving->only)) ImGui::BulletText("%s", name.c_str());
        ImGui::Spacing();
        if (TextButton(icon::kSave, "Save", true)) {
            SaveAll(app, app.leaving->only);
            goes = app.Unsaved(app.leaving->only).empty();
            stays = !goes;
        }
        ImGui::SameLine();
        goes |= TextButton(icon::kTrash2, "Don't Save");
        ImGui::SameLine();
        stays |= TextButton(icon::kX, "Cancel") || ImGui::Shortcut(ImGuiKey_Escape);
        if (goes || stays) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
    if (!goes && !stays) return;
    const std::function<void(App&)> then = std::move(app.leaving->then);
    app.leaving.reset();
    if (goes) then(app);
}

} // namespace next
