#include "mods/mods_page.h"
#include "app/app.h"
#include "app/commands.h"
#include "mods/mods.h"
#include "platform/host.h"
#include "ui/icons.h"
#include "ui/item_names.h"
#include "ui/widgets.h"
#include <format>

namespace next {
namespace {

constexpr float kRowHeight = 52;

struct Look {
    const char* text;
    const char* icon;
    ImU32 tint;
};

Look LookOf(const Mod& mod) {
    if (!mod.isAllowed) return {"Waits for you to allow it", icon::kShieldCheck, color::kGold};
    if (mod.isOldVersion) return {"Running the version of before", icon::kTriangleAlert, color::kGold};
    if (mod.state == ModState::Failed) return {"Stopped by an error", icon::kCircleAlert, color::kRed};
    if (mod.state == ModState::Off) return {"Off", icon::kPower, color::kFaint};
    return mod.error.empty() ? Look{"Running", icon::kCircleCheck, color::kGreen} : Look{"Running, a part of it stopped", icon::kTriangleAlert, color::kGold};
}

void DrawRow(App& app, Mod& mod, std::string& selected) {
    const float height = Px(kRowHeight), inner = Px(metric::kMargin), width = ImGui::GetContentRegionAvail().x;
    const ImVec2 from = ImGui::GetCursorPos();
    const Look look = LookOf(mod);
    ImGui::PushID(mod.path.c_str());
    ImGui::SetNextItemAllowOverlap();
    if (ImGui::Selectable("##mod", mod.path == selected, 0, {0, height})) selected = mod.path;
    NameItem(mod.name);
    ImGui::SetCursorPos({from.x + inner, from.y + inner});
    PushText(GetFonts().bold, metric::kText);
    ClippedText(Labeled(icon::kZap, mod.name).c_str(), width - Px(metric::kCheckbox) - 3 * inner, color::kText);
    ImGui::PopFont();
    ImGui::SetCursorPos({from.x + inner, from.y + inner + Px(metric::kLine + 2)});
    ClippedText(Labeled(look.icon, look.text).c_str(), width - 2 * inner, look.tint);
    ImGui::SetCursorPos({from.x + width - Px(metric::kCheckbox) - inner, from.y + inner - Px(2)});
    bool isOn = mod.enabled;
    // Whoever has not allowed it yet reads first what that means, in the details.
    if (Checkbox("##enabled", &isOn)) mod.isAllowed ? app.mods.SetEnabled(app, mod, isOn) : void(selected = mod.path);
    Tooltip(!mod.isAllowed ? "Look at it" : mod.enabled ? "Turn off" : "Turn on");
    ImGui::SetCursorPos({from.x, from.y + height + Px(metric::kGap)});
    ImGui::Dummy({1, 0});
    ImGui::PopID();
}

} // namespace

void DrawModRows(App& app, const std::string& filter, std::string& selected) {
    bool isEmpty = true;
    for (Mod& mod : app.mods.all) {
        if (!Matches(mod.name, filter)) continue;
        DrawRow(app, mod, selected);
        isEmpty = false;
    }
    if (isEmpty) SectionNote(filter.empty() ? "None yet. A mod is one file in Python that changes the editor while you write it" : "No mod found");
    if (filter.empty()) CommandButton(app, "mods.new"), ImGui::SameLine(), CommandButton(app, "mods.folder"), ImGui::SameLine(), CommandButton(app, "mods.reload");
}

void DrawModDetails(App& app, Mod& mod) {
    PushText(GetFonts().bold, metric::kHeading);
    ImGui::TextUnformatted(mod.name.c_str());
    ImGui::PopFont();
    ImGui::TextWrapped("A mod runs inside of the editor. Saving its file puts the new version to use.");
    ImGui::Spacing();
    if (!mod.isAllowed) {
        ImGui::PushStyleColor(ImGuiCol_Text, color::kGold);
        ImGui::TextWrapped("It would run on this computer with the same access as you, so look at its code first.");
        ImGui::PopStyleColor();
        if (TextButton(icon::kShieldCheck, "Allow and start", true)) app.mods.SetEnabled(app, mod, true);
        ImGui::SameLine();
    }
    if (TextButton(icon::kFileCode, "Open code")) app.OpenText(mod.errorPath.empty() ? mod.code : mod.errorPath, mod.errorLine);
    if (mod.isAllowed) {
        ImGui::SameLine();
        if (TextButton(icon::kPower, mod.enabled ? "Turn off" : "Turn on")) app.mods.SetEnabled(app, mod, !mod.enabled);
        ImGui::SameLine();
        ImGui::BeginDisabled(!mod.enabled);
        if (TextButton(icon::kRefreshCw, "Reload")) mod.hasToLoad = true;
        ImGui::EndDisabled();
    }
    ImGui::Spacing();
    if (Section("State")) {
        const Look look = LookOf(mod);
        FieldLabel("Now");
        Tinted(Labeled(look.icon, look.text).c_str(), look.tint);
        if (!mod.error.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, color::kRed);
            ImGui::TextWrapped("%s", mod.errorLine ? std::format("{}, line {}: {}", mod.errorPath, mod.errorLine, mod.error).c_str() : mod.error.c_str());
            ImGui::PopStyleColor();
            Muted("The editor goes on. Correct the code and save.");
        }
    }
    if (Section("What it adds")) {
        for (const ModPanelState& panel : Mods::PanelsOf(mod)) {
            bool isOpen = app.mods.IsOpen(panel);
            if (Checkbox(("Panel: " + panel.title).c_str(), &isOpen)) app.mods.ShowPanel(panel, isOpen);
        }
        std::string chosen;
        for (const ModCommand& command : app.mods.Commands())
            if (command.path == mod.path && !command.isPanel && TextButton(icon::kZap, command.title.c_str())) chosen = command.id;
        if (!chosen.empty()) app.mods.RunCommand(app, chosen);
        if (!mod.version) Muted("Nothing while it is not running");
    }
    if (Section("Origin")) {
        ReadOnlyField("For", mod.place == PluginPlace::Folder ? "This folder" : "You, in every folder");
        FieldLabel("File");
        if (ImGui::TextLink(mod.path.c_str())) app.host.OpenFolder(app.Resolve(mod.path).parent_path());
    }
}

} // namespace next
