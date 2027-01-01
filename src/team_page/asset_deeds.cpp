#include "team_page/asset_deeds.h"
#include "app/app.h"
#include "team_page/asset_words.h"
#include "ui/icons.h"
#include "ui/widgets.h"
#include <algorithm>
#include <imgui.h>

namespace next {
namespace {

constexpr const char* kMenu = "##asset-menu";

struct AssetDeed {
    std::string label, hint;
    const char* icon = "";
    const char* operation = "";
    std::string take;
};

/// What the person can do with it, the nearest first.
std::vector<AssetDeed> DeedsOf(const App& app, const AssetLine& line) {
    if (!line.IsUndecided()) return {};
    if (line.group == AssetGroup::Renamed) return {{"Rename here too", "The file here gets this name. Nothing is downloaded", icon::kPencil, "team.rename-too", ""}};
    if (line.group == AssetGroup::Deleted)
        return {{"Delete here too", "The one here goes to the Recycle Bin", icon::kTrash2, "team.delete-too", ""}, {"Keep it", "It is an asset again for the whole team", icon::kCheck, "team.keep", ""}};
    std::vector<const AssetVersion*> others;
    for (const AssetVersion& version : line.versions)
        if (!version.id.empty() && version.id != line.here) others.push_back(&version);
    std::vector<AssetDeed> deeds;
    for (const AssetVersion* other : others)
        deeds.push_back({"Get " + WhoseOf(app, line, *other) + "'s", SizeText(other->size) + ", " + WholeTime(other->time) + (line.here.empty() ? "" : ". The one here goes to the Recycle Bin"), icon::kDownload, "team.take", other->id});
    if (!line.IsMineOne()) return deeds;
    for (const AssetVersion* other : others)
        deeds.push_back({others.size() == 1 ? "Get both" : "Get " + WhoseOf(app, line, *other) + "'s beside mine", "It comes beside the one here, with a name of its own, and the one here counts for the team", icon::kCopy, "team.take-both", other->id});
    deeds.push_back({"Mine counts", "The one here is the newest for the whole team, and nothing is downloaded", icon::kCheck, "team.mine-counts", ""});
    return deeds;
}

} // namespace

void OpenDeedMenu(App& app, const AssetLine& line) {
    if (line.IsUndecided() || line.CanDelete()) app.assets.menu = AssetsDesk::Menu{line, ImGui::GetTime()};
}

void DrawDeeds(App& app, const AssetLine& line, float width, bool isOn) {
    const std::vector<AssetDeed> deeds = DeedsOf(app, line);
    const float gap = Px(metric::kGap);
    float all = 0;
    for (const AssetDeed& deed : deeds) all += TextButtonWidth("", deed.label.c_str()) + gap;
    const float place = all - gap <= width ? width : width - Px(metric::kAction) - gap;
    float used = 0;
    for (const AssetDeed& deed : deeds) {
        const float own = TextButtonWidth("", deed.label.c_str());
        if (used + own > place) {
            if (IconButton("more", icon::kEllipsis, ("More for " + NameOf(line.path)).c_str())) OpenDeedMenu(app, line);
            return;
        }
        ImGui::BeginDisabled(!isOn);
        if (TextButton("", deed.label.c_str())) app.assets.Do(app, deed.operation, line, deed.take);
        ImGui::EndDisabled();
        Tooltip(deed.hint.c_str());
        ImGui::SameLine(0, gap);
        used += own + gap;
    }
}

void DrawDeedMenu(App& app) {
    std::optional<AssetsDesk::Menu>& menu = app.assets.menu;
    if (!menu) return;
    if (menu->isNew) ImGui::OpenPopup(kMenu), menu->isNew = false;
    if (!BeginMenuPopup(kMenu)) return menu.reset();
    const AssetLine line = menu->line;
    const std::vector<AssetLine>& lines = app.assets.List()->lines;
    const auto now = std::ranges::lower_bound(lines, line.path, {}, &AssetLine::path);
    const bool isSame = now != lines.end() && now->path == line.path && now->Number() == line.Number();
    // The second click of a double one is for what opened it
    const bool isOn = ImGui::GetTime() - menu->openedAt > ImGui::GetIO().MouseDoubleClickTime && app.team.MayPress() && !app.team.IsWaiting();
    for (const AssetDeed& deed : DeedsOf(app, line)) {
        if (MenuEntry(deed.label.c_str(), deed.icon, nullptr, false, isOn)) app.assets.Do(app, deed.operation, line, deed.take);
        Tooltip(deed.hint.c_str());
    }
    if (line.CanDelete() && line.IsUndecided()) ImGui::Separator();
    if (line.CanDelete() && MenuEntry("Delete for all...", icon::kTrash2, nullptr, false, isOn)) app.assets.AskDelete(app, line);
    if (!isSame) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

} // namespace next
