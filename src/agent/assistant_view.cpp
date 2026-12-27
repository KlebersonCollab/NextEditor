#include "agent/assistant_view.h"
#include "agent/agent_place.h"
#include "agent/assistant.h"
#include "agent/tool_look.h"
#include "app/app.h"
#include "platform/files.h"
#include "platform/host.h"
#include "settings/settings.h"
#include "ui/icons.h"
#include "ui/item_names.h"
#include "ui/widgets.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <imgui_internal.h>
#include <imgui_stdlib.h>
#include <ranges>

namespace next {
namespace {

using Kind = ChatEntry::Kind;

// Measures of the extension: messages with 20 around them and never wider than 680, the box of the message 16 from the edges.
constexpr float kSide = 16;
constexpr float kMostWide = 680;
constexpr float kTab = 28;
constexpr float kTabsTop = (metric::kPanelTitle - kTab) / 2 - 1; // in line with the titles of the other panels, which have no edge over them
constexpr float kShortestTab = 72;
constexpr float kLongestTab = 180;
constexpr float kAgentRow = 40; // two lines, as in the lists of VS Code that have a detail
constexpr size_t kShownAgents = 4;
constexpr double kAskOthersEvery = 300;
constexpr ImU32 kOrange = IM_COL32(217, 119, 87, 255);
constexpr const char* kSite = "https://claude.com/claude-code";
constexpr const char* kWords[] = {"Working", "Thinking it over", "Looking around", "Putting it together", "Weighing it", "Sketching", "Tinkering", "Following the thread"};

void Wrapped(const std::string& text, ImU32 tint, float size = metric::kText) {
    PushText(nullptr, size);
    ImGui::PushTextWrapPos(0);
    Tinted(text.c_str(), tint);
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
}

/// A box over the message with something to decide. Its height is that of what is inside.
struct Card {
    explicit Card(const char* id, float width, ImU32 edge = color::kLine) {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(10), Px(metric::kMargin)));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, Px(metric::kLargeCorner));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, color::kSurface);
        ImGui::PushStyleColor(ImGuiCol_Border, edge);
        ImGui::BeginChild(id, {width, 0}, ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(2);
    }
    ~Card() { ImGui::EndChild(); }
    Card(const Card&) = delete;
    Card& operator=(const Card&) = delete;
};

void Spinner(ImVec2 center, float radius, ImU32 tint) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float turn = static_cast<float>(std::fmod(ImGui::GetTime() * 5, 2 * IM_PI));
    draw->AddCircle(center, radius, color::kLine, 0, Px(1.5f));
    draw->PathArcTo(center, radius, turn, turn + 1.8f);
    draw->PathStroke(tint, 0, Px(1.5f));
}

std::string TitleOf(const Conversation& tab) { return !tab.Title().empty() ? tab.Title() : tab.IsReading() ? "Opening..." : "New conversation"; }

void GiveName(Assistant& assistant, Conversation& tab, const std::string& name) {
    if (tab.Session().empty()) tab.Rename(name);
    else assistant.Rename(tab.Session(), name);
}

std::string TimeText(double seconds) { return seconds >= 60 ? std::format("{:.0f}m {:.0f}s", std::floor(seconds / 60), std::fmod(seconds, 60)) : std::format("{:.0f}s", seconds); }

/// What an agent does now: its last tool, as its card tells it.
std::string DoingOf(const App& app, const RunningAgent& agent, const ChatEntry* entry) {
    if (agent.isStopping) return "Stopping...";
    if (entry)
        for (const ChatEntry& step : entry->tool.steps | std::views::reverse) {
            if (step.kind != Kind::Tool) continue;
            if (step.tool.state == ToolUse::State::Asking) return "Waits for your answer";
            const ToolLook look = LookOf(app, step.tool, step.tool.input);
            return look.what.empty() ? look.name : look.name + "  " + look.what;
        }
    return agent.doing.empty() ? "Starting..." : agent.doing;
}

std::string TokensText(double tokens) { return tokens >= 1e6 ? std::format("{:.1f}M", tokens / 1e6) : tokens >= 1000 ? std::format("{:.0f}k", tokens / 1000) : std::format("{:.0f}", tokens); }

/// "43% of the session is used", in as few letters as possible.
std::string RoomText(const Account& account) {
    if (const int64_t until = account.FullUntil(Now())) return "full until " + ClockText(until);
    const AccountLimit* fullest = account.Fullest(Now());
    return fullest ? std::format("{:.0f}% used", fullest->used * 100) : "";
}

/// The text as a quote of Markdown, with room for what the person writes about it.
std::string QuoteOf(const std::string& text) {
    std::string quote = "> ";
    for (const char letter : text.substr(0, text.find_last_not_of('\n') + 1)) quote += letter == '\n' ? std::string("\n> ") : std::string(1, letter);
    return quote + "\n\n";
}

/// How the conversation is named by `claude --resume`.
void CopyId(App& app, const Conversation& tab) {
    ImGui::SetClipboardText(tab.Session().c_str());
    app.Notify(LogLevel::Info, "Agent", "The id is in the clipboard. In a terminal, claude --resume takes it");
}

std::string LastAnswer(const Conversation& tab) {
    const std::vector<ChatEntry>& entries = tab.Lines().Entries();
    const auto last = std::ranges::find_if(entries.rbegin(), entries.rend(), [](const ChatEntry& entry) { return entry.kind == Kind::Text; });
    return last == entries.rend() ? "" : last->text;
}

} // namespace

std::string ConversationText(const Conversation& tab) {
    std::string text = "# " + TitleOf(tab) + "\n";
    for (const ChatEntry& entry : tab.Lines().Entries()) {
        if (entry.kind == Kind::Person) text += "\n## You\n\n" + entry.text + "\n";
        if (entry.kind == Kind::Text || entry.kind == Kind::Local) text += "\n" + entry.text + "\n";
        if (entry.kind == Kind::Tool && !entry.drawn.look.name.empty()) text += "\n- **" + entry.drawn.look.name + "** " + entry.drawn.look.what + "\n";
        if (entry.kind == Kind::Notice || entry.kind == Kind::Problem) text += "\n> " + entry.text + "\n";
    }
    return text;
}

// ─── The top ────────────────────────────────────────────────────────────────

bool AssistantView::DrawTabMenu(App& app, Assistant& assistant, size_t index) {
    if (!BeginContextMenu("##tab-menu")) return false;
    Conversation& tab = *assistant.Tabs()[index];
    const bool isNow = index == assistant.ActiveIndex();
    if (MenuEntry("Rename...", icon::kPencil, nullptr, false, !tab.IsNew())) assistant.Show(index), m_page = Page::Chat, m_opensRename = true;
    if (MenuEntry("Mark as unread", icon::kCircleDot, nullptr, false, !isNow && !tab.hasNews)) tab.hasNews = true;
    if (MenuEntry("Copy the id", icon::kCopy, nullptr, false, !tab.Session().empty())) CopyId(app, tab);
    ImGui::Separator();
    const bool closes = MenuEntry("Close", icon::kX);
    ImGui::EndPopup();
    return closes;
}

void AssistantView::DrawTabs(App& app, Assistant& assistant, float width) {
    const auto& tabs = assistant.Tabs();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    if (tabs.size() == 1) {
        const ImVec2 from = ImGui::GetCursorScreenPos();
        PushText(GetFonts().bold, metric::kSmallText);
        ImGui::RenderTextEllipsis(draw, {from.x + Px(metric::kGap), from.y + ImFloor((Px(kTab) - ImGui::GetFontSize()) / 2)}, {from.x + width, from.y + Px(kTab)}, from.x + width, TitleOf(*tabs[0]).c_str(), nullptr, nullptr);
        ImGui::PopFont();
        ImGui::InvisibleButton("##title", {width, Px(kTab)});
        NameItem(TitleOf(*tabs[0]));
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !tabs[0]->IsNew()) m_opensRename = true;
        return;
    }
    const float gap = Px(2), each = std::clamp((width - gap * static_cast<float>(tabs.size() - 1)) / static_cast<float>(tabs.size()), Px(kShortestTab), Px(kLongestTab));
    std::optional<size_t> closed;
    ImGui::BeginChild("##tabs", {width, Px(kTab)}, 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_HorizontalScrollbar);
    if (ImGui::IsWindowHovered() && ImGui::GetIO().MouseWheel != 0) ImGui::SetScrollX(ImGui::GetScrollX() - ImGui::GetIO().MouseWheel * Px(60));
    draw = ImGui::GetWindowDrawList();
    for (size_t i = 0; i < tabs.size(); ++i) {
        const Conversation& tab = *tabs[i];
        const bool isNow = i == assistant.ActiveIndex();
        ImGui::PushID(&tab);
        ImGui::SetCursorPos({static_cast<float>(i) * (each + gap), 0});
        const ImVec2 from = ImGui::GetCursorScreenPos(), to{from.x + each, from.y + Px(kTab)};
        ImGui::SetNextItemAllowOverlap();
        if (ImGui::InvisibleButton("##tab", {each, Px(kTab)})) assistant.Show(i), m_page = Page::Chat, assistant.wantsFocus = ImGui::GetIO().MouseClickedLastCount[ImGuiMouseButton_Left] < 2; // the second press opens the name
        const bool isOver = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenOverlapped);
        if (isOver && ImGui::IsMouseReleased(ImGuiMouseButton_Middle)) closed = i;
        if (isOver && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) m_opensRename = true;
        Tooltip(TitleOf(tab).c_str());
        if (DrawTabMenu(app, assistant, i)) closed = i;
        if (isNow || isOver) draw->AddRectFilled(from, to, isNow ? color::kSelection : color::kHover, Px(metric::kSmallCorner));
        const ImVec2 dot{from.x + Px(11), from.y + Px(kTab) / 2};
        const bool isAsking = !tab.Questions().empty(), hasDot = isAsking || tab.IsWorking() || (tab.hasNews && !isNow) || tab.IsBlocked();
        if (tab.IsWorking() && !isAsking) Spinner(dot, Px(4), color::kBlue);
        else if (hasDot) draw->AddCircleFilled(dot, Px(3.5f), isAsking ? kOrange : tab.IsBlocked() ? color::kGold : color::kGreen);
        const bool showsClose = isOver || isNow;
        const float right = to.x - (showsClose ? Px(metric::kAction) : Px(6)), y = from.y + ImFloor((Px(kTab) - ImGui::GetFontSize()) / 2);
        ImGui::PushStyleColor(ImGuiCol_Text, isNow ? color::kText : color::kMuted);
        ImGui::RenderTextEllipsis(draw, {from.x + Px(hasDot ? 20 : 8), y}, {right, to.y}, right, TitleOf(tab).c_str(), nullptr, nullptr);
        ImGui::PopStyleColor();
        if (showsClose) {
            ImGui::SetCursorScreenPos({to.x - Px(metric::kAction), from.y + Px(3)});
            if (ImGui::InvisibleButton("##close", {Px(20), Px(metric::kAction)})) closed = i;
            draw->AddText({to.x - Px(metric::kAction) + Px(2), y}, ImGui::IsItemHovered() ? color::kText : color::kFaint, icon::kX);
            Tooltip("Close. The conversation stays in the list");
        }
        if (isNow && std::exchange(m_tabShown, i) != i) ImGui::SetScrollHereX(1);
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (closed) assistant.Close(*closed);
}

void AssistantView::DrawRename(Assistant& assistant) {
    Conversation& tab = assistant.Active();
    if (std::exchange(m_opensRename, false)) m_name = tab.Title(), ImGui::OpenPopup("##rename");
    if (!ImGui::BeginPopup("##rename")) return;
    const FieldRow field;
    ImGui::SetNextItemWidth(Px(260));
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    if (ImGui::InputTextWithHint("##name", "Name of the conversation", &m_name, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll) && !m_name.empty()) {
        GiveName(assistant, tab, m_name);
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void AssistantView::DrawMenu(App& app, Assistant& assistant) {
    if (!BeginMenuPopup("##menu")) return;
    Conversation& tab = assistant.Active();
    if (MenuEntry("Rename...", icon::kPencil, nullptr, false, !tab.IsNew())) Do(app, assistant, Composer::Asked{ChatCommand::Rename, ""});
    if (MenuEntry("Fork", icon::kGitBranch, nullptr, false, !tab.IsNew())) Do(app, assistant, Composer::Asked{ChatCommand::Fork, ""});
    if (MenuEntry("Rewind...", icon::kUndo2, nullptr, false, !tab.IsNew() && !tab.IsWorking())) Do(app, assistant, Composer::Asked{ChatCommand::Rewind, ""});
    if (MenuEntry("Copy all as Markdown", icon::kCopy, nullptr, false, !tab.IsNew())) Do(app, assistant, Composer::Asked{ChatCommand::Export, ""});
    if (MenuEntry("Copy the id", icon::kCopy, nullptr, false, !tab.Session().empty())) CopyId(app, tab);
    if (MenuEntry("Open the last closed one", icon::kHistory, "Ctrl+Shift+T", false, assistant.CanReopen())) assistant.Reopen();
    ImGui::Separator();
    const std::vector<std::filesystem::path> folders = assistant.Folders();
    if (folders.size() > 1) {
        if (MenuEntry("New conversation about the project", icon::kPlus)) assistant.New(folders[0]), m_page = Page::Chat;
        if (MenuEntry("New conversation about UzEngine", icon::kHammer)) assistant.New(folders[1]), m_page = Page::Chat;
        ImGui::Separator();
    }
    if (MenuEntry("Accounts and limits", icon::kUsers)) OpenPage(app, assistant, Page::Accounts);
    if (MenuEntry("MCP servers", icon::kPlug)) OpenPage(app, assistant, Page::Servers);
    if (MenuEntry("Memory of the model", icon::kGauge)) OpenPage(app, assistant, Page::Context);
    ImGui::Separator();
    const bool isFocused = GetSettings().On("agent.focus-view");
    if (MenuEntry("Focus view", isFocused ? icon::kCheck : icon::kEye, "Ctrl+Alt+F")) Do(app, assistant, Composer::Asked{ChatCommand::FocusView, ""});
    if (const bool isInCenter = assistant.IsInCenter(app); MenuEntry(isInCenter ? "Put it back at the side" : "Put it in the middle of the window", isInCenter ? icon::kPanelRight : icon::kPanelsTopLeft)) assistant.MoveToCenter(app);
    if (const bool isBeside = IsAgentBeside(app); !assistant.IsInCenter(app) && app.ActiveEditor().HasRight() && MenuEntry(isBeside ? "Give it a column of its own" : "Put it with the details", icon::kPanelRight)) SwapAgentPlace(app);
    if (MenuEntry("Settings", icon::kSettings)) Do(app, assistant, Composer::Asked{ChatCommand::Settings, ""});
    ImGui::EndPopup();
}

void AssistantView::DrawAccountMenu(App& app, Assistant& assistant) {
    if (!BeginMenuPopup("##account")) return;
    Accounts& accounts = assistant.shared.accounts;
    ImGui::SeparatorText("Go on with");
    const Account* chosen = nullptr;
    for (const auto& account : accounts.All()) {
        ImGui::PushID(account.get());
        const bool isUsed = account.get() == &accounts.InUse(), isOut = account->state == Account::State::Out;
        const std::string note = isOut ? "not logged in" : RoomText(*account);
        if (MenuEntry(account->name.c_str(), isUsed ? icon::kCheck : icon::kUser, note.c_str(), false, !isOut) && !isUsed) chosen = account.get();
        if (!account->detail.empty()) Tooltip(account->detail.c_str());
        ImGui::PopID();
    }
    ImGui::Separator();
    if (MenuEntry("Accounts and limits...", icon::kUsers)) OpenPage(app, assistant, Page::Accounts);
    ImGui::EndPopup();
    if (chosen) assistant.UseAccount(app, *chosen, false), assistant.wantsFocus = true;
}

void AssistantView::DrawAccountRow(App& app, Assistant& assistant) {
    const Account& account = assistant.shared.accounts.InUse();
    const float height = Px(metric::kRow), width = ImGui::GetContentRegionAvail().x, side = Px(metric::kWideMargin);
    const ImVec2 from = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("##account-row", {width, height})) {
        ImGui::OpenPopup("##account");
        for (const auto& each : assistant.shared.accounts.All())
            if (each->state == Account::State::Unknown) assistant.shared.accounts.AskStatus(*each);
    }
    const bool isOver = ImGui::IsItemHovered();
    Tooltip("The account of Claude Code that all the conversations use. Click to go on with another one");
    ImDrawList* draw = ImGui::GetWindowDrawList();
    if (isOver) draw->AddRectFilled(from, {from.x + width, from.y + height}, color::kHover);
    draw->AddLine({from.x, from.y + height}, {from.x + width, from.y + height}, color::kEdge);
    PushText(nullptr, metric::kSmallText);
    const float y = from.y + ImFloor((height - ImGui::GetFontSize()) / 2);
    const bool isOut = account.state == Account::State::Out, isFull = account.FullUntil(Now()) > 0;
    const AccountLimit* fullest = account.Fullest(Now());
    const std::string right = isOut ? "Not logged in" : isFull ? "Limit reached, " + ClockText(account.FullUntil(Now())) : RoomText(account);
    const float rightWidth = ImGui::CalcTextSize(right.c_str()).x, end = from.x + width - side - rightWidth - Px(metric::kMargin);
    const std::string name = Labeled(icon::kUser, account.name) + "  " + icon::kChevronDown;
    ImGui::PushStyleColor(ImGuiCol_Text, isOver ? color::kText : color::kMuted);
    ImGui::RenderTextEllipsis(draw, {from.x + side, y}, {end, from.y + height}, end, name.c_str(), nullptr, nullptr);
    ImGui::PopStyleColor();
    const ImU32 tint = isOut || isFull ? color::kGold : fullest && fullest->used >= 0.8 ? color::kGold : color::kFaint;
    draw->AddText({from.x + width - side - rightWidth, y}, tint, right.c_str());
    ImGui::PopFont();
    ImGui::SetNextWindowPos({from.x + side, from.y + height + Px(2)});
    DrawAccountMenu(app, assistant);
}

void AssistantView::DrawHeader(App& app, Assistant& assistant) {
    const float buttons = Px(4 * metric::kAction + 4 * 2), side = Px(metric::kMargin), top = Px(kTabsTop);
    const ImVec2 corner = ImGui::GetCursorPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPos({corner.x + side, corner.y + top});
    DrawTabs(app, assistant, width - buttons - 2 * side - Px(metric::kGap));
    const float y = corner.y + top + (Px(kTab) - Px(metric::kAction)) / 2, x = corner.x + width - side - buttons;
    ImGui::SetCursorPos({x, y});
    if (IconButton("history", icon::kHistory, "Conversations of before")) m_history.Open(assistant);
    const ImVec2 under{ImGui::GetWindowPos().x + corner.x + width - side, ImGui::GetItemRectMax().y + Px(metric::kGap)};
    ImGui::SameLine(0, Px(2));
    if (IconButton("new", icon::kPlus, "New conversation  (Shift+Alt+Y)")) Do(app, assistant, Composer::Asked{ChatCommand::Clear, ""});
    ImGui::SameLine(0, Px(2));
    if (IconButton("menu", icon::kEllipsis, "More")) ImGui::OpenPopup("##menu");
    ImGui::SetNextWindowPos({ImGui::GetItemRectMax().x, under.y}, ImGuiCond_Always, {1, 0});
    DrawMenu(app, assistant);
    ImGui::SameLine(0, Px(2));
    if (assistant.IsInCenter(app)) {
        if (IconButton("side", icon::kPanelRight, "Put it back at the side")) assistant.MoveToCenter(app);
    } else if (IconButton("hide", icon::kX, "Hide the panel. The work goes on  (Ctrl+L)")) {
        app.panels.agent = false;
    }
    m_history.Draw(app, assistant, under.x, under.y, std::min(Px(420), width - 2 * side));
    DrawRename(assistant);
    ImGui::SetCursorPos({corner.x, corner.y + Px(metric::kPanelTitle)});
}

// ─── The messages ───────────────────────────────────────────────────────────

void AssistantView::DrawWelcome(Assistant& assistant, float width) {
    const float left = ImGui::GetCursorPosX();
    ImGui::Dummy({0, Px(24)});
    ImGui::SetCursorPosX(left);
    ImGui::BeginChild("##welcome", {width, 0}, ImGuiChildFlags_AutoResizeY);
    if (!assistant.HasProgram()) {
        Wrapped("The assistant is the Claude Code of this computer, and it was not found.", color::kGold);
        ImGui::Spacing();
        Wrapped("Install it and look again. The editor then uses the same program, with your accounts.", color::kText);
        ImGui::TextLinkOpenURL("claude.com/claude-code", kSite);
        ImGui::Spacing();
        if (TextButton(icon::kRefreshCw, "Look again")) assistant.FindProgram();
        ImGui::EndChild();
        return;
    }
    PushText(GetFonts().bold, metric::kHeading);
    ImGui::TextWrapped("What do we make in this project?");
    ImGui::PopFont();
    ImGui::Dummy({0, Px(metric::kGap)});
    Wrapped("Claude has the whole editor in its hands: the scene, materials, assets, scripts, plugins, Python, the running game and the engine itself.", color::kMuted);
    ImGui::Dummy({0, Px(metric::kMargin)});
    constexpr const char* kIdeas[] = {"Add a row of street lamps along the wall and light the scene for the night", "Play the game, walk to the door and tell me why it does not open", "Make a wet stone material and put it on the floor"};
    for (const char* idea : kIdeas) {
        ImGui::PushID(idea);
        const float wrap = ImGui::GetContentRegionAvail().x - Px(20), height = ImGui::CalcTextSize(idea, nullptr, false, wrap).y + Px(14);
        const ImVec2 from = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##idea", {wrap + Px(20), height})) assistant.Active().draft.text = idea, assistant.wantsFocus = true;
        NameItem(idea);
        const bool isOver = ImGui::IsItemHovered();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(from, {from.x + wrap + Px(20), from.y + height}, isOver ? color::kHover : color::kSurface, Px(metric::kCorner));
        draw->AddText(nullptr, 0, {from.x + Px(10), from.y + Px(7)}, isOver ? color::kText : color::kMuted, idea, nullptr, wrap);
        ImGui::PopID();
    }
    ImGui::Dummy({0, Px(metric::kMargin)});
    Wrapped("What you write, and what Claude reads to answer, goes to Anthropic with your account. Nothing goes before the first message.", color::kFaint, metric::kSmallText);
    ImGui::EndChild();
}

void AssistantView::DrawWorking(const Conversation& tab, float left) {
    ImGui::SetCursorPosX(left);
    ImGui::Dummy({0, Px(6)});
    const ImVec2 from = ImGui::GetCursorScreenPos();
    const float line = ReadingLine();
    Spinner({from.x + left - ImGui::GetCursorPosX() + Px(12.5f), from.y + line / 2}, Px(5), kOrange);
    const double seconds = tab.WorkingSeconds();
    const std::string status = tab.IsStopping() ? "Stopping" : tab.Status() == "compacting" ? "Making the memory smaller" : kWords[static_cast<size_t>(seconds / 12) % std::size(kWords)];
    ImGui::SetCursorPosX(left + Px(30));
    ImGui::AlignTextToFramePadding();
    Tinted((status + "...").c_str(), kOrange);
    ImGui::SameLine(0, Px(metric::kMargin));
    Tinted((TimeText(seconds) + (GetSettings().On("agent.escape-stops") ? "   Esc to stop" : "")).c_str(), color::kFaint);
}

void AssistantView::DrawJump(Place& place, ImVec2 from, ImVec2 to) {
    if (place.isAtEnd) return;
    const float size = Px(28);
    const ImVec2 corner{(from.x + to.x - size) / 2, to.y - size - Px(metric::kMargin)}, back = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(corner);
    ImGui::BeginChild("##jump", {size, size}, 0, ImGuiWindowFlags_NoBackground);
    if (ImGui::InvisibleButton("##down", {size, size})) place.isAtEnd = true;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 center{corner.x + size / 2, corner.y + size / 2};
    draw->AddCircleFilled(center, size / 2 - 1, ImGui::IsItemHovered() ? color::kSelection : color::kSurface);
    draw->AddCircle(center, size / 2 - 1, color::kLine);
    draw->AddText({center.x - ImGui::CalcTextSize(icon::kArrowDown).x / 2, center.y - ImGui::GetFontSize() / 2}, color::kText, icon::kArrowDown);
    Tooltip("To the end");
    ImGui::EndChild();
    ImGui::SetCursorScreenPos(back);
}

void AssistantView::DrawPinned(Place& place, const std::vector<ChatEntry>& entries, float left, float width, float top) {
    if (!GetSettings().On("agent.pin-message")) return;
    std::optional<size_t> last;
    float end = top - ImGui::GetScrollY();
    for (size_t i = 0; i < entries.size() && end <= 0; ++i) {
        end += EntryView::HeightOf(entries[i]);
        if (entries[i].kind == Kind::Person && end <= 0) last = i;
    }
    if (!last || entries[*last].text.empty()) return;
    const ImVec2 corner = ImGui::GetWindowPos(), from{corner.x + left, corner.y + Px(metric::kGap)}, to{from.x + width, from.y + Px(kTab)};
    ImGui::SetCursorScreenPos(from);
    ImGui::BeginChild("##pinned", {width, Px(kTab)}, 0, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    if (ImGui::InvisibleButton("##message", {width, Px(kTab)})) place.goal = *last;
    NameItem("Your message");
    Tooltip("Your message. Click to go to it");
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(from, to, ImGui::IsItemHovered() ? color::kSelection : color::kSurface, Px(metric::kCorner));
    draw->AddRect(from, to, color::kLine, Px(metric::kCorner));
    const std::string& text = entries[*last].text;
    ImGui::RenderTextEllipsis(draw, {from.x + Px(metric::kMargin), from.y + ImFloor((Px(kTab) - ImGui::GetFontSize()) / 2)}, to, to.x - Px(metric::kMargin), text.substr(0, text.find('\n')).c_str(), nullptr, nullptr);
    ImGui::EndChild();
}

void AssistantView::DrawMessages(App& app, Assistant& assistant, Place& place, float height) {
    Conversation& tab = assistant.Active();
    const ImVec2 from = ImGui::GetCursorScreenPos();
    const float whole = ImGui::GetContentRegionAvail().x;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild("##messages", {0, height}, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    const float room = ImGui::GetContentRegionAvail().x, width = std::min(room - 2 * Px(kSide), Px(kMostWide)), left = ImFloor((room - width) / 2);
    const bool wentUp = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::GetIO().MouseWheel > 0, isDragging = ImGui::GetActiveID() == ImGui::GetWindowScrollbarID(ImGui::GetCurrentWindow(), ImGuiAxis_Y);
    if (wentUp || isDragging) place.isAtEnd = false;
    if (!wentUp && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - Px(4)) place.isAtEnd = true;
    if (std::exchange(assistant.showsEnd, false)) place.isAtEnd = true;
    place.page.Begin();
    ImGui::SetCursorPos({left, Px(metric::kMargin)});
    std::vector<ChatEntry>& entries = tab.Lines().Entries();
    if (tab.IsReading()) Muted("Reading the conversation...");
    else if (entries.empty()) DrawWelcome(assistant, width);
    if (tab.IsCut() && !tab.IsReading()) {
        ImGui::SetCursorPosX(left);
        if (TextButton(icon::kHistory, "Show the messages from before")) tab.ReadAll(), place.isAtEnd = false;
    }
    ImGui::SetCursorPosX(left);
    const float top = ImGui::GetCursorPosY();
    EntryView view(app, place.page, m_pictures);
    const EntryAction action = view.Draw(entries, width, tab.IsWorking());
    if (tab.IsWorking() && tab.Questions().empty()) DrawWorking(tab, left);
    ImGui::Dummy({0, Px(20)});
    place.page.End();
    if (const std::string text = place.page.TakeQuote(); !text.empty()) {
        std::string& draft = tab.draft.text;
        if (place.asksAside) draft = "/btw " + QuoteOf(text) + draft;
        else draft += (draft.empty() || draft.ends_with('\n') ? "" : "\n") + QuoteOf(text);
        assistant.wantsFocus = true;
    }
    if (place.goal) ImGui::SetScrollY(top + EntryView::TopOf(entries, *std::exchange(place.goal, {}))), place.isAtEnd = false;
    else if (place.isAtEnd) ImGui::SetScrollHereY(1);
    DrawPinned(place, entries, left, width, top);
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) ImGui::OpenPopup("##copy");
    if (BeginMenuPopup("##copy")) {
        if (MenuEntry("Copy", icon::kCopy, "Ctrl+C", false, place.page.HasSelection())) place.page.Copy();
        if (MenuEntry("Write about it", icon::kMessageSquare, nullptr, false, place.page.HasSelection())) place.asksAside = false, place.page.Quote();
        if (MenuEntry("Ask beside the conversation", icon::kCornerDownRight, nullptr, false, place.page.HasSelection())) place.asksAside = true, place.page.Quote();
        if (MenuEntry("Select all")) place.page.SelectAll();
        if (MenuEntry("Copy the last answer", "", nullptr, false, !LastAnswer(tab).empty())) ImGui::SetClipboardText(LastAnswer(tab).c_str());
        ImGui::EndPopup();
    }
    ImGui::EndChild();
    DrawJump(place, from, {from.x + whole, from.y + height});
    Do(app, assistant, action);
}

// ─── Under the messages ─────────────────────────────────────────────────────

void AssistantView::DrawLimitCard(App& app, Assistant& assistant) {
    Conversation& tab = assistant.Active();
    Accounts& accounts = assistant.shared.accounts;
    const Account& used = accounts.InUse();
    if (const double now = ImGui::GetTime(); now >= m_askOthersAt) { // to offer only those that have room
        m_askOthersAt = now + kAskOthersEvery;
        for (const auto& account : accounts.All())
            if (account->isOn && account.get() != &used) accounts.AskStatus(*account), accounts.AskUsage(*account);
    }
    const Card card("##limit", ImGui::GetContentRegionAvail().x, color::kGold);
    const int64_t until = used.FullUntil(Now());
    const bool hasReturned = !until && used.limitsRead && !used.limits.empty();
    Wrapped(used.name + (hasReturned ? " has room again." : " reached its limit" + (until ? " and starts again at " + ClockText(until) : "") + "."), color::kText);
    if (assistant.IsLookingForAccount()) return Wrapped("Looking for the account of yours with the most room...", color::kMuted, metric::kSmallText);
    const std::vector<Account*> rested = accounts.WithRoom(used);
    if (rested.empty()) {
        const int64_t first = accounts.FirstReturn();
        const auto owner = std::ranges::find_if(accounts.All(), [&](const auto& account) { return first && account->FullUntil(Now()) == first; });
        if (first && owner != accounts.All().end() && accounts.All().size() > 1) Wrapped("None of your accounts has room now. The first is " + (*owner)->name + ", at " + ClockText(first) + ".", color::kMuted, metric::kSmallText);
        Wrapped("Your message is kept here, and goes when you say so.", color::kMuted, metric::kSmallText);
    } else {
        Wrapped("Go on with another account of yours? The conversation goes with it, and your message is sent again.", color::kMuted, metric::kSmallText);
    }
    ImGui::Dummy({0, Px(2)});
    const Account* chosen = nullptr;
    for (const Account* account : rested) {
        ImGui::PushID(account);
        const std::string room = RoomText(*account);
        if (TextButton(icon::kUser, ("Go on with " + account->name + (room.empty() ? "" : ", " + room)).c_str(), account == rested.front())) chosen = account;
        ImGui::PopID();
    }
    if (TextButton(icon::kRefreshCw, "Try again with this one", hasReturned)) tab.Continue(app);
    ImGui::SameLine();
    if (TextButton(icon::kUsers, "Accounts")) OpenPage(app, assistant, Page::Accounts);
    if (!accounts.isAutomatic && accounts.All().size() > 1 && DrawAutomatic(assistant, "Always do this")) assistant.wantsFocus = true;
    if (chosen) assistant.UseAccount(app, *chosen, false), assistant.wantsFocus = true;
}

void AssistantView::DrawLoginCard(Assistant& assistant) {
    Accounts& accounts = assistant.shared.accounts;
    Account& used = accounts.InUse();
    const Card card("##login", ImGui::GetContentRegionAvail().x, color::kGold);
    Wrapped(used.isLoggingIn ? "Finish the login of " + used.name + " in the window that opened." : used.name + " is not logged in.", color::kText);
    if (used.isLoggingIn) return;
    if (TextButton(icon::kLogIn, "Log in", true)) accounts.Login(used, true);
    ImGui::SameLine();
    if (TextButton(icon::kUsers, "Accounts")) m_page = Page::Accounts, m_accounts.Open(assistant);
}

void AssistantView::DrawTrustCard(Assistant& assistant) {
    const std::filesystem::path& folder = assistant.Active().Folder();
    const Card card("##trust", ImGui::GetContentRegionAvail().x, color::kGold);
    Wrapped("Do you trust the files of " + PathText(folder.filename()) + "?", color::kText);
    Wrapped("It has settings of Claude Code, in .claude or .mcp.json, and those can start programs of this computer. Claude starts here only after your yes.", color::kMuted, metric::kSmallText);
    if (TextButton(icon::kCheck, "Yes, I trust it", true)) assistant.Trust(folder), assistant.wantsFocus = true;
}

void AssistantView::DrawAgainCard(App& app, Conversation& tab) {
    const Card card("##again", ImGui::GetContentRegionAvail().x);
    Wrapped("The last message did not end well. It is kept, and can go again.", color::kMuted, metric::kSmallText);
    if (TextButton(icon::kRefreshCw, "Try again", true)) tab.Continue(app);
}

void AssistantView::DrawTodos(const Conversation& tab, Place& place, float width) {
    const std::vector<TodoStep>& todos = tab.Lines().Todos();
    const auto done = std::ranges::count(todos, TodoStep::State::Done, &TodoStep::state);
    if (todos.empty() || (static_cast<size_t>(done) == todos.size() && !tab.IsWorking())) return;
    const auto now = std::ranges::find(todos, TodoStep::State::Working, &TodoStep::state);
    const Card card("##todos", width);
    const std::string title = std::format("{}  {} of {}  {}", place.showsTodos ? icon::kChevronDown : icon::kChevronRight, done, todos.size(), place.showsTodos || now == todos.end() ? "done" : now->text);
    const ImVec2 from = ImGui::GetCursorScreenPos();
    const float inner = ImGui::GetContentRegionAvail().x;
    if (ImGui::InvisibleButton("##title", {inner, ImGui::GetTextLineHeight()})) place.showsTodos = !place.showsTodos;
    NameItem("Steps");
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::IsItemHovered() ? color::kText : color::kMuted);
    ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), from, {from.x + inner, from.y + Px(metric::kLine)}, from.x + inner, title.c_str(), nullptr, nullptr);
    ImGui::PopStyleColor();
    if (!place.showsTodos) return;
    for (const TodoStep& step : todos) {
        const bool isDone = step.state == TodoStep::State::Done, isNow = step.state == TodoStep::State::Working;
        Wrapped(Labeled(isDone ? icon::kCircleCheck : isNow ? icon::kCircleDot : icon::kCircle, step.text), isDone ? color::kFaint : isNow ? color::kText : color::kMuted, metric::kSmallText);
    }
}

void AssistantView::DrawAgentRow(App& app, Conversation& tab, const RunningAgent& agent, float width) {
    const float height = Px(kAgentRow), side = Px(6), stop = Px(metric::kAction), text = Px(20);
    const ImVec2 from = ImGui::GetCursorScreenPos(), to{from.x + width, from.y + height};
    const ChatEntry* entry = tab.Lines().FindTool(agent.tool);
    const std::string doing = DoingOf(app, agent, entry), time = TimeText(static_cast<double>(std::max<int64_t>(0, Now() - agent.started)));
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImGui::BeginDisabled(!entry);
    const bool isPressed = ImGui::InvisibleButton("##open", {width - stop - Px(metric::kGap), height});
    ImGui::EndDisabled();
    NameItem(agent.name);
    Tooltip((agent.name + (agent.kind.empty() || agent.kind == agent.name ? "" : "  (" + agent.kind + ")") + "\n" + doing + (entry ? "\nClick to see its conversation" : "")).c_str());
    if (ImGui::IsItemHovered()) draw->AddRectFilled({from.x - side, from.y}, {to.x + side, to.y}, color::kHover, Px(metric::kSmallCorner));
    if (isPressed) m_agent = agent.tool, m_agentPlace = {}, m_page = Page::Agent;
    const float right = to.x - stop - Px(metric::kGap), first = from.y + Px(2), second = first + Px(metric::kLine);
    Spinner({from.x + Px(6), first + Px(metric::kLine) / 2}, Px(4), agent.isStopping ? color::kFaint : kOrange);
    PushText(nullptr, metric::kSmallText);
    const float timeFrom = right - ImGui::CalcTextSize(time.c_str()).x;
    draw->AddText({timeFrom, first + ImFloor((Px(metric::kLine) - ImGui::GetFontSize()) / 2)}, color::kFaint, time.c_str());
    ImGui::PushStyleColor(ImGuiCol_Text, doing.starts_with("Waits") ? color::kGold : color::kMuted);
    ImGui::RenderTextEllipsis(draw, {from.x + text, second}, {right, to.y}, right, doing.c_str(), nullptr, nullptr);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::RenderTextEllipsis(draw, {from.x + text, first + ImFloor((Px(metric::kLine) - ImGui::GetFontSize()) / 2)}, {timeFrom - Px(metric::kMargin), second}, timeFrom - Px(metric::kMargin), agent.name.c_str(), nullptr, nullptr);
    ImGui::SetCursorScreenPos({to.x - stop, from.y + ImFloor((height - stop) / 2)});
    if (IconButton("stop", icon::kSquare, "Stop this agent", false, !agent.isStopping)) tab.StopTask(std::string(agent.task));
    ImGui::SetCursorScreenPos({from.x, to.y});
}

void AssistantView::DrawAgents(App& app, Conversation& tab, float width) {
    const std::vector<RunningAgent>& agents = tab.Lines().Agents();
    if (agents.empty()) return;
    const Card card("##agents", width);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    PushText(nullptr, metric::kSmallText);
    Tinted(agents.size() == 1 ? "1 agent is working" : std::format("{} agents are working", agents.size()).c_str(), color::kMuted);
    ImGui::PopFont();
    ImGui::Dummy({0, Px(metric::kGap)});
    // The rows go as far as the edge of the card at both sides, for the color under the mouse.
    const float side = Px(6), inner = ImGui::GetContentRegionAvail().x, shown = static_cast<float>(std::min(agents.size(), kShownAgents)) * Px(kAgentRow);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() - side);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(side, 0));
    ImGui::BeginChild("##rows", {inner + 2 * side, shown}, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoBackground);
    ImGui::PopStyleVar();
    const float room = ImGui::GetContentRegionAvail().x;
    for (size_t i = 0; i < agents.size(); ++i) {
        ImGui::PushID(agents[i].task.c_str());
        DrawAgentRow(app, tab, agents[i], room);
        ImGui::PopID();
    }
    ImGui::Dummy({0, 0});
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

void AssistantView::DrawBottom(App& app, Assistant& assistant, Place& place) {
    Conversation& tab = assistant.Active();
    const float room = ImGui::GetContentRegionAvail().x, width = std::min(room - 2 * Px(kSide - 4), Px(kMostWide)), left = ImFloor((room - width) / 2), top = ImGui::GetCursorPosY();
    ImGui::SetCursorPosX(left);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Px(6), Px(6)));
    ImGui::BeginChild("##bottom", {width, 0}, ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const Account& used = assistant.shared.accounts.InUse();
    if (tab.WillLeave()) {
        const Card card("##leaving", width);
        Wrapped("This one goes on with " + used.name + " when the answer and its agents end.", color::kMuted, metric::kSmallText);
        if (TextButton(icon::kRefreshCw, "Change now")) tab.FollowAccount(app, true);
        Tooltip("Stops the answer, and Claude goes on from there with the other account");
    }
    DrawTodos(tab, place, width);
    DrawAgents(app, tab, width);
    if (tab.Questions().empty()) {
        if (assistant.HasProgram() && assistant.MustAskTrust(tab)) DrawTrustCard(assistant);
        else if (tab.IsBlocked() && tab.CanContinue()) DrawLimitCard(app, assistant);
        else if (assistant.HasProgram() && (used.state == Account::State::Out || used.isLoggingIn)) DrawLoginCard(assistant);
        else if (tab.CanContinue()) DrawAgainCard(app, tab);
        Do(app, assistant, m_composer.Draw(app, assistant, m_pictures, width));
    }
    m_question.Draw(app, tab, width);
    ImGui::Dummy({0, Px(6)});
    ImGui::EndChild();
    ImGui::PopStyleVar();
    m_bottom = ImGui::GetCursorPosY() - top;
}

void AssistantView::DrawChat(App& app, Assistant& assistant) {
    Place& place = m_places[&assistant.Active()];
    HandleKeys(app, assistant, place);
    ImGui::PushID(&assistant.Active());
    DrawMessages(app, assistant, place, std::max(Px(60), ImGui::GetContentRegionAvail().y - m_bottom - Px(metric::kGap)));
    ImGui::PopID();
    DrawBottom(app, assistant, m_places[&assistant.Active()]); // a fork made another conversation the active one
}

// ─── The other pages ────────────────────────────────────────────────────────

void AssistantView::DrawPageTitle(const char* title) {
    ImGui::SetCursorPos({ImGui::GetCursorPosX() + Px(metric::kMargin), ImGui::GetCursorPosY() + Px((metric::kPanelTitle - metric::kAction) / 2 - 1)});
    if (IconButton("back", icon::kArrowLeft, "Back to the conversation  (Esc)")) m_page = Page::Chat;
    ImGui::SameLine(0, Px(6));
    PushText(GetFonts().bold, metric::kSmallText);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImFloor((Px(metric::kAction) - ImGui::GetFontSize()) / 2));
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsAnyItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape)) m_page = Page::Chat;
}

void AssistantView::DrawServers(App& app, Assistant& assistant) {
    Conversation& tab = assistant.Active();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(metric::kWideMargin), Px(metric::kMargin)));
    ImGui::BeginChild("##servers", {0, 0}, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    Wrapped("Programs that give Claude more tools. The one of the editor is always there, with nothing to set up.", color::kMuted, metric::kSmallText);
    if (TextButton(icon::kRefreshCw, "Look again")) tab.AskServers(app);
    ImGui::Spacing();
    if (tab.Servers().empty()) Muted("Asking Claude Code...");
    for (const ServerState& server : tab.Servers()) {
        const Card card(server.name.c_str(), ImGui::GetContentRegionAvail().x);
        const bool isOn = server.state != "disabled", isGood = server.state == "connected", isBad = server.state == "failed" || server.state == "needs-auth";
        PushText(GetFonts().bold, metric::kText);
        ImGui::TextUnformatted(server.name.c_str());
        ImGui::PopFont();
        ImGui::SameLine();
        Tinted((server.state == "needs-auth" ? "needs a login, with /mcp in the terminal of Claude Code" : server.state).c_str(), isGood ? color::kGreen : isBad ? color::kGold : color::kFaint);
        if (!server.problem.empty()) Wrapped(server.problem, color::kRed, metric::kSmallText);
        if (server.name == "nexteditor") continue;
        if (TextButton(isOn ? icon::kEyeOff : icon::kEye, isOn ? "Turn off" : "Turn on")) tab.ChangeServer(server.name, !isOn), tab.AskServers(app);
        ImGui::SameLine();
        if (isOn && TextButton(icon::kRefreshCw, "Connect again")) tab.ReconnectServer(server.name), tab.AskServers(app);
    }
    ImGui::EndChild();
}

void AssistantView::DrawContext(App& app, Assistant& assistant) {
    Conversation& tab = assistant.Active();
    const ContextUse& context = tab.Context();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(metric::kWideMargin), Px(metric::kMargin)));
    ImGui::BeginChild("##context", {0, 0}, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    if (context.most <= 0) {
        Wrapped("Claude Code tells this after the first answer.", color::kMuted);
    } else {
        Wrapped(std::format("{} of {} tokens, {:.0f}%", TokensText(context.used), TokensText(context.most), context.Share() * 100), color::kText);
        const float width = ImGui::GetContentRegionAvail().x;
        const ImVec2 from = ImGui::GetCursorScreenPos();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(from, {from.x + width, from.y + Px(8)}, color::kLine, Px(3));
        draw->AddRectFilled(from, {from.x + width * static_cast<float>(std::min(context.Share(), 1.0)), from.y + Px(8)}, context.Share() > 0.85 ? color::kGold : color::kBlue, Px(3));
        ImGui::Dummy({0, Px(14)});
        for (const auto& [name, tokens] : context.parts) {
            Tinted(name.c_str(), color::kMuted);
            ImGui::SameLine(width * 0.7f);
            Tinted(TokensText(tokens).c_str(), color::kText);
        }
    }
    ImGui::Spacing();
    Wrapped("When it is full, Claude Code makes a summary of what was said and goes on with it. You can ask for that now.", color::kFaint, metric::kSmallText);
    ImGui::BeginDisabled(tab.IsWorking() || tab.IsNew());
    if (TextButton(icon::kLayers, "Make a summary now")) tab.Say(app, {"/compact", {}, ""}), m_page = Page::Chat;
    ImGui::EndDisabled();
    ImGui::EndChild();
}

void AssistantView::DrawRewind(App& app, Assistant& assistant) {
    Conversation& tab = assistant.Active();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(metric::kWideMargin), Px(metric::kMargin)));
    ImGui::BeginChild("##rewind", {0, 0}, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    Wrapped("Choose the message to go back to. Files are those that Claude changed with its own tools. The scene goes back with the undo of the editor.", color::kMuted, metric::kSmallText);
    EntryAction action;
    const std::vector<ChatEntry>& entries = tab.Lines().Entries();
    for (size_t i = entries.size(); i-- > 0;) {
        if (entries[i].kind != Kind::Person) continue;
        const Card card(std::format("##message{}", i).c_str(), ImGui::GetContentRegionAvail().x);
        ClippedText(entries[i].text.substr(0, entries[i].text.find('\n')).c_str(), ImGui::GetContentRegionAvail().x, color::kText);
        if (TextButton(icon::kMessageSquare, "Conversation")) action = {EntryAction::Kind::Rewind, "", i};
        ImGui::SameLine();
        if (TextButton(icon::kFiles, "Files")) action = {EntryAction::Kind::RewindFiles, "", i};
        ImGui::SameLine();
        if (TextButton(icon::kHistory, "Both")) action = {EntryAction::Kind::RewindBoth, "", i};
    }
    ImGui::EndChild();
    if (action.kind != EntryAction::Kind::None) m_page = Page::Chat;
    Do(app, assistant, action);
}

// ─── What the person asks ───────────────────────────────────────────────────

void AssistantView::DrawAgent(App& app, Assistant& assistant) {
    Conversation& tab = assistant.Active();
    ChatEntry* entry = tab.Lines().FindTool(m_agent);
    if (!entry) return void(m_page = Page::Chat);
    const std::vector<RunningAgent>& agents = tab.Lines().Agents();
    const auto agent = std::ranges::find(agents, m_agent, &RunningAgent::tool);
    const bool isRunning = agent != agents.end();
    const std::string given = TextOf(entry->tool.input, "name"), name = given.empty() ? TextOf(entry->tool.input, "description") : given;
    const std::string state = isRunning ? TimeText(static_cast<double>(std::max<int64_t>(0, Now() - agent->started))) + "   " + DoingOf(app, *agent, entry) : "It ended";
    const float side = Px(kSide), whole = ImGui::GetContentRegionAvail().x;
    const ImVec2 button{whole - Px(metric::kAction) - Px(metric::kMargin), ImGui::GetCursorPosY() + Px((metric::kPanelTitle - metric::kAction) / 2 - 1)};
    DrawPageTitle(name.empty() ? "Agent" : name.c_str());
    if (isRunning) {
        const ImVec2 back = ImGui::GetCursorPos();
        ImGui::SetCursorPos(button);
        if (IconButton("stop", icon::kSquare, "Stop this agent", false, !agent->isStopping)) tab.StopTask(std::string(agent->task));
        ImGui::SetCursorPos(back);
    }
    ImGui::SetCursorPosX(side);
    PushText(nullptr, metric::kSmallText);
    ClippedText(state.c_str(), whole - 2 * side, color::kMuted);
    ImGui::PopFont();
    Place& place = m_agentPlace;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild("##agent", {0, 0}, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    const float room = ImGui::GetContentRegionAvail().x, width = std::min(room - 2 * side, Px(kMostWide)), left = ImFloor((room - width) / 2);
    const bool wentUp = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::GetIO().MouseWheel > 0, isDragging = ImGui::GetActiveID() == ImGui::GetWindowScrollbarID(ImGui::GetCurrentWindow(), ImGuiAxis_Y);
    if (wentUp || isDragging) place.isAtEnd = false;
    if (!wentUp && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - Px(4)) place.isAtEnd = true;
    place.page.Begin();
    ImGui::SetCursorPos({left, Px(metric::kMargin)});
    EntryView view(app, place.page, m_pictures);
    view.canGoBack = false;
    const EntryAction action = view.Draw(entry->tool.steps, width, isRunning);
    m_agentLines.clear();
    for (const ChatEntry& step : entry->tool.steps)
        m_agentLines += (m_agentLines.empty() ? "" : ",") + Quoted(step.kind == Kind::Tool ? "tool: " + step.tool.name : (step.kind == Kind::Person ? "person: " : "text: ") + step.text);
    ImGui::Dummy({0, Px(20)});
    place.page.End();
    if (place.isAtEnd) ImGui::SetScrollHereY(1);
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C) && place.page.HasSelection()) place.page.Copy();
    ImGui::EndChild();
    Do(app, assistant, action);
}

void AssistantView::OpenPage(App& app, Assistant& assistant, Page page) {
    m_page = page;
    if (page == Page::Accounts) m_accounts.Open(assistant);
    if (page == Page::Servers && !assistant.MustAskTrust(assistant.Active())) assistant.Active().AskServers(app);
}

void AssistantView::Do(App& app, Assistant& assistant, const Composer::Asked& asked) {
    Conversation& tab = assistant.Active();
    switch (asked.command) {
    case ChatCommand::Clear: assistant.New(), assistant.wantsFocus = true, m_page = Page::Chat; break;
    case ChatCommand::History: m_history.Open(assistant); break;
    case ChatCommand::Rewind: m_page = Page::Rewind; break;
    case ChatCommand::Fork: assistant.Fork(tab.Lines().Entries().size()); break;
    case ChatCommand::Rename:
        if (asked.text.empty()) m_opensRename = true;
        else GiveName(assistant, tab, asked.text);
        break;
    case ChatCommand::Copy: ImGui::SetClipboardText(LastAnswer(tab).c_str()); break;
    case ChatCommand::Export: ImGui::SetClipboardText(ConversationText(tab).c_str()), app.Notify(LogLevel::Info, "Agent", "The conversation is in the clipboard, as Markdown"); break;
    case ChatCommand::Aside:
        if (asked.text.empty()) app.Notify(LogLevel::Info, "Agent", "Write the question after /btw");
        else if (!assistant.MustAskTrust(tab)) tab.AskAside(app, asked.text);
        break;
    case ChatCommand::Accounts: OpenPage(app, assistant, Page::Accounts); break;
    case ChatCommand::Servers: OpenPage(app, assistant, Page::Servers); break;
    case ChatCommand::Context: OpenPage(app, assistant, Page::Context); break;
    case ChatCommand::FocusView: GetSettings().layers.editor["agent.focus-view"] = !GetSettings().On("agent.focus-view"); break;
    case ChatCommand::Settings: app.settingSection = "Agent", app.OpenDocument("Settings"); break;
    default: break;
    }
}

void AssistantView::Do(App& app, Assistant& assistant, const EntryAction& action) {
    using Do = EntryAction::Kind;
    Conversation& tab = assistant.Active();
    switch (action.kind) {
    case Do::None: break;
    case Do::OpenLink: OpenLink(app, action.text); break;
    case Do::Fork: assistant.Fork(action.index); break;
    case Do::Rewind: tab.GiveBack(tab.RewindTo(action.index)), assistant.wantsFocus = true; break;
    case Do::RewindFiles: tab.RewindFiles(app, action.index, false); break;
    case Do::RewindBoth: tab.RewindFiles(app, action.index, true), assistant.wantsFocus = true; break;
    case Do::StopTask: tab.StopTask(action.text); break;
    }
}

void AssistantView::HandleKeys(App& app, Assistant& assistant, Place& place) {
    if (!ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) return;
    Conversation& tab = assistant.Active();
    const std::vector<ChatEntry>& entries = tab.Lines().Entries();
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && GetSettings().On("agent.escape-stops") && tab.IsWorking() && tab.Questions().empty() && !m_composer.HasList()) tab.Stop(), m_composer.Focus();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C) && place.page.HasSelection()) place.page.Copy();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_T)) assistant.Reopen();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_F)) Do(app, assistant, Composer::Asked{ChatCommand::FocusView, ""});
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Tab)) assistant.Show((assistant.ActiveIndex() + 1) % assistant.Tabs().size());
    const bool goesUp = ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_UpArrow), goesDown = ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_DownArrow);
    if (!goesUp && !goesDown) return;
    if (place.isAtEnd) place.prompt = entries.size();
    for (size_t i = place.prompt; goesUp ? i-- > 0 : ++i < entries.size();)
        if (entries[i].kind == Kind::Person) return void(place.goal = place.prompt = i);
    if (goesDown) place.isAtEnd = true;
}

/// The field of the message goes away when a question or another page takes its place, and ImGui then gives the keyboard to
/// some other panel. It stays in this one.
void AssistantView::KeepKeys() {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const ImGuiWindow* focused = ImGui::GetCurrentContext()->NavWindow;
    if (focused && !focused->Active && ImGui::IsWindowChildOf(const_cast<ImGuiWindow*>(focused), window, false, false)) ImGui::FocusWindow(window);
}

void AssistantView::Draw(App& app, Assistant& assistant) {
    m_pictures.Update();
    m_from = ImGui::GetWindowPos(), m_to = {m_from.x + ImGui::GetWindowWidth(), m_from.y + ImGui::GetWindowHeight()}, m_seen = ImGui::GetFrameCount();
    if (m_page == Page::Chat || m_page == Page::Rewind) {
        DrawHeader(app, assistant);
        if (assistant.HasProgram()) DrawAccountRow(app, assistant);
    }
    switch (m_page) {
    case Page::Chat: DrawChat(app, assistant); break;
    case Page::Accounts: DrawPageTitle("Accounts"), m_accounts.Draw(app, assistant); break;
    case Page::Servers: DrawPageTitle("MCP servers"), DrawServers(app, assistant); break;
    case Page::Context: DrawPageTitle("Memory of the model"), DrawContext(app, assistant); break;
    case Page::Rewind: DrawPageTitle("Go back"), DrawRewind(app, assistant); break;
    case Page::Agent: DrawAgent(app, assistant); break;
    }
    KeepKeys();
    if (std::exchange(m_wasChat, m_page == Page::Chat) != m_wasChat && m_wasChat) assistant.wantsFocus = true;
}

std::string AssistantView::State() const {
    constexpr const char* kPages[] = {"chat", "accounts", "servers", "context", "rewind", "agent"};
    const std::string lines = m_page == Page::Agent ? ",\"agentPageLines\":[" + m_agentLines + "]" : "";
    return "\"agentPage\":" + Quoted(kPages[static_cast<int>(m_page)]) + lines + "," + m_composer.State() + "," + m_question.State();
}

} // namespace next
