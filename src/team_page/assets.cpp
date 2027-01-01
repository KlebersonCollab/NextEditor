#include "team_page/assets.h"
#include "app/app.h"
#include "platform/files.h"
#include "platform/host.h"
#include "settings/settings.h"
#include "ui/file_icons.h"
#include "ui/icons.h"
#include "ui/item_names.h"
#include "ui/widgets.h"
#include <algorithm>
#include <ctime>
#include <format>
#include <imgui.h>
#include <imgui_internal.h>

namespace next {
namespace {

/// A line has a second one under its name.
constexpr float kLineHeight = 38, kNameTop = 3, kDetailTop = 20, kPartTop = 36;
constexpr const char* kTitles[kAssetGroups] = {"Newer in the team", "Not on this PC", "Changed by both", "Deleted in the team", "Renamed in the team", "Changed only here"};

std::string SizeText(int64_t size) {
    constexpr const char* kUnits[] = {"B", "KB", "MB", "GB", "TB"};
    double shown = static_cast<double>(size);
    size_t unit = 0;
    while (shown >= 1000 && unit + 1 < std::size(kUnits)) shown /= 1024, ++unit;
    return unit == 0 || shown >= 100 ? std::format("{:.0f} {}", shown, kUnits[unit]) : std::format("{:.1f} {}", shown, kUnits[unit]);
}

std::string TimeText(int64_t time, const char* form) {
    const std::time_t then = time;
    std::tm day{};
    localtime_s(&day, &then);
    char text[32] = {};
    std::strftime(text, sizeof text, form, &day);
    return text;
}

std::string WholeTime(int64_t time) { return TimeText(time, "%Y-%m-%d %H:%M"); }

/// "today 05:36", "yesterday", "28 Dec", and with its year when that would be read as another one.
std::string ShortTime(int64_t time) {
    constexpr int64_t kLongAgo = 300 * 86400LL;
    const std::time_t now = std::time(nullptr);
    std::tm before{};
    localtime_s(&before, &now);
    --before.tm_mday, before.tm_hour = 12, before.tm_isdst = -1; // noon, so that a change of the clock moves no day
    const auto isOn = [&](int64_t day) { return TimeText(time, "%Y-%m-%d") == TimeText(day, "%Y-%m-%d"); };
    if (isOn(now)) return TimeText(time, "today %H:%M");
    if (isOn(std::mktime(&before))) return "yesterday";
    return TimeText(time, now - time > kLongAgo ? "%#d %b %Y" : "%#d %b");
}

/// The first name, and the whole one when somebody else of the team has the same.
std::string ShortName(const App& app, const std::string& name) {
    const auto first = [](const std::string& whole) { return whole.substr(0, whole.find(' ')); };
    for (const Json& person : app.team.Board().value("people", Json::array()))
        if (const std::string other = person.value("name", ""); other != name && first(other) == first(name)) return name;
    return first(name);
}

/// A text of the view, which the state for a check has too.
void Line(App& app, const std::string& text, ImU32 tint) {
    app.assets.shown.push_back(text);
    ImGui::PushStyleColor(ImGuiCol_Text, tint);
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}

std::string NameOf(const std::string& path) { return path.substr(path.rfind('/') + 1); } // npos + 1 is 0
std::string CountText(int64_t count, const char* one, const char* more) { return std::format("{} {}", count, count == 1 ? one : more); }

/// What the person has to know first, in so few words that the view has place for all of it. The rest is in HintOf.
std::string DetailOf(const App& app, const AssetLine& line) {
    if (!line.refused.empty()) return line.refused;
    if (line.pcs == 0 && !line.onlyPc.empty()) return "Only on " + line.onlyPc + (line.since ? ", off since " + ShortTime(line.since) : ", off");
    std::vector<const AssetVersion*> news;
    for (const AssetVersion& version : line.versions)
        if (version.id != line.here || line.versions.size() == 1) news.push_back(&version); // one's own is no news
    std::string text;
    const auto add = [&](const std::string& part) { text += (text.empty() ? "" : ", ") + part; };
    for (const AssetVersion* version : news) add(ShortName(app, version->by));
    if (!line.from.empty()) return add("was " + (NameOf(line.from) == NameOf(line.path) ? line.from : NameOf(line.from))), text;
    if (news.size() == 1) {
        if (!news[0]->id.empty()) add(SizeText(news[0]->size));
        add(ShortTime(news[0]->time));
        if (!news[0]->id.empty() && line.pcs > 0) add(CountText(line.pcs, "PC", "PCs"));
    }
    return text;
}

/// How far its download is, or why it waits.
std::string GetText(const AssetLine& line) {
    if (line.now == "open") return "Waits: open in " + (line.why.empty() ? "a program" : line.why);
    if (line.now == "puts") return "Goes to its place";
    if (line.now == "comes") return SizeText(line.have) + " of " + SizeText(line.of);
    if (line.why == "nobody-has-it") return "Waits for a PC that has it";
    if (line.why == "nobody-gives") return "Waits: nobody gives it now";
    if (line.why == "stopped") return "Waits: the other PC stopped";
    if (line.why == "in-use") return "Waits: in use on the other PC";
    return line.why.empty() ? "Waits for its turn" : "Waits: " + line.why;
}

/// All that is known of it.
std::string HintOf(const AssetLine& line) {
    std::string text = line.path;
    if (!line.now.empty()) text += "\n" + GetText(line);
    if (!line.refused.empty()) text += "\n" + line.refused;
    if (!line.from.empty()) text += "\nIt is " + line.from + " here";
    for (const AssetVersion& version : line.versions)
        text += "\n" + version.by + " on " + version.pc + (version.id.empty() ? " deleted it" : ", " + SizeText(version.size)) + ", " + WholeTime(version.time) + (!version.id.empty() && version.id == line.here ? ", the one that is here" : "");
    if (line.pcs > 0) text += "\n" + CountText(line.pcs, "connected PC has it", "connected PCs have it");
    else if (!line.onlyPc.empty()) text += "\nOnly on " + line.onlyPc + (line.since ? ", off since " + WholeTime(line.since) : ", which is off");
    return text;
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
int DrawButtons(App& app, const RowPlace& row, const std::string& name, const std::string& sum, size_t number) {
    const bool isOn = app.assets.guard.MayPress(row.from, row.to, number) && MayPress(app);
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
    Tooltip(isGroup ? name.c_str() : row.path.c_str());
    const RowPlace place = BeginRow(comes && row.sum.toGet, comes && row.sum.getting);
    const ImVec2 from = place.from;
    const bool hasButtons = place.isOver && (place.hasGet || place.hasStop);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float y = from.y + (height - ImGui::GetFontSize()) * 0.5f, sumAt = place.to.x - Px(metric::kGap) - ImGui::CalcTextSize(sum.c_str()).x;
    const float end = (hasButtons ? place.End() : sumAt) - Px(metric::kMargin);
    float x = from.x + Px(metric::kIndent) * static_cast<float>(row.depth + !isGroup);
    draw->AddText({x, y}, color::kMuted, row.isOpen ? icon::kChevronDown : icon::kChevronRight);
    x += Px(metric::kSectionText);
    if (!isGroup) draw->AddText({x, y}, color::kMuted, row.isOpen ? icon::kFolderOpen : icon::kFolder), x += Px(metric::kTwistie);
    PushText(isGroup ? GetFonts().bold : nullptr, metric::kText);
    const ImVec2 size = ImGui::CalcTextSize(name.c_str());
    ImGui::RenderTextEllipsis(draw, {x, y}, {end, y + size.y}, end, name.c_str(), nullptr, &size);
    ImGui::PopFont();
    if (!hasButtons) draw->AddText({sumAt, y}, color::kFaint, sum.c_str());
    const int pressed = DrawButtons(app, place, isGroup ? "these" : name,std::format(": {}, {}", row.sum.toGet, SizeText(row.sum.sizeToGet)), NumberOf(AssetFoldKey(row.group, row.path), row.sum));
    if (pressed > 0) app.assets.Get(app, app.assets.List()->Cover(row.group, row.path));
    else if (pressed < 0) app.assets.StopGet(app, app.assets.List()->Cover(row.group, row.path));
    else if (isPressed) app.assets.Fold(row);
}

void DrawLine(App& app, const AssetRow& row, const AssetLine& line) {
    const float width = ImGui::GetContentRegionAvail().x, height = Px(kLineHeight);
    const bool isGetting = !line.now.empty(), isWarning = isGetting ? line.now == "open" || line.why.starts_with("nobody") : !line.refused.empty() || (line.pcs == 0 && !line.onlyPc.empty());
    const std::string name = NameOf(line.path), detail = isGetting ? GetText(line) : DetailOf(app, line);
    ImGui::Dummy({width, height});
    app.assets.shown.push_back(name + ": " + detail);
    NameItem(line.path);
    const RowPlace place = BeginRow(line.CanGet(), isGetting);
    if (ImGui::IsItemHovered() && !place.IsOverButtons()) app.assets.hint = HintOf(line), Tooltip(app.assets.hint.c_str());
    const ImVec2 from = place.from;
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
    ImGui::PopFont();
    if (isGetting && line.have > 0) DrawPart({x, from.y + Px(kPartTop)}, whole - x, line.have, line.of);
    std::string number = line.path + "\n" + line.here;
    for (const AssetVersion& version : line.versions) number += "\n" + version.id;
    const int pressed = DrawButtons(app, place, name, "", NumberOf(number, {.toGet = line.CanGet(), .getting = isGetting}));
    if (pressed > 0) app.assets.Get(app, {line.path});
    else if (pressed < 0) app.assets.StopGet(app, {line.path});
}

/// The rows, of which only those that can be seen are drawn: they have two heights.
void DrawRows(App& app) {
    const AssetList& list = *app.assets.List();
    const std::vector<AssetRow> rows = app.assets.Rows(); // a click makes other ones
    ImGui::BeginChild("##rows", {0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    const float top = ImGui::GetScrollY(), bottom = top + ImGui::GetWindowHeight(), start = ImGui::GetCursorPosY();
    float y = start;
    for (size_t i = 0; i < rows.size(); ++i) {
        const bool isLine = rows[i].kind == AssetRow::Kind::Line;
        const float height = Px(isLine ? kLineHeight : metric::kRow);
        if (y + height >= top && y <= bottom) {
            ImGui::SetCursorPosY(y);
            // By its name: a button that is held down stays with its asset when the list changes
            ImGui::PushID(isLine ? list.lines[rows[i].line].path.c_str() : AssetFoldKey(rows[i].group, rows[i].path).c_str());
            if (isLine) DrawLine(app, rows[i], list.lines[rows[i].line]);
            else DrawFold(app, rows[i]);
            ImGui::PopID();
        }
        y += height;
    }
    ImGui::SetCursorPosY(y);
    ImGui::Dummy({0, Px(metric::kMargin)});
    ImGui::PopStyleVar();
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
        if (isGetting ? TextButton(icon::kSquare, "Stop", false, width) : TextButton(icon::kDownload, std::format("Download all: {}, {}", sum.toGet, SizeText(sum.sizeToGet)).c_str(), true, width))
            isGetting ? app.assets.StopGet(app, {""}) : app.assets.Get(app, {""});
        ImGui::EndDisabled();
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

void DrawShared(App& app, const Json& project) {
    const Json look = project.value("look", Json());
    const bool isLooking = look.is_object() && look.value("isBusy", false);
    if (const std::string problem = project.value("problem", ""); !problem.empty()) Line(app, problem, color::kGold);
    if (look.is_object() && !look.value("problem", "").empty()) Line(app, look["problem"], color::kGold);
    if (isLooking) Line(app, std::format("Looking at the files: {}", look.value("files", 0LL)), color::kBlue);
    if (const size_t refused = project.value("refused", size_t{0})) Line(app, std::format("{} cannot be shared. {}", refused, project.value("why", "")), color::kGold);
    const AssetList* list = app.assets.List();
    if (list) DrawGetAll(app, *list, project.value("get", Json()));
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
