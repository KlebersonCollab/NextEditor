#include "team_page/asset_marks.h"
#include "app/app.h"
#include "platform/host.h"
#include "team_page/asset_words.h"
#include "ui/icons.h"
#include "ui/widgets.h"
#include <algorithm>
#include <format>

namespace next {
namespace {

struct Marks {
    AssetGroup group;
    AssetMark file, folder;
};

/// The gravest first. What is changed only here needs nothing from the person.
constexpr Marks kMarks[] = {
    {AssetGroup::Both, {icon::kTriangleAlert, &color::kGold, "Changed here and by somebody else. Choose in the view Assets"}, {icon::kTriangleAlert, &color::kGold, "Inside: changed here and by somebody else. Choose in the view Assets"}},
    {AssetGroup::Deleted, {icon::kTrash2, &color::kGold, "Somebody deleted it. Choose in the view Assets"}, {icon::kTrash2, &color::kGold, "Inside: deleted by somebody. Choose in the view Assets"}},
    {AssetGroup::Renamed, {icon::kPencil, &color::kGold, "Somebody gave it another name. Choose in the view Assets"}, {icon::kPencil, &color::kGold, "Inside: somebody gave another name. Choose in the view Assets"}},
    {AssetGroup::Behind, {icon::kArrowDown, &color::kBlue, "Behind: somebody has a newer one"}, {icon::kArrowDown, &color::kBlue, "Behind: somebody has newer ones of what is inside"}},
    {AssetGroup::NotHere, {icon::kDownload, &color::kMuted, "The team has it and this PC does not"}, {icon::kDownload, &color::kMuted, "The team has more in this folder than there is here"}},
};
constexpr AssetMark kComes{icon::kDownload, &color::kAccent, "It comes. The view Assets says how far it is"};

const AssetMark* MarkIn(const AssetList& list, const std::string& path, bool isFolder) {
    if (isFolder) {
        const auto found = list.folders.find(path);
        if (found == list.folders.end()) return nullptr;
        const auto mark = std::ranges::find_if(kMarks, [&](const Marks& each) { return found->second & (1 << static_cast<int>(each.group)); });
        return mark == std::end(kMarks) ? nullptr : &mark->folder;
    }
    const AssetLine* line = list.Find(path);
    if (!line) return nullptr;
    if (!line->now.empty()) return &kComes;
    const auto mark = std::ranges::find(kMarks, line->group, &Marks::group);
    return mark == std::end(kMarks) ? nullptr : &mark->file;
}

} // namespace

void BeginAssetMarks(App& app) {
    AssetsDesk& desk = app.assets;
    desk.marks.clear();
    if (!desk.isAskedInExplorer || app.team.IsWaiting()) return;
    desk.isAskedInExplorer = false;
    // What the host says can have a name in it, and agents read the notices
    if (!app.team.Problem().empty() || !desk.Untouched().empty()) app.Notify(LogLevel::Error, "Assets", "The download did not begin. The view Assets says why");
}

const AssetMark* AssetMarkOf(App& app, const std::string& path, bool isFolder) {
    const AssetList* list = app.assets.List();
    const AssetMark* mark = list ? MarkIn(*list, path, isFolder) : nullptr;
    if (mark) app.assets.marks.push_back(path + ": " + mark->hint);
    return mark;
}

void DrawAssetEntry(App& app, const std::string& path, bool isFolder) {
    const AssetList* list = app.assets.List();
    if (!list) return;
    const std::string asked = isFolder ? path + "/" : path;
    size_t count = 0;
    int64_t size = 0;
    if (isFolder) {
        for (const AssetGroup group : {AssetGroup::Behind, AssetGroup::NotHere}) {
            const AssetSum sum = list->Sum(group, asked);
            count += sum.toGet, size += sum.sizeToGet;
        }
    } else if (const AssetLine* line = list->Find(path); line && line->CanGet()) {
        count = 1, size = line->versions.empty() ? 0 : line->versions.front().size;
    }
    if (!count) return;
    ImGui::Separator();
    const std::string label = isFolder ? std::format("Download: {}, {}", CountText(static_cast<int64_t>(count), "asset", "assets"), SizeText(size)) : "Download the newer one: " + SizeText(size);
    // The list can change while the menu is open: a click on what just came is for what was there before
    PressGuard& guard = app.assets.menuGuard;
    guard.Begin();
    const ImVec2 from = ImGui::GetCursorScreenPos();
    const bool isOn = guard.MayPress(from, {from.x + ImGui::GetContentRegionAvail().x, from.y + Px(metric::kMenuRow)}, std::hash<std::string>{}(asked + "\n" + label)) && app.team.MayPress() && !app.team.IsWaiting();
    if (MenuEntry(label.c_str(), icon::kDownload, nullptr, false, isOn)) {
        app.assets.Get(app, {asked});
        app.assets.isAskedInExplorer = app.team.IsWaiting();
    }
    if (const double left = guard.Left(); left > 0) app.host.WakeIn(left);
}

} // namespace next
