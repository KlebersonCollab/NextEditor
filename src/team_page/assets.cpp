#include "team_page/assets.h"
#include "app/app.h"
#include "platform/files.h"
#include "platform/host.h"
#include "settings/settings.h"
#include "team_page/asset_deeds.h"
#include "team_page/asset_words.h"
#include "ui/file_icons.h"
#include "ui/icons.h"
#include "ui/item_names.h"
#include "ui/widgets.h"
#include <algorithm>
#include <cctype>
#include <format>
#include <imgui.h>
#include <imgui_internal.h>

namespace next {
namespace {

/// A line has a second one under its name.
constexpr float kLineHeight = 38, kNameTop = 3, kDetailTop = 20, kPartTop = 36;
constexpr const char* kTitles[kAssetGroups] = {"Newer in the team", "Not on this PC", "Changed by both", "Deleted in the team", "Renamed in the team", "Changed only here"};

/// A line on which the person has to decide is higher by its buttons, and one to which nothing was done by the reason.
constexpr float kDeedsHeight = metric::kField + 2, kUntouchedHeight = 16;

/// Why the last press did nothing to it, as a sentence. Empty when it did, or was for something else.
std::string WhyUntouched(const App& app, const AssetLine& line) {
    const auto found = app.assets.Untouched().find(line.path);
    std::string why = found == app.assets.Untouched().end() ? "" : found->second;
    if (!why.empty()) why[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(why[0])));
    return why;
}

float HeightOf(const App& app, const AssetLine& line) {
    return Px(kLineHeight + (line.IsUndecided() ? kDeedsHeight : 0) + (app.assets.Untouched().contains(line.path) ? kUntouchedHeight : 0));
}

/// A text of the view, which the state for a check has too.
void Line(App& app, const std::string& text, ImU32 tint) {
    app.assets.shown.push_back(text);
    ImGui::PushStyleColor(ImGuiCol_Text, tint);
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}

/// Where a row is, and what its buttons at the right end are for. They are there while the mouse is over the row.
struct RowPlace {
    ImVec2 from, to;
    bool hasGet = false, hasStop = false, isOver = false;

    /// Where its text has to end.
    float End() const { return to.x - Px(metric::kGap) - (isOver ? Px(metric::kAction) * static_cast<float>(hasGet + hasStop) : 0); }
    bool IsOverButtons() const { return isOver && (hasGet || hasStop) && ImGui::GetIO().MousePos.x >= End(); }
};

/// The background of the row that is the last item.
RowPlace BeginRow(bool hasGet, bool hasStop) {
    RowPlace row{ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), hasGet, hasStop};
    row.isOver = IsOver(row.from, row.to);
    if (row.isOver) ImGui::GetWindowDrawList()->AddRectFilled(row.from, row.to, color::kHover, Px(metric::kSmallCorner));
    return row;
}

bool MayPress(const App& app) { return app.team.MayPress() && !app.team.IsWaiting(); }

/// What a press on these does, for the guard: with other numbers it would bring other ones.
size_t NumberOf(const std::string& path, const AssetSum& sum) { return std::hash<std::string>{}(std::format("{}\n{} {} {}", path, sum.toGet, sum.getting, sum.sizeToGet)); }

/// Says what the person pressed: 1 to bring it, -1 to stop it, 0 for nothing.
int DrawButtons(const RowPlace& row, const std::string& name, const std::string& sum, bool isOn) {
    if (!row.isOver) return 0;
    int pressed = 0;
    ImGui::SetCursorScreenPos({row.End() + Px(metric::kGap), row.from.y});
    if (row.hasStop) {
        if (IconButton("stop", icon::kSquare, ("Stop " + name).c_str(), false, isOn)) pressed = -1;
        ImGui::SameLine(0, 0);
    }
    if (row.hasGet && IconButton("get", icon::kDownload, ("Download " + name + sum).c_str(), false, isOn)) pressed = 1;
    return pressed;
}

/// How much of something is here, as a thin line.
void DrawPart(ImVec2 from, float width, int64_t have, int64_t of) {
    constexpr float kHeight = 2;
    const float part = of > 0 ? std::clamp(static_cast<float>(have) / static_cast<float>(of), 0.0f, 1.0f) : 0;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(from, {from.x + width, from.y + Px(kHeight)}, color::kSelection);
    draw->AddRectFilled(from, {from.x + width * part, from.y + Px(kHeight)}, color::kAccent);
}

/// A group or a folder, which opens and closes.
void DrawFold(App& app, const AssetRow& row) {
    const float width = ImGui::GetContentRegionAvail().x, height = Px(metric::kRow);
    const bool isGroup = row.kind == AssetRow::Kind::Group;
    const bool comes = row.group == AssetGroup::Behind || row.group == AssetGroup::NotHere;
    ImGui::SetNextItemAllowOverlap();
    const bool isPressed = ImGui::InvisibleButton("##fold", {width, height});
    const std::string name = isGroup ? kTitles[static_cast<size_t>(row.group)] : row.name, sum = std::to_string(row.sum.count) + (row.sum.size ? ", " + SizeText(row.sum.size) : "");
    app.assets.shown.push_back(name + ": " + sum);
    NameItem(name);
    Tooltip(((isGroup ? name : row.path) + ": " + sum).c_str());
    const RowPlace place = BeginRow(comes && row.sum.toGet, comes && row.sum.getting);
    const ImVec2 from = place.from;
    const bool hasButtons = place.isOver && (place.hasGet || place.hasStop);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float y = from.y + (height - ImGui::GetFontSize()) * 0.5f;
    float x = from.x + Px(metric::kIndent) * static_cast<float>(row.depth + !isGroup);
    draw->AddText({x, y}, color::kMuted, row.isOpen ? icon::kChevronDown : icon::kChevronRight);
    x += Px(metric::kSectionText);
    if (!isGroup) draw->AddText({x, y}, color::kMuted, row.isOpen ? icon::kFolderOpen : icon::kFolder), x += Px(metric::kTwistie);
    PushText(isGroup ? GetFonts().bold : nullptr, metric::kText);
    const ImVec2 size = ImGui::CalcTextSize(name.c_str());
    ImGui::PopFont();
    const auto startOf = [&](const std::string& text) { return place.to.x - Px(metric::kGap) - ImGui::CalcTextSize(text.c_str()).x; };
    // In a narrow view the name matters more than the size, which is in the hint too
    const std::string told = x + size.x > startOf(sum) - Px(metric::kMargin) ? std::to_string(row.sum.count) : sum;
    const float end = (hasButtons ? place.End() : startOf(told)) - Px(metric::kMargin);
    if (x + size.x > end) app.assets.cut.push_back(name);
    PushText(isGroup ? GetFonts().bold : nullptr, metric::kText);
    ImGui::RenderTextEllipsis(draw, {x, y}, {end, y + size.y}, end, name.c_str(), nullptr, &size);
    ImGui::PopFont();
    if (!hasButtons) draw->AddText({startOf(told), y}, color::kFaint, told.c_str());
    const bool isOn = app.assets.guard.MayPress(place.from, place.to, NumberOf(AssetFoldKey(row.group, row.path), row.sum)) && MayPress(app);
    const int pressed = DrawButtons(place, isGroup ? "these" : name, std::format(": {}, {}", row.sum.toGet, SizeText(row.sum.sizeToGet)), isOn);
    if (pressed > 0) app.assets.Get(app, app.assets.List()->Cover(row.group, row.path));
    else if (pressed < 0) app.assets.StopGet(app, app.assets.List()->Cover(row.group, row.path));
    else if (isPressed) app.assets.Fold(row);
}

void DrawLine(App& app, const AssetRow& row, const AssetLine& line) {
    const float width = ImGui::GetContentRegionAvail().x, height = HeightOf(app, line);
    const bool isGetting = !line.now.empty(), isWarning = isGetting ? line.now == "open" || line.why.starts_with("nobody") : !line.refused.empty() || (line.pcs == 0 && !line.onlyPc.empty());
    const std::string name = NameOf(line.path), detail = isGetting ? GetText(line) : DetailOf(app, line);
    ImGui::Dummy({width, height});
    app.assets.shown.push_back(name + ": " + detail);
    NameItem(line.path);
    const RowPlace place = BeginRow(line.CanGet(), isGetting);
    const ImVec2 from = place.from;
    const std::string why = WhyUntouched(app, line);
    const float deedsTop = from.y + Px(kLineHeight + (why.empty() ? 0 : kUntouchedHeight));
    if (ImGui::IsItemHovered()) {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) OpenDeedMenu(app, line);
        if (!place.IsOverButtons() && ImGui::GetIO().MousePos.y < deedsTop) app.assets.hint = HintOf(line) + (why.empty() ? "" : "\n" + why), Tooltip(app.assets.hint.c_str());
    }
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const FileIcon image = IconOf(line.path);
    float x = from.x + Px(metric::kIndent) * static_cast<float>(row.depth + 1) + Px(metric::kSectionText);
    draw->AddText({x, from.y + Px(kNameTop)}, image.tint, image.image);
    x += Px(metric::kTwistie);
    const float whole = place.to.x - Px(metric::kGap);
    const auto text = [&](const std::string& shown, float top, float end, ImU32 tint) {
        const ImVec2 size = ImGui::CalcTextSize(shown.c_str());
        if (x + size.x > end) app.assets.cut.push_back(shown);
        ImGui::PushStyleColor(ImGuiCol_Text, tint);
        ImGui::RenderTextEllipsis(draw, {x, from.y + Px(top)}, {end, from.y + Px(top) + size.y}, end, shown.c_str(), nullptr, &size);
        ImGui::PopStyleColor();
    };
    text(name, kNameTop, place.End(), color::kText); // the button is beside the name, over the second line
    PushText(nullptr, metric::kTinyText);
    text(detail, kDetailTop, whole, isWarning ? color::kGold : isGetting ? color::kAccent : color::kMuted);
    if (!why.empty()) app.assets.shown.push_back(name + ": " + why), text(why, kLineHeight, whole, color::kGold);
    ImGui::PopFont();
    if (isGetting && line.have > 0) DrawPart({x, from.y + Px(kPartTop)}, whole - x, line.have, line.of);
    const bool isOn = app.assets.guard.MayPress(place.from, place.to, line.Number()) && MayPress(app);
    if (line.IsUndecided()) {
        const float left = x - Px(metric::kTwistie + metric::kSectionText); // before the image of the file, as a narrow view has little place
        ImGui::SetCursorScreenPos({left, deedsTop});
        DrawDeeds(app, line, whole - left, isOn);
    }
    const int pressed = DrawButtons(place, name, "", isOn);
    if (pressed > 0) app.assets.Get(app, {line.path});
    else if (pressed < 0) app.assets.StopGet(app, {line.path});
}

/// What a press did nothing to, when it has no line on which that can be said.
void DrawUntouched(App& app) {
    for (const auto& [path, why] : app.assets.Untouched())
        if (std::ranges::none_of(app.assets.Rows(), [&](const AssetRow& row) { return row.kind == AssetRow::Kind::Line && app.assets.List()->lines[row.line].path == path; }))
            Line(app, std::format("Nothing was done to {}: {}.", NameOf(path), why), color::kGold);
}

/// The rows, of which only those that can be seen are drawn: they have more than one height.
void DrawRows(App& app) {
    const AssetList& list = *app.assets.List();
    const std::vector<AssetRow> rows = app.assets.Rows(); // a click makes other ones
    ImGui::BeginChild("##rows", {0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    const float top = ImGui::GetScrollY(), bottom = top + ImGui::GetWindowHeight(), start = ImGui::GetCursorPosY(), left = ImGui::GetCursorPosX();
    float y = start;
    for (size_t i = 0; i < rows.size(); ++i) {
        const bool isLine = rows[i].kind == AssetRow::Kind::Line;
        const float height = isLine ? HeightOf(app, list.lines[rows[i].line]) : Px(metric::kRow);
        if (y + height >= top && y <= bottom) {
            ImGui::SetCursorPos({left, y}); // the buttons of the row before leave it at their right
            // By its name: a button that is held down stays with its asset when the list changes
            ImGui::PushID(isLine ? list.lines[rows[i].line].path.c_str() : AssetFoldKey(rows[i].group, rows[i].path).c_str());
            if (isLine) DrawLine(app, rows[i], list.lines[rows[i].line]);
            else DrawFold(app, rows[i]);
            ImGui::PopID();
        }
        y += height;
    }
    ImGui::SetCursorPos({left, y});
    ImGui::Dummy({0, Px(metric::kMargin)});
    ImGui::PopStyleVar();
    DrawDeedMenu(app);
    ImGui::EndChild();
}

/// Download all, or how far it is with Stop in the same place.
void DrawGetAll(App& app, const AssetList& list, const Json& get) {
    AssetSum sum;
    for (const AssetRow& row : app.assets.Rows())
        if (row.kind == AssetRow::Kind::Group) sum.toGet += row.sum.toGet, sum.sizeToGet += row.sum.sizeToGet;
    const auto number = [&](const char* name) { return get.is_object() ? get.value(name, 0LL) : 0LL; };
    const long long left = number("left"), failed = number("failed"), both = number("both");
    const bool isGetting = left > 0 || (get.is_object() && get.value("isBusy", false));
    if (isGetting || sum.toGet) {
        sum.getting = isGetting;
        const float width = ImGui::GetContentRegionAvail().x;
        const ImVec2 from = ImGui::GetCursorScreenPos();
        // While it comes each file changes the numbers, and Stop is the same for all of them
        const size_t what = isGetting ? NumberOf("stop", {}) : NumberOf("all", sum);
        ImGui::BeginDisabled(!app.assets.guard.MayPress(from, {from.x + width, from.y + Px(metric::kField)}, what) || !MayPress(app));
        const std::string much = std::format(": {}, {}", sum.toGet, SizeText(sum.sizeToGet)), whole = "Download all" + much;
        const bool isWide = TextButtonWidth(icon::kDownload, whole.c_str()) <= width;
        if (isGetting ? TextButton(icon::kSquare, "Stop", false, width) : TextButton(icon::kDownload, isWide ? whole.c_str() : ("All" + much).c_str(), true, width))
            isGetting ? app.assets.StopGet(app, {""}) : app.assets.Get(app, {""});
        ImGui::EndDisabled();
        if (!isGetting && !isWide) Tooltip(whole.c_str());
    }
    if (isGetting) {
        Line(app, left ? std::format("{} of {}, {} left", SizeText(number("have")), SizeText(number("of")), CountText(left, "asset", "assets")) : "Looking for what has to come...", color::kAccent);
        DrawPart(ImGui::GetCursorScreenPos(), ImGui::GetContentRegionAvail().x, number("have"), number("of"));
        ImGui::Dummy({0, Px(metric::kGap)});
    }
    const size_t count = list.groups[static_cast<size_t>(AssetGroup::Both)].size();
    if (count && sum.toGet && !isGetting)
        Line(app, count == 1 ? "Not the one that both changed." : std::format("Not the {} that both changed.", count), color::kMuted);
    else if (both && count)
        Line(app, std::format("{} changed here too, so nothing is put over {}.", CountText(both, "asset", "assets"), both == 1 ? "it" : "them"), color::kMuted);
    if (!list.open.empty()) {
        const AssetLine& line = list.lines[list.open.front()];
        const size_t more = list.open.size() - 1;
        Line(app, std::format("{} is open in {}. Close it there, and the new one goes to its place.{}", NameOf(line.path), line.why.empty() ? "a program" : line.why, more ? std::format(" {} more like this.", more) : ""), color::kGold);
    }
    if (const std::string problem = get.is_object() ? get.value("problem", "") : ""; failed || !problem.empty()) Line(app, (failed ? CountText(failed, "asset", "assets") + " did not come. " : "") + problem, color::kGold);
    ImGui::Spacing();
}

void DrawNotShared(App& app) {
    Line(app, "This project is not shared with your team yet.", color::kText);
    ImGui::Spacing();
    Line(app, "Its assets then go from PC to PC, and git stays for the code.", color::kMuted);
    ImGui::Spacing();
    const ProjectOrigin* origin = app.assets.Origin();
    if (!origin) return Line(app, "Looking at the git of this folder...", color::kMuted);
    if (origin->isShallow) return Line(app, "Only the last commits are here, so nobody can know that it is the same project on two PCs. Run \"git fetch --unshallow\" first.", color::kGold);
    ImGui::BeginDisabled(!app.team.MayPress() || app.team.IsWaiting());
    if (TextButton(icon::kUsers, "Share this project...", true))
        app.team.Ask({"Share " + app.ProjectName() + " with the team?",
                      std::string("Everybody in the network can bring its assets to their PC, change them and delete them. Nothing of it goes to a server.") +
                          (origin->id.empty() ? " This folder has no git, so it gets a number that the others have to give." : ""),
                      icon::kUsers, "Share", "team.share",
                      {{"folder", PathText(app.folder)}, {"name", app.ProjectName()}, {"id", origin->id}, {"git", origin->address}, {"all", "changes"}, {"people", Json::object()}}});
    ImGui::EndDisabled();
}

/// How much is shared, with the menu of the project.
void DrawProject(App& app, const Json& project) {
    constexpr const char* kMenu = "##project-menu";
    const size_t count = app.assets.List() ? app.assets.List()->all : 0; // not project["assets"], which has the deleted ones too
    const std::string whole = count ? CountText(static_cast<int64_t>(count), "asset is shared", "assets are shared") : "This project is shared";
    const float room = ImGui::GetContentRegionAvail().x - Px(metric::kAction + metric::kGap);
    const std::string told = ImGui::CalcTextSize(whole.c_str()).x <= room ? whole : count ? std::format("{} shared", count) : "Shared";
    app.assets.shown.push_back(whole);
    const ImVec2 from = ImGui::GetCursorScreenPos();
    ImGui::Dummy({room, Px(metric::kRow)});
    Tooltip(whole.c_str());
    ImGui::GetWindowDrawList()->AddText({from.x, from.y + (Px(metric::kRow) - ImGui::GetFontSize()) * 0.5f}, color::kText, told.c_str());
    ImGui::SameLine(0, Px(metric::kGap));
    if (IconButton("project", icon::kEllipsis, "More for this project")) ImGui::OpenPopup(kMenu), app.assets.projectMenuAt = ImGui::GetTime();
    if (!BeginMenuPopup(kMenu)) return;
    // The second click of a double one is for what opened it
    const bool isOn = ImGui::GetTime() - app.assets.projectMenuAt > ImGui::GetIO().MouseDoubleClickTime && MayPress(app);
    if (MenuEntry("Copy the number of the project", icon::kCopy, nullptr, false, isOn)) ImGui::SetClipboardText(project.value("id", "").c_str());
    Tooltip("A folder without git is shared with others under this number");
    ImGui::Separator();
    if (MenuEntry("Stop sharing...", icon::kX, nullptr, false, isOn)) app.assets.AskUnshare(app);
    ImGui::EndPopup();
}

void DrawShared(App& app, const Json& project) {
    DrawProject(app, project);
    const Json look = project.value("look", Json());
    const bool isLooking = look.is_object() && look.value("isBusy", false);
    if (const std::string problem = project.value("problem", ""); !problem.empty()) Line(app, problem, color::kGold);
    if (look.is_object() && !look.value("problem", "").empty()) Line(app, look["problem"], color::kGold);
    if (isLooking) Line(app, std::format("Looking at the files: {}", look.value("files", 0LL)), color::kBlue);
    if (const size_t refused = project.value("refused", size_t{0})) Line(app, std::format("{} cannot be shared. {}", refused, project.value("why", "")), color::kGold);
    const AssetList* list = app.assets.List();
    if (list) DrawUntouched(app), DrawGetAll(app, *list, project.value("get", Json()));
    if (!list) {
        if (!isLooking) Line(app, "Reading the list...", color::kMuted);
    } else if (!app.assets.Rows().empty()) {
        DrawRows(app);
    } else if (!isLooking) {
        const std::string detail = list->all ? std::format("{} {} the same as the team", list->all, list->all == 1 ? "asset is" : "assets are") : "None is named in .gitignore";
        app.assets.shown.insert(app.assets.shown.end(), {list->all ? "Nothing to do" : "No asset yet", detail});
        EmptyState(list->all ? icon::kCircleCheck : icon::kPackage, list->all ? "Nothing to do" : "No asset yet", detail.c_str());
    }
}

} // namespace

void DrawAssets(App& app) {
    AssetsDesk& desk = app.assets;
    desk.NoteDrawn();
    desk.shown.clear(), desk.cut.clear(), desk.hint.clear();
    if (!AssetsDesk::IsHere(app)) {
        Line(app, app.HasFolder() ? "This PC is in no network of a team, or the network does not run." : "Open the folder of a project first.", color::kText);
        ImGui::Spacing();
        if (app.HasFolder() && TextButton(icon::kUsers, "Open the page Team", true)) app.OpenDocument(kTeamDocument);
        return;
    }
    app.team.NoteDrawn(); // the names of people are on the screen
    if (!app.team.Problem().empty()) Line(app, app.team.Problem(), color::kGold);
    if (!desk.Problem().empty()) Line(app, desk.Problem(), color::kGold);
    if (!GetSettings().On("remote.enabled")) {
        Line(app, kTeamNeedsRemote, color::kGold);
        if (TextButton(icon::kPower, "Turn it on")) GetSettings().layers.editor["remote.enabled"] = true;
        ImGui::Spacing();
    }
    desk.guard.Begin();
    const Json project = desk.Project(); // an answer may come while it is drawn
    if (project.is_object()) DrawShared(app, project);
    else if (!desk.IsKnown()) Line(app, "Asking the host...", color::kMuted);
    else if (desk.Problem().empty()) DrawNotShared(app);
    if (const double left = desk.guard.Left(); left > 0) app.host.WakeIn(left); // so that the button comes on by itself
}

} // namespace next
