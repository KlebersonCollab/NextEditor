#include "code/code_view.h"
#include "settings/settings.h"
#include "ui/icons.h"
#include "ui/item_names.h"
#include "ui/widgets.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <imgui_internal.h>
#include <imgui_stdlib.h>
#include <set>

namespace next {
namespace {

constexpr float kMinimapWidth = 84;
constexpr float kMinimapLine = 3;
constexpr float kMinimapLetter = 0.9f;
constexpr float kFindWidth = 524;
constexpr float kFindCount = 90;
constexpr int kFindMoved = 5; // buttons that go under the field in a narrow box: the options and the steps
constexpr size_t kMaxSuggestions = 8;
/// Lines above and below the cursor whose words are suggested.
constexpr int kWordsAround = 10000;
constexpr size_t kMostTokens = 4000;
/// Up to here a frame finds what can be closed. A longer text is read in another thread, after a rest.
constexpr size_t kFoldsInFrame = 500;
constexpr int kMostLeads = 5;
constexpr double kFoldRest = 0.3; // seconds
/// From the text to the left: the arrow of a block, the mark of git and the number.
constexpr float kNumberRoom = 48;
constexpr float kNumberEnd = 32;
constexpr float kMarkStart = 26;
constexpr float kArrowStart = 21;
constexpr float kGutterEnd = 4;
/// The options of code.whitespace, in their order.
enum SpacesShown { kNoSpaces, kSelectedSpaces };
/// What a frame gives to read lines that are not read yet.
constexpr std::chrono::milliseconds kReadTime{4};

// Colors of the theme "Dark 2026" of VS Code.
constexpr ImU32 kCurrentLine = IM_COL32(36, 37, 38, 255);
constexpr ImU32 kSelected = IM_COL32(39, 103, 130, 221);
constexpr ImU32 kMatch = IM_COL32(39, 103, 130, 128);
constexpr ImU32 kPart = IM_COL32(58, 61, 65, 102);
constexpr ImU32 kBracket = IM_COL32(57, 148, 188, 85);
constexpr ImU32 kLineNumber = IM_COL32(133, 136, 137, 255);
constexpr ImU32 kCurrentNumber = IM_COL32(187, 190, 191, 255);
constexpr ImU32 kGuide = IM_COL32(131, 132, 133, 77);
constexpr ImU32 kCursorGuide = IM_COL32(131, 132, 133, 160);
constexpr ImU32 kSpace = IM_COL32(227, 228, 226, 120);
constexpr ImU32 kWidget = IM_COL32(32, 33, 34, 255);

size_t Index(int value) { return static_cast<size_t>(value); }

bool IsWordLetter(char letter) { return std::isalnum(static_cast<unsigned char>(letter)) || letter == '_'; }
bool IsContinuation(char letter) { return (static_cast<unsigned char>(letter) & 0xC0) == 0x80; }
bool IsSameLetter(char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); }

/// The columns of the letter that begins at `at`: two for an emoji, none for what only joins or changes others. Only while the
/// face of the code is the one in use.
int ColumnsOf(std::string_view text, size_t at) {
    constexpr unsigned char kThreeBytes = 0xE0; // no letter with fewer is wide
    if (static_cast<unsigned char>(text[at]) < kThreeBytes) return 1;
    unsigned int letter = 0;
    ImTextCharFromUtf8(&letter, text.data() + at, text.data() + text.size());
    ImFontBaked* face = ImGui::GetFontBaked();
    return static_cast<int>(std::lround(face->GetCharAdvance(static_cast<ImWchar>(letter)) / face->GetCharAdvance('0')));
}

/// Moves `at` over a number of columns, and not past the end nor into the parts of one letter. Returns how many there were.
int Skip(std::string_view text, size_t& at, size_t end, int columns) {
    int skipped = 0;
    while (at < end) {
        const int next = ColumnsOf(text, at);
        if (skipped >= columns && next > 0) break;
        skipped += next;
        do ++at;
        while (at < end && IsContinuation(text[at]));
    }
    return skipped;
}

} // namespace

void CodeView::GoTo(int line) {
    m_buffer.MoveTo({line - 1, 0}, false);
    m_centerLine = m_buffer.cursor.line;
    m_wantsFocus = true;
}

float CodeView::FirstLine() const { return m_wantedLine >= 0 ? m_wantedLine : LineOf(m_scrollY); }

// ─── Colors ─────────────────────────────────────────────────────────────────

/// What is known about the text, made again only from the line that changed.
void CodeView::Refresh() {
    const std::vector<std::string>& lines = m_buffer.Lines();
    const ChangedLines changed = m_buffer.TakeChanged();
    const size_t first = Index(changed.first);
    if (first < lines.size()) {
        m_states.resize(std::min(m_states.size(), first + 1));
        m_tokens.clear();
        m_tabStarts.clear();
        m_longest = std::ranges::max(lines, {}, &std::string::size).size();
    }
    if (m_tokens.size() > kMostTokens) m_tokens.clear();
    if (m_tabStarts.size() > kMostTokens) m_tabStarts.clear();
    m_find.Ask(m_finding ? m_query : TextQuery{});
    m_find.Follow(changed);
    m_folds.Follow(changed, static_cast<int>(lines.size()));
    FindFoldsOfText(first < lines.size());
    if (!m_find.IsWorking() && std::exchange(m_wantsFirst, false)) Step(0);
}

void CodeView::ReadUpTo(int line) {
    constexpr size_t kBetweenLooks = 64;
    const auto start = std::chrono::steady_clock::now();
    while (m_states.size() <= Index(line)) {
        LineState state = m_states.back();
        TokenizeLine(m_language, m_buffer.Lines()[m_states.size() - 1], state);
        m_states.push_back(state);
        if (m_states.size() % kBetweenLooks == 0 && std::chrono::steady_clock::now() - start > kReadTime) return;
    }
}

const std::vector<Token>& CodeView::TokensOf(int line) {
    const std::string& text = m_buffer.Lines()[Index(line)];
    if (Index(line) >= m_states.size()) { // not read yet, so without colors for a moment
        static std::vector<Token> plain;
        plain = {{0, static_cast<int>(text.size()), TokenKind::Text}};
        return plain;
    }
    const auto [slot, isNew] = m_tokens.try_emplace(line);
    LineState state = m_states[Index(line)];
    if (isNew) slot->second = TokenizeLine(m_language, text, state);
    return slot->second;
}

// ─── Folds ──────────────────────────────────────────────────────────────────

void CodeView::FindFoldsOfText(bool hasChanged) {
    if (hasChanged) m_areFoldsOld = true, m_changedAt = ImGui::GetTime(), m_findingFolds.Drop();
    if (std::optional<std::vector<next::Fold>> found = m_findingFolds.Take()) m_folds.Take(std::move(*found));
    if (!m_areFoldsOld) return;
    const std::vector<std::string>& lines = m_buffer.Lines();
    if (lines.size() <= kFoldsInFrame) return FindFoldsNow();
    if (ImGui::GetTime() - m_changedAt < kFoldRest) return;
    m_areFoldsOld = false;
    m_findingFolds.Start([&language = m_language, lines] { return FindFolds(language, lines); });
}

void CodeView::FindFoldsNow() {
    if (!m_areFoldsOld && !m_findingFolds.IsWorking()) return;
    m_areFoldsOld = false;
    m_findingFolds.Drop();
    m_folds.Take(FindFolds(m_language, m_buffer.Lines()));
}

void CodeView::KeepPlace(float firstLine) {
    m_wantedLine = firstLine;
    if (!m_folds.Hides(m_buffer.cursor.line)) return;
    const int line = m_folds.LineAt(m_folds.RowOf(m_buffer.cursor.line));
    m_buffer.MoveTo({line, static_cast<int>(m_buffer.Lines()[Index(line)].size())}, false);
    if (const float top = ScrollOf(static_cast<float>(line)) - ScrollOf(firstLine); top < LeadRoom(ScrollOf(firstLine)) || top + LineHeight() > m_viewHeight) m_centerLine = line;
}

void CodeView::SetFold(int line, bool isClosed) {
    const float first = FirstLine();
    m_folds.Set(line, isClosed);
    KeepPlace(first);
}

void CodeView::Fold(bool isClosed) {
    Refresh();
    FindFoldsNow();
    if (const next::Fold* around = m_folds.Around(m_buffer.cursor.line, !isClosed)) SetFold(around->first, isClosed);
}

void CodeView::FoldAll(bool isClosed) {
    Refresh();
    FindFoldsNow();
    const float first = FirstLine();
    m_folds.SetAll(isClosed);
    KeepPlace(first);
}

float CodeView::ScrollOf(float line) const {
    const float whole = std::floor(line);
    return (static_cast<float>(m_folds.RowOf(static_cast<int>(whole))) + line - whole) * LineHeight();
}

float CodeView::LineOf(float scroll) const {
    const float row = scroll / LineHeight(), whole = std::floor(row);
    return static_cast<float>(m_folds.LineAt(static_cast<int>(whole))) + row - whole;
}

/// A quarter of the height at most: with large letters the text needs the room.
int CodeView::MostLeads() const { return GetSettings().On("code.sticky-scroll") ? std::min(kMostLeads, static_cast<int>(m_viewHeight / LineHeight()) / 4) : 0; }

float CodeView::LeadRoom(float scroll) const {
    const std::vector<Folds::Lead> leads = m_folds.Leads(std::max(0.0f, scroll) / LineHeight(), MostLeads());
    return leads.empty() ? 0 : (leads.back().row + 1) * LineHeight();
}

int CodeView::HeadOf(int line) const {
    const std::string& text = m_buffer.Lines()[Index(line)];
    const bool isAlone = text.find_last_not_of(' ') == text.find_first_not_of(' ');
    return isAlone && line > 0 && m_buffer.Lines()[Index(line - 1)].find_first_not_of(' ') != std::string::npos ? line - 1 : line;
}

int CodeView::LineBelow(int rows) const { return m_folds.LineAt(std::clamp(m_folds.RowOf(m_buffer.cursor.line) + rows, 0, m_folds.Rows() - 1)); }

// ─── Input ──────────────────────────────────────────────────────────────────

void CodeView::HandleKeys(int page) {
    const ImGuiIO& io = ImGui::GetIO();
    const bool ctrl = io.KeyCtrl, shift = io.KeyShift;
    if (io.KeyAlt && !ctrl) return HandleFindKeys(); // the others are of commands
    if (HandleSuggestionKeys()) return;
    const auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key); };
    if (pressed(ImGuiKey_LeftArrow)) m_buffer.Move(ctrl ? Movement::WordLeft : Movement::Left, shift);
    if (pressed(ImGuiKey_RightArrow)) m_buffer.Move(ctrl ? Movement::WordRight : Movement::Right, shift);
    const auto moveBy = [&](int rows) { m_buffer.Move(Movement::PageDown, shift, LineBelow(rows) - m_buffer.cursor.line); };
    if (pressed(ImGuiKey_UpArrow) && !ctrl) moveBy(-1);
    if (pressed(ImGuiKey_DownArrow) && !ctrl) moveBy(1);
    if (pressed(ImGuiKey_PageUp)) moveBy(-page);
    if (pressed(ImGuiKey_PageDown)) moveBy(page);
    if (pressed(ImGuiKey_Home)) m_buffer.Move(ctrl ? Movement::Start : Movement::LineStart, shift);
    if (pressed(ImGuiKey_End)) m_buffer.Move(ctrl ? Movement::End : Movement::LineEnd, shift);
    if (pressed(ImGuiKey_Escape) && m_finding) CloseFind();
    if (pressed(ImGuiKey_F3)) Step(shift ? -1 : 1);
    HandleEditingKeys();
    if (ctrl && !io.KeyAlt) HandleClipboard(); // both together make letters on many keyboards
}

void CodeView::HandleEditingKeys() {
    const ImGuiIO& io = ImGui::GetIO();
    const auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key); };
    if (!io.KeyCtrl && (pressed(ImGuiKey_Enter) || pressed(ImGuiKey_KeypadEnter))) m_buffer.NewLine();
    if (pressed(ImGuiKey_Backspace)) m_buffer.Erase(false, io.KeyCtrl), m_typed = !m_suggestions.empty();
    if (pressed(ImGuiKey_Delete)) m_buffer.Erase(true, io.KeyCtrl);
    if (!pressed(ImGuiKey_Tab) || io.KeyCtrl) return;
    if (io.KeyShift) m_buffer.Indent(true);
    else if (m_buffer.HasSelection() && m_buffer.SelectionStart().line != m_buffer.SelectionEnd().line) m_buffer.Indent(false);
    else m_buffer.Type(std::string(static_cast<size_t>(IndentSize() - m_buffer.cursor.column % IndentSize()), ' '));
}

void CodeView::HandleClipboard() {
    const auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key); };
    if (pressed(ImGuiKey_A)) m_buffer.SelectAll();
    const bool cuts = pressed(ImGuiKey_X);
    if (cuts || pressed(ImGuiKey_C)) {
        const Position cursor = m_buffer.cursor, anchor = m_buffer.anchor;
        if (!m_buffer.HasSelection()) m_buffer.SelectLineAt(cursor.line);
        ImGui::SetClipboardText(m_buffer.SelectedText().c_str());
        if (cuts) m_buffer.Erase(false, false);
        else m_buffer.cursor = cursor, m_buffer.anchor = anchor;
    }
    if (pressed(ImGuiKey_V))
        if (const char* text = ImGui::GetClipboardText()) m_buffer.Replace(m_buffer.SelectionStart(), m_buffer.SelectionEnd(), text, "Paste");
    if (pressed(ImGuiKey_Space)) m_typed = true;
}

/// Types a letter. Brackets and quotes get what closes them, or go around the selection.
void CodeView::TypeLetter(std::string_view letter) {
    constexpr std::string_view kOpen = "([{\"'`", kClose = ")]}\"'`", kQuotes = "\"'`";
    const size_t known = letter.size() == 1 ? kOpen.find(letter) : std::string_view::npos;
    if (!GetSettings().On("code.auto-close")) return m_buffer.Type(letter);
    if (letter.size() == 1 && m_buffer.TypeOver(letter.front())) return;
    if (known == std::string_view::npos) return m_buffer.Type(letter);
    if (m_buffer.HasSelection()) {
        const std::string selected = m_buffer.SelectedText();
        const bool isOtherQuote = selected.size() == 1 && kQuotes.contains(selected) && kQuotes.contains(letter);
        if (isOtherQuote || selected.find_first_not_of(" \n") == std::string::npos) return m_buffer.Type(letter);
        return m_buffer.Surround(letter.front(), kClose[known]);
    }
    Refresh(); // the letters before this one can be of the same frame
    const Position at = m_buffer.cursor;
    ReadUpTo(at.line);
    const LineState state = Index(at.line) < m_states.size() ? m_states[Index(at.line)] : LineState();
    const std::string_view closing = ClosingOf(m_language, m_buffer.Lines()[Index(at.line)], Index(at.column), state, letter.front());
    if (closing.empty()) m_buffer.Type(letter);
    else m_buffer.TypePair(letter.front(), closing);
}

void CodeView::HandleText() {
    ImGuiIO& io = ImGui::GetIO();
    if (io.KeyCtrl && !io.KeyAlt) return;
    for (const ImWchar letter : io.InputQueueCharacters) {
        if (letter < 32 || letter == 127) continue;
        char text[5] = {};
        ImTextCharToUtf8(text, letter);
        TypeLetter(text);
        m_typed = letter == '.' || letter == '_' || letter > 127 || std::isalnum(static_cast<int>(letter));
    }
    io.InputQueueCharacters.resize(0);
}

Position CodeView::At(const Layout& layout, ImVec2 mouse) const {
    const int row = std::clamp(layout.firstRow + static_cast<int>(std::floor((mouse.y - layout.origin.y) / layout.cell.y)), 0, m_folds.Rows() - 1);
    const int line = std::min(m_folds.LineAt(row), static_cast<int>(m_buffer.Lines().size()) - 1); // a key of this frame can have made the text shorter
    const std::string& text = m_buffer.Lines()[Index(line)];
    size_t column = 0;
    Skip(text, column, text.size(), std::max(0, static_cast<int>(std::lround((mouse.x - layout.origin.x) / layout.cell.x))));
    return {line, static_cast<int>(column)};
}

/// A closed block goes with its first line.
void CodeView::SelectLinesAt(int line) {
    const next::Fold* fold = m_folds.At(line);
    if (!fold || !fold->isClosed) return m_buffer.SelectLineAt(line);
    m_buffer.SelectLineAt(fold->last);
    m_buffer.anchor = {line, 0};
    if (m_buffer.cursor.line == fold->last) std::swap(m_buffer.cursor, m_buffer.anchor); // the end of the text is hidden, and the cursor would open it
}

void CodeView::HandleMouse(const Layout& layout) {
    const ImVec2 mouse = ImGui::GetMousePos();
    const ImGuiWindow* window = ImGui::GetCurrentWindow();
    const bool isInside = ImGui::IsWindowHovered() && window->InnerRect.Contains(mouse);
    const bool isOverText = mouse.x > ImGui::GetWindowPos().x + layout.gutter - Px(kGutterEnd);
    if (isInside && isOverText && !m_isOverButton) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
    const Position at = At(layout, mouse);
    if (isInside && !m_isOverButton && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const int clicks = ImGui::GetMouseClickedCount(ImGuiMouseButton_Left);
        if (!isOverText || clicks == 3) SelectLinesAt(at.line);
        else if (clicks == 2) m_buffer.SelectWordAt(at);
        else m_buffer.MoveTo(at, ImGui::GetIO().KeyShift);
        m_dragging = clicks == 1;
        m_suggestions.clear();
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_dragging = false;
    if (!m_dragging || !ImGui::IsMouseDragging(ImGuiMouseButton_Left)) return;
    m_buffer.MoveTo(at, true);
    if (!window->InnerRect.Contains(mouse)) m_followCursor = true;
}

// ─── Completion ─────────────────────────────────────────────────────────────

void CodeView::Suggest() {
    m_suggestions.clear();
    m_suggestion = 0;
    const std::string before = m_buffer.WordBeforeCursor();
    if (before.size() < 2 || !GetSettings().On("code.suggestions")) return;
    // Names of a library complete with their dots, words of the language and of the file by the part after the last one.
    const std::string last = before.substr(before.find_last_of('.') + 1);
    const auto starts = [](std::string_view word, std::string_view part) { return word.size() > part.size() && std::ranges::equal(word.substr(0, part.size()), part, IsSameLetter); };
    std::set<std::string_view> found;
    for (const auto* words : {&m_language.keywords, &m_language.controls, &m_language.constants, &m_language.types, &m_language.library})
        for (const std::string_view word : *words)
            if (starts(word, before) || (last.size() >= 2 && !word.contains('.') && starts(word, last))) found.insert(word);
    const std::vector<std::string>& lines = m_buffer.Lines();
    const int from = std::max(0, m_buffer.cursor.line - kWordsAround), to = std::min(static_cast<int>(lines.size()), m_buffer.cursor.line + kWordsAround);
    for (int line = from; line < to && last.size() >= 2; ++line) {
        const std::string_view text = lines[Index(line)];
        for (size_t start = 0; start < text.size();) {
            size_t end = start;
            while (end < text.size() && IsWordLetter(text[end])) ++end;
            if (end > start && starts(text.substr(start, end - start), last)) found.insert(text.substr(start, end - start));
            start = end + 1;
        }
    }
    for (const std::string_view word : found)
        if (m_suggestions.size() < kMaxSuggestions) m_suggestions.emplace_back(word);
}

void CodeView::Accept(const std::string& word) {
    const std::string before = m_buffer.WordBeforeCursor();
    const std::string part = word.find('.') == std::string::npos ? before.substr(before.find_last_of('.') + 1) : before;
    const Position end = m_buffer.cursor;
    m_buffer.Replace({end.line, end.column - static_cast<int>(part.size())}, end, word, "Complete " + word);
    m_suggestions.clear();
}

/// Returns true when the list used the key.
bool CodeView::HandleSuggestionKeys() {
    if (m_suggestions.empty()) return false;
    const int count = static_cast<int>(m_suggestions.size());
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) return m_suggestion = (m_suggestion + 1) % count, true;
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) return m_suggestion = (m_suggestion + count - 1) % count, true;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) return m_suggestions.clear(), true;
    if (!ImGui::IsKeyPressed(ImGuiKey_Enter) && !ImGui::IsKeyPressed(ImGuiKey_Tab)) return false;
    Accept(std::string(m_suggestions[Index(m_suggestion)]));
    return true;
}

void CodeView::DrawSuggestions(ImVec2 below) {
    if (m_suggestions.empty()) return;
    ImGui::SetNextWindowPos(below);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(4), Px(4)));
    ImGui::Begin("##suggestions", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoDocking |
                                               ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove);
    ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    std::string chosen;
    for (size_t i = 0; i < m_suggestions.size(); ++i) {
        const std::string& word = m_suggestions[i];
        const bool isLibrary = std::ranges::contains(m_language.library, word);
        const bool isKeyword = std::ranges::contains(m_language.keywords, word) || std::ranges::contains(m_language.controls, word);
        if (ImGui::Selectable(Labeled(isLibrary ? icon::kLibrary : isKeyword ? icon::kBraces : icon::kWholeWord, word).c_str(), static_cast<int>(i) == m_suggestion, 0, {Px(260), 0})) chosen = word;
    }
    ImGui::End();
    ImGui::PopStyleVar();
    if (chosen.empty()) return;
    Accept(chosen);
    m_wantsFocus = true;
}

// ─── Find ───────────────────────────────────────────────────────────────────

void CodeView::OpenFind(bool replace) {
    m_finding = m_focusFind = true;
    m_replacing = replace;
    const std::string selected = m_buffer.SelectedText();
    if (selected.empty() || selected.contains('\n')) return;
    m_query.text.clear();
    for (const char letter : selected) {
        if (m_query.isRegex && std::string_view("\\^$.|?*+()[]{}").contains(letter)) m_query.text += '\\';
        m_query.text += letter;
    }
}

void CodeView::CloseFind() {
    m_finding = m_wantsFirst = false;
    m_wantsFocus = true;
    m_find.KeepInSelection(false);
}

void CodeView::Step(int direction) {
    const TextFind::Match* match = m_find.Beside(direction);
    if (!match) return;
    m_centerLine = match->at.line;
    const Position end = match->End();
    m_buffer.MoveTo(match->at, false);
    m_buffer.MoveTo(end, true);
}

void CodeView::ReplaceMatch() {
    m_find.Replace(m_replace);
    m_wantsFirst = true;
    Refresh();
}

void CodeView::ToggleInSelection() {
    if (!m_find.IsInSelection() && !m_buffer.HasSelection()) return;
    m_find.KeepInSelection(!m_find.IsInSelection());
    m_wantsFirst = true;
}

void CodeView::HandleFindKeys() {
    const ImGuiIO& io = ImGui::GetIO();
    if (!m_finding || !io.KeyAlt || io.KeyCtrl || io.KeyShift) return;
    const auto toggle = [&](ImGuiKey key, bool& option) {
        if (ImGui::IsKeyPressed(key, false)) option = !option, m_wantsFirst = true;
    };
    toggle(ImGuiKey_C, m_query.matchesCase);
    toggle(ImGuiKey_W, m_query.wholeWord);
    toggle(ImGuiKey_R, m_query.isRegex);
    if (ImGui::IsKeyPressed(ImGuiKey_L, false)) ToggleInSelection();
}

std::string CodeView::FindStatus() const {
    if (m_find.IsWorking()) return "Searching...";
    if (m_find.Matches().empty()) return "No results";
    const size_t selected = m_find.Selected();
    return std::format("{} of {}", selected ? std::to_string(selected) : "?", m_find.Matches().size());
}

/// The options, the count and the steps. They go on in the line of the field, or in lines of their own with `perRow` of them in each.
void CodeView::DrawFindButtons(int perRow, bool hasCount) {
    int placed = 0;
    const auto follow = [&] {
        if (!perRow || placed++ % perRow) ImGui::SameLine();
    };
    const auto toggle = [&](const char* id, const char* image, const char* tooltip, bool& option) {
        follow();
        if (IconButton(id, image, tooltip, option)) option = !option, m_wantsFirst = m_focusFind = true;
    };
    toggle("case", "Aa", "Match Case  (Alt+C)", m_query.matchesCase);
    toggle("word", icon::kWholeWord, "Match Whole Word  (Alt+W)", m_query.wholeWord);
    toggle("regex", ".*", "Use Regular Expression  (Alt+R)", m_query.isRegex);
    if (hasCount) {
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        const std::string status = FindStatus();
        ClippedText(status.c_str(), Px(kFindCount), m_find.Matches().empty() && !m_query.text.empty() && !m_find.IsWorking() ? color::kRed : color::kMuted);
        NameItem(status);
    }
    follow();
    if (!perRow || perRow >= kFindMoved) AlignRight(Px(perRow ? 2 * metric::kAction + metric::kGap : 4 * metric::kAction + 3 * metric::kGap));
    if (IconButton("previous", icon::kArrowUp, "Previous Match  (Shift+Enter)", false, !m_find.Matches().empty())) Step(-1);
    follow();
    if (IconButton("next", icon::kArrowDown, "Next Match  (Enter)", false, !m_find.Matches().empty())) Step(1);
}

void CodeView::DrawReplace(float width) {
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + Px(metric::kAction + metric::kGap));
    ImGui::SetNextItemWidth(width);
    ImGui::PushItemFlag(ImGuiItemFlags_NoTabStop, false);
    ImGui::InputTextWithHint("##replace", "Replace", &m_replace);
    ImGui::PopItemFlag();
    if (ImGui::IsItemDeactivated() && ImGui::IsKeyPressed(ImGuiKey_Enter)) ReplaceMatch(), ImGui::SetKeyboardFocusHere(-1);
    const bool canReplace = !m_find.Matches().empty() && !m_find.IsWorking();
    ImGui::SameLine();
    if (IconButton("replace-one", icon::kCornerDownRight, "Replace  (Enter)", false, canReplace)) ReplaceMatch();
    ImGui::SameLine();
    if (IconButton("replace-all", icon::kRepeat, "Replace All", false, canReplace)) m_find.ReplaceAll(m_replace);
}

/// The box over the text, with its top right corner in `corner`.
void CodeView::DrawFind(ImVec2 corner, float room) {
    m_findRoom = 0;
    if (!m_finding) return;
    constexpr int kButtons = 8; // of the first row: three options, the ones at the two sides
    constexpr float kLeastField = 60;
    const std::string problem = m_find.Problem();
    const float width = std::min(Px(kFindWidth), room), padding = Px(metric::kGap);
    const float inner = width - padding * 2, button = Px(metric::kAction + metric::kGap);
    const float beside = inner - button * kButtons - padding - Px(kFindCount); // for the field, with all in one line
    const bool isNarrow = beside < Px(kLeastField);
    const float field = std::max(1.0f, isNarrow ? inner - button * 3 : beside);
    const int perRow = std::max(1, static_cast<int>((inner + padding) / button)), moved = isNarrow ? (kFindMoved + perRow - 1) / perRow : 0;
    const int rows = 1 + m_replacing + !problem.empty();
    const float height = Px(metric::kField) * static_cast<float>(rows) + Px(metric::kAction) * static_cast<float>(moved) + padding * static_cast<float>(rows + moved + 1);
    m_findRoom = height + padding * 2;
    ImGui::SetCursorScreenPos({corner.x - width, corner.y});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kWidget);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padding, padding));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(padding, padding));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, Px(metric::kSmallCorner));
    ImGui::BeginChild("##find", {width, height}, ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoMove);
    {
        const FieldRow row;
        ImGui::PushItemFlag(ImGuiItemFlags_NoTabStop, true); // Tab goes from one field to the other
        const ImVec2 start = ImGui::GetCursorPos();
        ImGui::SetCursorPosY(start.y + Px(metric::kField - metric::kAction) * 0.5f); // in the middle of the field beside it
        if (IconButton("toggle-replace", m_replacing ? icon::kChevronDown : icon::kChevronRight, "Toggle Replace")) m_replacing = !m_replacing;
        ImGui::SetCursorPos({start.x + button, start.y});
        if (std::exchange(m_focusFind, false)) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(field);
        const std::string before = m_query.text;
        ImGui::PushItemFlag(ImGuiItemFlags_NoTabStop, false);
        const bool hasChanged = ImGui::InputTextWithHint("##text", "Find", &m_query.text);
        ImGui::PopItemFlag();
        const bool isActive = ImGui::IsItemFocused() || ImGui::IsItemDeactivated();
        if (ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            m_query.text = before; // Esc would bring back the text from when the field was entered
            CloseFind();
        } else if (hasChanged) {
            m_wantsFirst = true;
        }
        if (ImGui::IsWindowFocused()) HandleFindKeys();
        Refresh();
        if (isActive && ImGui::IsKeyPressed(ImGuiKey_Enter)) Step(ImGui::GetIO().KeyShift ? -1 : 1), m_focusFind = true;
        if (!isNarrow) DrawFindButtons(0, true);
        ImGui::SameLine();
        if (IconButton("in-selection", icon::kTextSelect, "Find in Selection  (Alt+L)", m_find.IsInSelection(), m_find.IsInSelection() || m_buffer.HasSelection())) ToggleInSelection(), m_focusFind = true;
        ImGui::SameLine();
        if (IconButton("close", icon::kX, "Close  (Escape)")) CloseFind();
        if (isNarrow) DrawFindButtons(perRow, inner >= button * kFindMoved + Px(kFindCount));
        if (m_replacing) DrawReplace(field);
        if (!problem.empty()) {
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + Px(metric::kAction + metric::kGap));
            ImGui::AlignTextToFramePadding();
            ClippedText(problem.c_str(), ImGui::GetContentRegionAvail().x, color::kRed);
            NameItem(problem);
        }
        ImGui::PopItemFlag();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
}

// ─── Drawing ────────────────────────────────────────────────────────────────

int CodeView::ColumnOf(Position place) const {
    const std::string& text = m_buffer.Lines()[Index(place.line)];
    int columns = 0;
    for (size_t at = 0; at < Index(place.column); ++at)
        if (!IsContinuation(text[at])) columns += ColumnsOf(text, at);
    return columns;
}

void CodeView::DrawSelection(const Layout& layout, Position from, Position to, ImU32 tint) const {
    for (auto at = std::ranges::lower_bound(layout.lines, from.line); at != layout.lines.end() && *at <= to.line; ++at) {
        const int line = *at;
        const int start = line == from.line ? ColumnOf(from) : 0;
        const int end = line == to.line ? ColumnOf(to) : ColumnOf({line, static_cast<int>(m_buffer.Lines()[Index(line)].size())}) + 1;
        const float y = layout.Top(line);
        ImGui::GetWindowDrawList()->AddRectFilled({layout.origin.x + static_cast<float>(start) * layout.cell.x, y}, {layout.origin.x + static_cast<float>(end) * layout.cell.x, y + layout.cell.y}, tint);
    }
}

/// One line for each step of the indent. The one of the block of the cursor is lighter.
void CodeView::DrawGuides(const Layout& layout) {
    if (!GetSettings().On("code.indent-guides")) return;
    const std::vector<std::string>& lines = m_buffer.Lines();
    const int indent = IndentSize();
    if (const std::array now{m_buffer.cursor.line, m_buffer.Revision(), indent}; std::exchange(m_guideOf, now) != now) m_guide = GuideAround(lines, m_buffer.cursor.line, indent);
    const float width = std::max(1.0f, ImFloor(Px(1)));
    for (const int line : layout.lines) {
        const float top = layout.Top(line);
        const int steps = std::min(GuidesOf(lines, line, indent), layout.lastColumn / indent + 1);
        for (int step = layout.firstColumn / indent; step < steps; ++step) {
            const float x = ImFloor(layout.origin.x + static_cast<float>(step * indent) * layout.cell.x);
            const bool isOfCursor = step == m_guide.step && line >= m_guide.first && line <= m_guide.last;
            ImGui::GetWindowDrawList()->AddRectFilled({x, top}, {x + width, top + layout.cell.y}, isOfCursor ? kCursorGuide : kGuide);
        }
    }
}

/// Only the letters between the two sides of the window: a line can have millions of them.
void CodeView::DrawLine(const Layout& layout, int line, float top) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const std::string& text = m_buffer.Lines()[Index(line)];
    const float y = top + (layout.cell.y - ImGui::GetFontSize()) * 0.5f;
    int column = 0;
    for (const Token& token : TokensOf(line)) {
        size_t at = Index(token.start);
        const size_t end = at + Index(token.length);
        column += Skip(text, at, end, layout.firstColumn - column);
        const size_t start = at;
        const float x = layout.origin.x + static_cast<float>(column) * layout.cell.x;
        column += Skip(text, at, end, layout.lastColumn - column);
        if (at > start) draw->AddText({x, y}, ColorOf(token.kind), text.data() + start, text.data() + at);
        if (column >= layout.lastColumn) return;
    }
}

const std::vector<int>& CodeView::TabsOf(int line) {
    const auto [slot, isNew] = m_tabStarts.try_emplace(line);
    if (isNew && m_tabs) slot->second = m_tabs->StartsIn(m_buffer.Lines()[Index(line)]);
    return slot->second;
}

void CodeView::DrawSpaces(const Layout& layout) {
    const int wanted = GetSettings().Choice("code.whitespace");
    if (wanted == kNoSpaces || (wanted == kSelectedSpaces && !m_buffer.HasSelection())) return;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const bool isPart = wanted == kSelectedSpaces;
    const Position from = isPart ? m_buffer.SelectionStart() : Position{}, to = isPart ? m_buffer.SelectionEnd() : Position{static_cast<int>(m_buffer.Lines().size()), 0};
    const float dot = std::max(1.0f, std::round(ImGui::GetFontSize() * 0.12f)), head = std::round(layout.cell.x * 0.3f);
    const int size = m_tabs ? m_tabs->Size() : 0;
    for (auto shown = std::ranges::lower_bound(layout.lines, from.line); shown != layout.lines.end() && *shown <= to.line; ++shown) {
        const int line = *shown, start = line == from.line ? from.column : 0;
        const std::string& text = m_buffer.Lines()[Index(line)];
        const size_t end = line == to.line ? Index(to.column) : text.size();
        const std::vector<int>& tabs = TabsOf(line);
        const float middle = ImFloor(layout.Top(line) + layout.cell.y / 2);
        size_t at = 0;
        int column = Skip(text, at, end, layout.firstColumn);
        auto tab = tabs.begin();
        while (at < end && column < layout.lastColumn) {
            const int place = static_cast<int>(at);
            const float x = layout.origin.x + static_cast<float>(column) * layout.cell.x;
            while (tab != tabs.end() && *tab + size <= place) ++tab;
            if (tab != tabs.end() && *tab <= place) {
                const int rest = *tab + size - place;
                const float left = x - static_cast<float>(place - *tab) * layout.cell.x + head, right = x + static_cast<float>(rest) * layout.cell.x - head;
                if (place + rest > start) {
                    draw->AddLine({left, middle}, {right, middle}, kSpace, dot / 2);
                    draw->AddLine({right - head, middle - head}, {right, middle}, kSpace, dot / 2);
                    draw->AddLine({right - head, middle + head}, {right, middle}, kSpace, dot / 2);
                }
                at += Index(rest), column += rest;
                continue;
            }
            column += Skip(text, at, end, 1);
            const float corner = ImFloor(x + (layout.cell.x - dot) / 2);
            if (text[Index(place)] == ' ' && place >= start) draw->AddRectFilled({corner, middle - ImFloor(dot / 2)}, {corner + dot, middle - ImFloor(dot / 2) + dot}, kSpace);
        }
    }
}

float CodeView::EndOf(const Layout& layout, int line) const {
    return layout.origin.x + static_cast<float>(ColumnOf({line, static_cast<int>(m_buffer.Lines()[Index(line)].size())})) * layout.cell.x;
}

/// Underlines the line and writes the message after it.
void CodeView::DrawProblem(const Layout& layout, const CodeProblem& problem) const {
    const int line = std::clamp(problem.line - 1, 0, static_cast<int>(m_buffer.Lines().size()) - 1);
    if (!std::ranges::binary_search(layout.lines, line)) return;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const std::string& text = m_buffer.Lines()[Index(line)];
    const float x = layout.origin.x, top = layout.Top(line);
    const float from = x + static_cast<float>(std::min(text.find_first_not_of(' '), text.size())) * layout.cell.x;
    const float to = std::max(EndOf(layout, line), from + layout.cell.x * 2);
    const float step = Px(3), y = top + layout.cell.y - Px(2);
    for (float at = from; at < std::min(to, x + static_cast<float>(layout.lastColumn) * layout.cell.x); at += step * 2) {
        draw->AddLine({at, y}, {at + step, y - Px(2)}, color::kRed, Px(1));
        draw->AddLine({at + step, y - Px(2)}, {at + step * 2, y}, color::kRed, Px(1));
    }
    const float inset = (layout.cell.y - ImGui::GetFontSize()) * 0.5f;
    const next::Fold* fold = m_folds.At(line);
    const float room = fold && fold->isClosed ? CountWidth(*fold) + layout.cell.x : 0;
    draw->AddText({to + layout.cell.x * 3 + room, top + inset}, IM_COL32(200, 120, 115, 255), problem.text.c_str());
}

void CodeView::DrawText(const Layout& layout, const std::vector<CodeProblem>& problems, const CodeDiffMarks* diff) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 window = ImGui::GetWindowPos();
    const Position cursor = m_buffer.cursor;
    const float current = layout.Top(cursor.line);
    if (!m_buffer.HasSelection()) draw->AddRectFilled({window.x, current}, {window.x + ImGui::GetWindowWidth(), current + layout.cell.y}, kCurrentLine);
    if (m_buffer.part) DrawSelection(layout, m_buffer.part->from, m_buffer.part->to, kPart);
    const std::vector<TextFind::Match>& matches = m_find.Matches();
    for (const int line : layout.lines) // and not all from the first to the last one: a closed block can have many
        for (auto match = std::ranges::lower_bound(matches, Position{line, 0}, {}, &TextFind::Match::at); match != matches.end() && match->at.line == line; ++match)
            DrawSelection(layout, match->at, match->End(), kMatch);
    if (m_buffer.HasSelection()) DrawSelection(layout, m_buffer.SelectionStart(), m_buffer.SelectionEnd(), kSelected);
    if (const Position pair = m_buffer.MatchingBracket(); pair != cursor) DrawSelection(layout, pair, {pair.line, pair.column + 1}, kBracket);
    DrawGuides(layout);
    for (const int line : layout.lines) DrawLine(layout, line, layout.Top(line));
    DrawSpaces(layout);
    for (const CodeProblem& problem : problems) DrawProblem(layout, problem);
    if (const bool isBlinkOn = std::fmod(ImGui::GetTime() - m_blinkStart, 1.0) < 0.55; ImGui::IsWindowFocused() && isBlinkOn) {
        const float x = layout.origin.x + static_cast<float>(ColumnOf(cursor)) * layout.cell.x;
        draw->AddRectFilled({x, current + Px(2)}, {x + Px(2), current + layout.cell.y - Px(2)}, kCurrentNumber);
    }

    // The numbers stay in place when the text scrolls to the side.
    draw->AddRectFilled({window.x, window.y}, {window.x + layout.gutter - Px(kGutterEnd), window.y + ImGui::GetWindowHeight()}, color::kBackground);
    for (const int line : layout.lines) {
        const bool isWrong = std::ranges::contains(problems, line + 1, &CodeProblem::line);
        DrawNumber(layout, line, layout.Top(line), isWrong ? color::kRed : line == cursor.line ? kCurrentNumber : kLineNumber);
        if (diff && static_cast<size_t>(line) < diff->lines.size()) {
            const LineChange mark = diff->lines[static_cast<size_t>(line)];
            if (mark != LineChange::None) {
                const float barX = window.x + layout.gutter - Px(kMarkStart);
                const float top = layout.Top(line);
                const ImU32 tint = mark == LineChange::Added ? color::kGreen : color::kBlue;
                draw->AddRectFilled({barX, top}, {barX + Px(3), top + layout.cell.y}, tint);
            }
        }
    }
    if (diff) {
        const float barX = window.x + layout.gutter - Px(kMarkStart);
        for (const int after : diff->deletedAfter) {
            if (after < layout.lines.front() - 1 || after > layout.lines.back() || m_folds.Hides(after)) continue;
            const float y = after < 0 ? layout.Top(0) : layout.Top(after) + layout.cell.y;
            draw->AddTriangleFilled({barX, y - Px(3)}, {barX + Px(5), y}, {barX, y + Px(3)}, color::kRed);
        }
    }
}

void CodeView::DrawNumber(const Layout& layout, int line, float top, ImU32 tint) {
    const std::string number = std::to_string(line + 1);
    const float x = ImGui::GetWindowPos().x + layout.gutter - Px(kNumberEnd) - static_cast<float>(number.size()) * layout.cell.x;
    ImGui::GetWindowDrawList()->AddText({x, top + (layout.cell.y - ImGui::GetFontSize()) * 0.5f}, tint, number.c_str());
}

float CodeView::DrawLeads(const Layout& layout) {
    const std::vector<Folds::Lead> leads = m_folds.Leads(m_scrollY / layout.cell.y, MostLeads());
    if (leads.empty()) return 0;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 window = ImGui::GetWindowPos(), start = ImGui::GetCursorScreenPos();
    const float right = window.x + ImGui::GetWindowWidth(), bottom = window.y + (leads.back().row + 1) * layout.cell.y;
    for (size_t i = 0; i < leads.size(); ++i) {
        const int line = HeadOf(leads[i].line);
        const std::string& text = m_buffer.Lines()[Index(line)];
        const float top = window.y + leads[i].row * layout.cell.y, begin = window.y + static_cast<float>(i) * layout.cell.y; // the ones before it are over what is pushed out
        ImGui::PushID(line);
        ImGui::SetCursorScreenPos({window.x, begin});
        if (ImGui::InvisibleButton("##lead", {right - window.x, std::max(1.0f, top + layout.cell.y - begin)})) {
            m_buffer.MoveTo({line, static_cast<int>(std::min(text.find_first_not_of(' '), text.size()))}, false);
            m_followCursor = true;
        }
        NameItem(text.substr(std::min(text.find_first_not_of(' '), text.size())));
        ImGui::PopID();
        const bool isOver = ImGui::IsItemHovered();
        if (isOver) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        m_isOverButton |= isOver;
        ImGui::PushClipRect({window.x, begin}, {right, bottom}, true);
        draw->AddRectFilled({window.x, top}, {right, top + layout.cell.y}, isOver ? kCurrentLine : color::kBackground);
        DrawNumber(layout, line, top, isOver ? kCurrentNumber : kLineNumber);
        ImGui::PushClipRect({window.x + layout.gutter - Px(kGutterEnd), begin}, {right, bottom}, true);
        DrawLine(layout, line, top);
        ImGui::PopClipRect();
        ImGui::PopClipRect();
    }
    draw->AddRectFilled({window.x, bottom}, {right, bottom + std::max(1.0f, ImFloor(Px(1)))}, kGuide);
    ImGui::SetCursorScreenPos(start);
    return bottom - window.y;
}

std::string CodeView::CountOf(const next::Fold& fold) {
    const int hidden = fold.last - fold.first;
    return std::format("{} line{}", hidden, hidden == 1 ? "" : "s");
}

float CodeView::CountWidth(const next::Fold& fold) { return ImGui::CalcTextSize(CountOf(fold).c_str()).x + Px(8); }

void CodeView::DrawFolds(const Layout& layout) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 window = ImGui::GetWindowPos(), start = ImGui::GetCursorScreenPos(), mouse = ImGui::GetMousePos();
    const float left = window.x + layout.gutter - Px(kArrowStart), side = Px(kArrowStart - kGutterEnd);
    const bool isOverNumbers = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && mouse.x < left + side;
    int pressed = -1;
    for (const int line : layout.lines) {
        const next::Fold* fold = m_folds.At(line);
        if (!fold || (!fold->isClosed && !isOverNumbers)) continue;
        const float top = layout.Top(line);
        ImGui::PushID(line);
        ImGui::SetCursorScreenPos({left, top});
        if (ImGui::InvisibleButton("##fold", {side, layout.cell.y})) pressed = line;
        NameItem(fold->isClosed ? "Unfold" : "Fold");
        m_isOverButton |= ImGui::IsItemHovered();
        const ImU32 tint = ImGui::IsItemHovered() ? color::kText : color::kMuted;
        PushText(GetFonts().body, GetSettings().Number("code.text-size") / ImGui::GetStyle().FontScaleMain);
        const char* arrow = fold->isClosed ? icon::kChevronRight : icon::kChevronDown;
        const ImVec2 size = ImGui::CalcTextSize(arrow);
        draw->AddText({ImFloor(left + (side - size.x) / 2), ImFloor(top + (layout.cell.y - size.y) / 2)}, tint, arrow);
        ImGui::PopFont();
        if (const float x = EndOf(layout, line) + layout.cell.x; fold->isClosed && x > left + side) {
            const std::string count = CountOf(*fold);
            const ImVec2 room(CountWidth(*fold), layout.cell.y - Px(4));
            ImGui::SetCursorScreenPos({x, top + Px(2)});
            if (ImGui::InvisibleButton("##count", room)) pressed = line;
            NameItem(count);
            m_isOverButton |= ImGui::IsItemHovered();
            draw->AddRectFilled({x, top + Px(2)}, {x + room.x, top + Px(2) + room.y}, kPart, Px(metric::kSmallCorner));
            draw->AddText({x + Px(4), top + (layout.cell.y - ImGui::GetFontSize()) * 0.5f}, ImGui::IsItemHovered() ? color::kText : color::kMuted, count.c_str());
        }
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos(start);
    if (pressed >= 0) SetFold(pressed, !m_folds.At(pressed)->isClosed);
}

/// The file in small. One that does not fit moves with the scroll, as in VS Code.
void CodeView::DrawMinimap(ImVec2 from, ImVec2 size, const std::vector<CodeProblem>& problems) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float step = Px(kMinimapLine), letter = Px(kMinimapLetter), lineHeight = LineHeight();
    const int count = m_folds.Rows(), fits = std::max(1, static_cast<int>(size.y / step)); // rows, as all that is counted here
    const int first = count > fits && m_scrollMax > 0 ? static_cast<int>(std::min(m_scrollY / m_scrollMax, 1.0f) * static_cast<float>(count - fits)) : 0, last = std::min(count, first + fits + 1);
    const auto top = [&](float row) { return from.y + (row - static_cast<float>(first)) * step; };
    draw->AddRectFilled(from, {from.x + size.x, from.y + size.y}, color::kBackground);
    ImGui::PushClipRect(from, {from.x + size.x, from.y + size.y}, true);
    ReadUpTo(m_folds.LineAt(last - 1));
    const size_t columns = static_cast<size_t>(size.x / letter);
    for (int row = first; row < last; ++row) {
        const int line = m_folds.LineAt(row);
        const std::string& text = m_buffer.Lines()[Index(line)];
        for (const Token& token : TokensOf(line)) {
            const size_t end = std::min(Index(token.start + token.length), columns);
            for (size_t start = Index(token.start); start < end;) {
                const size_t word = std::min(text.find_first_not_of(' ', start), end), stop = std::min(text.find(' ', word), end);
                const ImVec2 at(from.x + Px(6) + static_cast<float>(word) * letter, top(static_cast<float>(row)));
                if (stop > word) draw->AddRectFilled(at, {at.x + static_cast<float>(stop - word) * letter, at.y + step * 0.6f}, (ColorOf(token.kind) & 0x00FFFFFF) | 0x90000000);
                start = stop;
            }
            if (end == columns) break;
        }
    }
    for (const CodeProblem& problem : problems) {
        const float y = top(static_cast<float>(m_folds.RowOf(problem.line - 1)));
        draw->AddRectFilled({from.x, y}, {from.x + size.x, y + step}, IM_COL32(231, 148, 142, 120));
    }
    const float height = m_viewHeight / lineHeight * step, slider = top(m_scrollY / lineHeight), travel = std::min(size.y, static_cast<float>(count) * step) - height;
    ImGui::SetCursorScreenPos(from);
    ImGui::InvisibleButton("##minimap", size);
    const float mouse = ImGui::GetMousePos().y;
    if (ImGui::IsItemActivated()) {
        m_sliderStart = m_scrollY;
        if (mouse < slider || mouse > slider + height) m_sliderStart = std::clamp((static_cast<float>(first) + (mouse - from.y) / step) * lineHeight - m_viewHeight / 2, 0.0f, m_scrollMax), m_wantedLine = LineOf(m_sliderStart);
    } else if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left) && travel > 0) {
        m_wantedLine = LineOf(std::clamp(m_sliderStart + ImGui::GetMouseDragDelta(ImGuiMouseButton_Left).y / travel * m_scrollMax, 0.0f, m_scrollMax));
    }
    draw->AddRectFilled({from.x, slider}, {from.x + size.x, slider + height}, IM_COL32(255, 255, 255, ImGui::IsItemHovered() || ImGui::IsItemActive() ? 34 : 20));
    ImGui::PopClipRect();
}

void CodeView::HandleInput(int page) {
    if (ImGui::IsWindowFocused()) {
        m_frameWithKeys = ImGui::GetFrameCount();
        ImGui::GetCurrentContext()->WantTextInputNextFrame = 1; // plain letters are text here, not shortcuts
        ImGui::SetNextFrameWantCaptureKeyboard(true);
        const int before = m_buffer.Revision();
        HandleKeys(page);
        HandleText();
        if (m_buffer.cursor != m_lastCursor || before != m_buffer.Revision()) {
            m_followCursor = true;
            m_blinkStart = ImGui::GetTime();
        }
        if (m_typed) Suggest();
        else if (m_buffer.cursor != m_lastCursor) m_suggestions.clear();
        m_typed = false;
    } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        m_suggestions.clear();
    }
}

/// Follows the cursor, or goes where Go to line, Find or the minimap asked. `cursorX` counts from the left of the text.
void CodeView::Scroll(const Layout& layout, float cursorX) {
    const float line = ScrollOf(static_cast<float>(m_buffer.cursor.line));
    if (m_centerLine >= 0) ImGui::SetScrollY(std::max(0.0f, ScrollOf(static_cast<float>(m_centerLine)) - m_viewHeight / 2));
    else if (m_wantedLine >= 0) ImGui::SetScrollY(ScrollOf(m_wantedLine));
    else if (m_followCursor && line < ImGui::GetScrollY() + LeadRoom(ImGui::GetScrollY())) {
        float scroll = line; // and as much higher as the lines that stay at the top there need
        while (scroll > 0 && LeadRoom(scroll) > line - scroll) scroll -= layout.cell.y;
        ImGui::SetScrollY(std::max(0.0f, scroll));
    }
    else if (m_followCursor && line + layout.cell.y * 2 > ImGui::GetScrollY() + m_viewHeight) ImGui::SetScrollY(line + layout.cell.y * 2 - m_viewHeight);
    if (m_followCursor || m_centerLine >= 0) {
        const float room = ImGui::GetWindowWidth() - layout.gutter - layout.cell.x * 4;
        if (cursorX < ImGui::GetScrollX()) ImGui::SetScrollX(cursorX);
        if (cursorX > ImGui::GetScrollX() + room) ImGui::SetScrollX(cursorX - room);
    }
    m_centerLine = -1;
    m_wantedLine = -1;
    m_followCursor = false;
}

float CodeView::LineHeight() { return ImFloor(Px(GetSettings().Number("code.text-size") * GetSettings().Number("code.line-height") / 100)); }

bool CodeView::Draw(const std::vector<CodeProblem>& problems, const char* run, const CodeDiffMarks* diff) {
    Refresh();
    const ImVec2 area = ImGui::GetContentRegionAvail(), corner = ImGui::GetCursorScreenPos();
    if (area.x < 1 || area.y < 1) return false;
    const float minimap = area.x > Px(500) && GetSettings().On("code.minimap") ? Px(kMinimapWidth) : 0;
    if (std::exchange(m_wantsFocus, false) || ImGui::IsWindowFocused()) ImGui::SetNextWindowFocus(); // a click beside the text leaves the keys to it
    const float above = std::min(m_findRoom, area.y / 2), moved = above - std::exchange(m_textStart, above);
    if (moved != 0 && m_scrollY > 0) ImGui::SetNextWindowScroll({-1, std::max(0.0f, m_scrollY + moved)}); // the lines stay where they are, but at the start of a file they make room
    if (above > 0) ImGui::GetWindowDrawList()->AddRectFilled(corner, {corner.x + area.x - minimap, corner.y + above}, color::kBackground), ImGui::SetCursorScreenPos({corner.x, corner.y + above});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color::kBackground);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild("##code", {area.x - minimap, area.y - above}, 0,
                      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_AlwaysVerticalScrollbar);
    PushText(GetFonts().mono, GetSettings().Number("code.text-size") / ImGui::GetStyle().FontScaleMain); // its own size, whatever the size of the rest
    const int count = static_cast<int>(m_buffer.Lines().size());
    const ImVec2 start = ImGui::GetCursorScreenPos(), window = ImGui::GetWindowPos();
    m_viewHeight = ImGui::GetWindowHeight();
    m_scrollY = ImGui::GetScrollY();
    m_scrollMax = ImGui::GetScrollMaxY();
    Layout layout;
    layout.cell = {ImGui::CalcTextSize("MMMMMMMMMM").x / 10, LineHeight()};
    layout.gutter = layout.cell.x * static_cast<float>(std::max<size_t>(std::to_string(count).size(), 3)) + Px(kNumberRoom);
    layout.folds = &m_folds;
    layout.firstRow = std::clamp(static_cast<int>(m_scrollY / layout.cell.y), 0, m_folds.Rows() - 1);
    // From the window and not from the start of the text, which is millions of pixels away in a long file.
    layout.origin = {start.x + layout.gutter, window.y + static_cast<float>(layout.firstRow) * layout.cell.y - m_scrollY};
    layout.firstColumn = static_cast<int>(ImGui::GetScrollX() / layout.cell.x);
    layout.lastColumn = layout.firstColumn + static_cast<int>(area.x / layout.cell.x) + 2;
    const int page = std::max(1, static_cast<int>(m_viewHeight / layout.cell.y) - 1);

    const Position before = m_buffer.cursor;
    HandleInput(page);
    HandleMouse(layout);
    if (m_buffer.cursor != before) m_wantsFirst = false; // the person went on in the text while the search was going on
    Refresh();
    m_lastCursor = m_buffer.cursor;
    if (m_areFoldsOld && m_folds.Hides(m_buffer.cursor.line)) FindFoldsNow(); // a line that was put before a closed one leaves it closed, in a long text too
    m_folds.Show(m_buffer.cursor.line); // whoever took it there: a key, Find, Go to Line, an undo

    const int rows = m_folds.Rows(); // the keys may have changed it
    layout.firstRow = std::min(layout.firstRow, rows - 1);
    for (int row = layout.firstRow; row <= std::min(rows - 1, layout.firstRow + page + 2); ++row) layout.lines.push_back(m_folds.LineAt(row));
    const float cursorX = static_cast<float>(ColumnOf(m_buffer.cursor)) * layout.cell.x;
    Scroll(layout, cursorX);
    ReadUpTo(layout.lines.back());
    DrawText(layout, problems, diff);
    m_isOverButton = false;
    const float leads = DrawLeads(layout);
    ImGui::PushClipRect({window.x, window.y + leads}, {window.x + ImGui::GetWindowWidth(), window.y + m_viewHeight}, true); // no arrow of a line that is under them
    DrawFolds(layout);
    ImGui::PopClipRect();
    ImGui::Dummy({layout.gutter + static_cast<float>(m_longest + 8) * layout.cell.x, static_cast<float>(rows + 4) * layout.cell.y});
    const ImVec2 below(layout.origin.x + cursorX, layout.Top(m_buffer.cursor.line) + layout.cell.y + Px(2));
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    if (minimap > 0) DrawMinimap({corner.x + area.x - minimap, corner.y}, {minimap, area.y}, problems);

    ImVec2 free(corner.x + area.x - minimap - ImGui::GetStyle().ScrollbarSize - Px(metric::kGap), corner.y + Px(metric::kGap));
    const float side = Px(metric::kAction);
    const ImVec2 button(free.x - side, free.y);
    if (run) free.x = button.x - Px(metric::kGap);
    DrawFind(free, free.x - corner.x); // right after the text: ImGui puts the back of a child under the text when another one that it does not touch is between them
    bool runs = false;
    if (run) {
        ImGui::SetCursorScreenPos(button);
        ImGui::BeginChild("##run", {side, side}, 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground);
        runs = IconButton("run", icon::kPlay, run);
        ImGui::EndChild();
    }
    DrawSuggestions(below);
    return runs;
}

} // namespace next
