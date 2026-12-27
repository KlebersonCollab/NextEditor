#include "code/code_view.h"
#include "ui/icons.h"
#include "settings/settings.h"
#include "ui/widgets.h"
#include <algorithm>
#include <cmath>
#include <imgui_internal.h>
#include <imgui_stdlib.h>
#include <set>

namespace next {
namespace {

constexpr float kMinimapWidth = 84;
constexpr size_t kMaxSuggestions = 8;

ImU32 ColorOf(TokenKind kind) {
    switch (kind) {
    case TokenKind::Keyword: return color::kBlue;
    case TokenKind::Constant: return IM_COL32(200, 160, 220, 255);
    case TokenKind::Function: return IM_COL32(214, 210, 160, 255);
    case TokenKind::Number: return color::kCyan;
    case TokenKind::String: return color::kGold;
    case TokenKind::Comment: return IM_COL32(118, 128, 118, 255);
    case TokenKind::Directive: return color::kRed;
    default: return color::kText;
    }
}

size_t Index(int value) { return static_cast<size_t>(value); }

bool IsWordLetter(char letter) { return std::isalnum(static_cast<unsigned char>(letter)) || letter == '_'; }

} // namespace

void CodeView::GoTo(int line) {
    m_buffer.MoveTo({line - 1, 0}, false);
    m_centerLine = line - 1;
    m_wantsFocus = true;
}

void CodeView::OpenFind(bool replace) {
    m_finding = m_focusFind = true;
    m_replacing = replace;
    if (const std::string selected = m_buffer.SelectedText(); !selected.empty() && selected.find('\n') == std::string::npos) m_find = selected;
    m_drawnRevision = -1;
}

/// Colors, words and matches, made again only when the text changes.
void CodeView::Refresh() {
    if (m_drawnRevision == m_buffer.Revision()) return;
    m_drawnRevision = m_buffer.Revision();
    m_tokens = Tokenize(m_language, m_buffer.Lines());
    std::set<std::string> words(m_language.keywords.begin(), m_language.keywords.end());
    words.insert(m_language.constants.begin(), m_language.constants.end());
    words.insert(m_language.library.begin(), m_language.library.end());
    constexpr int kShortestWord = 3;
    for (size_t i = 0; i < m_tokens.size(); ++i)
        for (const Token& token : m_tokens[i])
            if ((token.kind == TokenKind::Text || token.kind == TokenKind::Function) && token.length >= kShortestWord) {
                const std::string word = m_buffer.Lines()[i].substr(Index(token.start), Index(token.length));
                if (IsWordLetter(word.front())) words.insert(word);
            }
    m_words.assign(words.begin(), words.end());

    m_matches.clear();
    if (!m_finding || m_find.empty()) return;
    const auto equal = [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); };
    for (int line = 0; line < static_cast<int>(m_buffer.Lines().size()); ++line) {
        const std::string& text = m_buffer.Lines()[Index(line)];
        for (auto from = text.begin(); (from = std::search(from, text.end(), m_find.begin(), m_find.end(), equal)) != text.end(); from += static_cast<std::ptrdiff_t>(m_find.size()))
            m_matches.push_back({line, static_cast<int>(from - text.begin())});
    }
}

// ─── Input ──────────────────────────────────────────────────────────────────

void CodeView::HandleKeys(int page) {
    const ImGuiIO& io = ImGui::GetIO();
    if (HandleSuggestionKeys()) return;
    const bool ctrl = io.KeyCtrl, shift = io.KeyShift;
    const auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key); };
    if (io.KeyAlt && !ctrl) {
        if (pressed(ImGuiKey_UpArrow)) m_buffer.MoveLines(-1);
        if (pressed(ImGuiKey_DownArrow)) m_buffer.MoveLines(1);
        return;
    }
    if (pressed(ImGuiKey_LeftArrow)) m_buffer.Move(ctrl ? Movement::WordLeft : Movement::Left, shift);
    if (pressed(ImGuiKey_RightArrow)) m_buffer.Move(ctrl ? Movement::WordRight : Movement::Right, shift);
    if (pressed(ImGuiKey_UpArrow) && !ctrl) m_buffer.Move(Movement::Up, shift);
    if (pressed(ImGuiKey_DownArrow) && !ctrl) m_buffer.Move(Movement::Down, shift);
    if (pressed(ImGuiKey_PageUp)) m_buffer.Move(Movement::PageUp, shift, page);
    if (pressed(ImGuiKey_PageDown)) m_buffer.Move(Movement::PageDown, shift, page);
    if (pressed(ImGuiKey_Home)) m_buffer.Move(ctrl ? Movement::Start : Movement::LineStart, shift);
    if (pressed(ImGuiKey_End)) m_buffer.Move(ctrl ? Movement::End : Movement::LineEnd, shift);
    if (pressed(ImGuiKey_Escape)) m_finding = false, m_drawnRevision = -1;
    HandleEditingKeys();
    if (ctrl) HandleClipboard();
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
        if (!m_buffer.HasSelection()) m_buffer.SelectLineAt(m_buffer.cursor.line);
        ImGui::SetClipboardText(m_buffer.SelectedText().c_str());
        if (cuts) m_buffer.Erase(false, false);
    }
    if (pressed(ImGuiKey_V))
        if (const char* text = ImGui::GetClipboardText()) m_buffer.Replace(m_buffer.SelectionStart(), m_buffer.SelectionEnd(), text, "Paste");
    if (pressed(ImGuiKey_Slash) && m_language.lineComment) m_buffer.ToggleComment(m_language.lineComment);
    if (pressed(ImGuiKey_Space)) m_typed = true;
}

void CodeView::HandleText() {
    ImGuiIO& io = ImGui::GetIO();
    if (io.KeyCtrl && !io.KeyAlt) return;
    for (const ImWchar letter : io.InputQueueCharacters) {
        if (letter < 32 || letter == 127) continue;
        char text[5] = {};
        ImTextCharToUtf8(text, letter);
        m_buffer.Type(text);
        m_typed = letter == '.' || letter == '_' || letter > 127 || std::isalnum(static_cast<int>(letter));
    }
    io.InputQueueCharacters.resize(0);
}

Position CodeView::At(const Layout& layout, ImVec2 mouse) const {
    const int line = std::clamp(static_cast<int>((mouse.y - layout.origin.y) / layout.cell.y), 0, static_cast<int>(m_buffer.Lines().size()) - 1);
    const int wanted = std::max(0, static_cast<int>(std::lround((mouse.x - layout.origin.x - layout.gutter) / layout.cell.x)));
    const std::string& text = m_buffer.Lines()[Index(line)];
    int column = 0;
    for (int letters = 0; column < static_cast<int>(text.size()) && letters < wanted; ++letters)
        do ++column;
        while (column < static_cast<int>(text.size()) && (static_cast<unsigned char>(text[Index(column)]) & 0xC0) == 0x80);
    return {line, column};
}

void CodeView::HandleMouse(const Layout& layout) {
    const ImVec2 mouse = ImGui::GetMousePos();
    const ImGuiWindow* window = ImGui::GetCurrentWindow();
    const bool isInside = ImGui::IsWindowHovered() && window->InnerRect.Contains(mouse);
    const bool isOverText = mouse.x > ImGui::GetWindowPos().x + layout.gutter;
    if (isInside && isOverText) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
    const Position at = At(layout, mouse);
    if (isInside && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const int clicks = ImGui::GetMouseClickedCount(ImGuiMouseButton_Left);
        if (!isOverText || clicks == 3) m_buffer.SelectLineAt(at.line);
        else if (clicks == 2) m_buffer.SelectWordAt(at);
        else m_buffer.MoveTo(at, ImGui::GetIO().KeyShift);
        m_dragging = clicks == 1;
        m_suggestions.clear();
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_dragging = false;
    if (m_dragging && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) m_buffer.MoveTo(at, true);
}

// ─── Completion ─────────────────────────────────────────────────────────────

void CodeView::Suggest() {
    m_suggestions.clear();
    m_suggestion = 0;
    const std::string before = m_buffer.WordBeforeCursor();
    if (before.size() < 2 || !GetSettings().On("code.suggestions")) return;
    // Names of a library complete with their dots, words of the file by the part after the last one.
    const std::string last = before.substr(before.find_last_of('.') + 1);
    const auto starts = [](std::string_view word, std::string_view part) {
        return word.size() > part.size() && std::ranges::equal(word.substr(0, part.size()), part, [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); });
    };
    for (const std::string& word : m_words) {
        const bool fits = starts(word, before) || (last.size() >= 2 && last.size() != before.size() && word.find('.') == std::string::npos && starts(word, last));
        if (fits && m_suggestions.size() < kMaxSuggestions) m_suggestions.push_back(word);
    }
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
        const bool isLibrary = std::ranges::find(m_language.library, word) != m_language.library.end();
        const bool isKeyword = std::ranges::find(m_language.keywords, word) != m_language.keywords.end();
        if (ImGui::Selectable(Labeled(isLibrary ? icon::kLibrary : isKeyword ? icon::kBraces : icon::kWholeWord, word).c_str(), static_cast<int>(i) == m_suggestion, 0, {Px(260), 0})) chosen = word;
    }
    ImGui::End();
    ImGui::PopStyleVar();
    if (chosen.empty()) return;
    Accept(chosen);
    m_wantsFocus = true;
}

// ─── Find ───────────────────────────────────────────────────────────────────

void CodeView::Step(int direction) {
    if (m_matches.empty()) return;
    const Position from = m_buffer.SelectionStart();
    size_t next = 0;
    if (direction > 0) {
        const auto after = std::ranges::upper_bound(m_matches, from);
        next = after == m_matches.end() ? 0 : static_cast<size_t>(after - m_matches.begin());
    } else {
        const auto before = std::ranges::lower_bound(m_matches, from);
        next = before == m_matches.begin() ? m_matches.size() - 1 : static_cast<size_t>(before - m_matches.begin()) - 1;
    }
    const Position match = m_matches[next];
    m_buffer.MoveTo(match, false);
    m_buffer.MoveTo({match.line, match.column + static_cast<int>(m_find.size())}, true);
    m_centerLine = match.line;
}

void CodeView::ReplaceAllMatches() {
    std::vector<std::string> lines = m_buffer.Lines();
    for (auto match = m_matches.rbegin(); match != m_matches.rend(); ++match) lines[Index(match->line)].replace(Index(match->column), m_find.size(), m_replace);
    std::string text;
    for (size_t i = 0; i < lines.size(); ++i) text += (i ? "\n" : "") + lines[i];
    m_buffer.ReplaceAll(text, "Replace " + m_find);
}

void CodeView::DrawFind() {
    if (!m_finding) return;
    if (m_focusFind) ImGui::SetKeyboardFocusHere();
    m_focusFind = false;
    if (SearchField("find", "Find", m_find, Px(260))) m_drawnRevision = -1;
    const bool isActive = ImGui::IsItemFocused() || ImGui::IsItemDeactivated();
    if (isActive && ImGui::IsKeyPressed(ImGuiKey_Enter)) {
        Refresh();
        Step(ImGui::GetIO().KeyShift ? -1 : 1);
        m_focusFind = true;
    }
    ImGui::SameLine();
    if (m_replacing) {
        ImGui::SetNextItemWidth(Px(180));
        ImGui::InputTextWithHint("##replace", "Replace with", &m_replace);
        ImGui::SameLine();
        ImGui::BeginDisabled(m_matches.empty());
        if (ImGui::Button("Replace all")) ReplaceAllMatches();
        ImGui::EndDisabled();
        ImGui::SameLine();
    }
    ImGui::AlignTextToFramePadding();
    Muted(m_find.empty() ? "Type to find" : (std::to_string(m_matches.size()) + " found").c_str());
    ImGui::SameLine();
    if (IconButton("previous", icon::kChevronUp, "Previous  (Shift+Enter)")) Step(-1);
    ImGui::SameLine();
    if (IconButton("next", icon::kChevronDown, "Next  (Enter)")) Step(1);
    ImGui::SameLine();
    if (IconButton("close", icon::kX, "Close  (Esc)") || (isActive && ImGui::IsKeyPressed(ImGuiKey_Escape))) m_finding = false, m_wantsFocus = true, m_drawnRevision = -1;
}

// ─── Drawing ────────────────────────────────────────────────────────────────

float CodeView::ColumnX(int line, int column) const {
    const std::string& text = m_buffer.Lines()[Index(line)];
    const auto letters = std::count_if(text.begin(), text.begin() + column, [](char letter) { return (static_cast<unsigned char>(letter) & 0xC0) != 0x80; });
    return static_cast<float>(letters);
}

void CodeView::DrawSelection(const Layout& layout, Position from, Position to, ImU32 tint) const {
    for (int line = std::max(from.line, layout.firstLine); line <= std::min(to.line, layout.lastLine); ++line) {
        const float start = line == from.line ? ColumnX(line, from.column) : 0;
        const float end = line == to.line ? ColumnX(line, to.column) : ColumnX(line, static_cast<int>(m_buffer.Lines()[Index(line)].size())) + 1;
        const float x = layout.origin.x + layout.gutter, y = layout.origin.y + static_cast<float>(line) * layout.cell.y;
        ImGui::GetWindowDrawList()->AddRectFilled({x + start * layout.cell.x, y}, {x + end * layout.cell.x, y + layout.cell.y}, tint);
    }
}

void CodeView::DrawLine(const Layout& layout, int line) const {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const std::string& text = m_buffer.Lines()[Index(line)];
    const float y = layout.origin.y + static_cast<float>(line) * layout.cell.y + (layout.cell.y - ImGui::GetFontSize()) * 0.5f;
    const float x = layout.origin.x + layout.gutter;
    const size_t indent = std::min(text.find_first_not_of(' '), text.size());
    for (size_t column = 4; column < indent; column += 4) {
        const float guide = x + static_cast<float>(column) * layout.cell.x, top = layout.origin.y + static_cast<float>(line) * layout.cell.y;
        draw->AddLine({guide, top}, {guide, top + layout.cell.y}, IM_COL32(52, 52, 52, 255));
    }
    for (const Token& token : m_tokens[Index(line)]) {
        const char* start = text.data() + token.start;
        draw->AddText({x + ColumnX(line, token.start) * layout.cell.x, y}, ColorOf(token.kind), start, start + token.length);
    }
}

/// Underlines the line and writes the message after it.
void CodeView::DrawProblem(const Layout& layout, const CodeProblem& problem) const {
    const int line = std::clamp(problem.line - 1, 0, static_cast<int>(m_buffer.Lines().size()) - 1);
    if (line < layout.firstLine || line > layout.lastLine) return;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const std::string& text = m_buffer.Lines()[Index(line)];
    const float x = layout.origin.x + layout.gutter, top = layout.origin.y + static_cast<float>(line) * layout.cell.y;
    const float from = x + static_cast<float>(std::min(text.find_first_not_of(' '), text.size())) * layout.cell.x;
    const float to = std::max(x + ColumnX(line, static_cast<int>(text.size())) * layout.cell.x, from + layout.cell.x * 2);
    const float step = Px(3), y = top + layout.cell.y - Px(2);
    for (float at = from; at < to; at += step * 2) {
        draw->AddLine({at, y}, {at + step, y - Px(2)}, color::kRed, Px(1));
        draw->AddLine({at + step, y - Px(2)}, {at + step * 2, y}, color::kRed, Px(1));
    }
    const float inset = (layout.cell.y - ImGui::GetFontSize()) * 0.5f;
    draw->AddText({to + layout.cell.x * 3, top + inset}, IM_COL32(200, 120, 115, 255), problem.text.c_str());
}

void CodeView::DrawText(const Layout& layout, const std::vector<CodeProblem>& problems) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 window = ImGui::GetWindowPos();
    const float width = ImGui::GetWindowWidth();
    const auto top = [&](int line) { return layout.origin.y + static_cast<float>(line) * layout.cell.y; };
    const Position cursor = m_buffer.cursor;
    if (!m_buffer.HasSelection()) draw->AddRectFilled({window.x, top(cursor.line)}, {window.x + width, top(cursor.line) + layout.cell.y}, IM_COL32(38, 38, 38, 255));
    for (const Position match : m_matches) DrawSelection(layout, match, {match.line, match.column + static_cast<int>(m_find.size())}, IM_COL32(110, 88, 40, 150));
    if (m_buffer.HasSelection()) DrawSelection(layout, m_buffer.SelectionStart(), m_buffer.SelectionEnd(), IM_COL32(58, 78, 104, 220));
    if (const Position pair = m_buffer.MatchingBracket(); pair != cursor) DrawSelection(layout, pair, {pair.line, pair.column + 1}, IM_COL32(90, 90, 90, 255));
    for (int line = layout.firstLine; line <= layout.lastLine; ++line) DrawLine(layout, line);
    for (const CodeProblem& problem : problems) DrawProblem(layout, problem);

    // The numbers stay in place when the text scrolls to the side.
    draw->AddRectFilled({window.x, window.y}, {window.x + layout.gutter - Px(6), window.y + ImGui::GetWindowHeight()}, color::kBackground);
    for (int line = layout.firstLine; line <= layout.lastLine; ++line) {
        const std::string number = std::to_string(line + 1);
        const bool isWrong = std::ranges::find(problems, line + 1, &CodeProblem::line) != problems.end();
        const float x = window.x + layout.gutter - Px(18) - static_cast<float>(number.size()) * layout.cell.x;
        draw->AddText({x, top(line) + (layout.cell.y - ImGui::GetFontSize()) * 0.5f}, isWrong ? color::kRed : line == cursor.line ? color::kText : IM_COL32(100, 100, 100, 255), number.c_str());
    }
    const bool isBlinkOn = std::fmod(ImGui::GetTime() - m_blinkStart, 1.0) < 0.55;
    if (ImGui::IsWindowFocused() && isBlinkOn) {
        const float x = layout.origin.x + layout.gutter + ColumnX(cursor.line, cursor.column) * layout.cell.x;
        draw->AddRectFilled({x, top(cursor.line) + Px(2)}, {x + Px(2), top(cursor.line) + layout.cell.y - Px(2)}, color::kAccent);
    }
}

void CodeView::DrawMinimap(ImVec2 from, ImVec2 size, const std::vector<CodeProblem>& problems) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float lines = static_cast<float>(m_buffer.Lines().size());
    const float step = std::min(Px(3), size.y / lines), letter = Px(0.9f);
    draw->AddRectFilled(from, {from.x + size.x, from.y + size.y}, color::kBackground);
    ImGui::PushClipRect(from, {from.x + size.x, from.y + size.y}, true);
    for (size_t line = 0; line < m_tokens.size(); ++line)
        for (const Token& token : m_tokens[line]) {
            if (token.kind == TokenKind::Text && m_buffer.Lines()[line][Index(token.start)] == ' ') continue;
            const ImVec2 at(from.x + Px(6) + static_cast<float>(token.start) * letter, from.y + static_cast<float>(line) * step);
            draw->AddRectFilled(at, {at.x + static_cast<float>(token.length) * letter, at.y + std::max(step * 0.6f, 1.0f)}, (ColorOf(token.kind) & 0x00FFFFFF) | 0x90000000);
        }
    for (const CodeProblem& problem : problems) {
        const float y = from.y + static_cast<float>(problem.line - 1) * step;
        draw->AddRectFilled({from.x, y}, {from.x + size.x, y + std::max(step, Px(2))}, IM_COL32(231, 148, 142, 120));
    }
    const float lineHeight = LineHeight(), top = from.y + m_scrollY / lineHeight * step, height = m_viewHeight / lineHeight * step;
    ImGui::SetCursorScreenPos(from);
    ImGui::InvisibleButton("##minimap", size);
    if (ImGui::IsItemActive()) m_wantedScroll = ((ImGui::GetMousePos().y - from.y) / step) * lineHeight - m_viewHeight / 2;
    draw->AddRectFilled({from.x, top}, {from.x + size.x, top + height}, IM_COL32(255, 255, 255, ImGui::IsItemHovered() ? 34 : 20));
    ImGui::PopClipRect();
}

void CodeView::HandleInput(int page) {
    if (ImGui::IsWindowFocused()) {
        ImGui::GetCurrentContext()->WantTextInputNextFrame = 1; // plain letters are text here, not shortcuts
        ImGui::SetNextFrameWantCaptureKeyboard(true);
        const int before = m_buffer.Revision();
        HandleKeys(page);
        HandleText();
        if (m_buffer.cursor != m_lastCursor || before != m_buffer.Revision()) {
            m_followCursor = true;
            m_blinkStart = ImGui::GetTime();
        }
        Refresh();
        if (m_typed) Suggest();
        else if (m_buffer.cursor != m_lastCursor) m_suggestions.clear();
        m_typed = false;
    } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        m_suggestions.clear();
    }
}

/// Follows the cursor, or goes where Go to line, Find or the minimap asked.
void CodeView::Scroll(const Layout& layout, ImVec2 cursor) {
    if (m_centerLine >= 0) ImGui::SetScrollY(std::max(0.0f, static_cast<float>(m_centerLine) * layout.cell.y - m_viewHeight / 2));
    else if (m_wantedScroll >= 0) ImGui::SetScrollY(m_wantedScroll);
    else if (m_followCursor) {
        const float width = ImGui::GetWindowWidth();
        if (cursor.y < ImGui::GetScrollY()) ImGui::SetScrollY(cursor.y);
        if (cursor.y + layout.cell.y * 2 > ImGui::GetScrollY() + m_viewHeight) ImGui::SetScrollY(cursor.y + layout.cell.y * 2 - m_viewHeight);
        if (cursor.x - layout.gutter < ImGui::GetScrollX()) ImGui::SetScrollX(cursor.x - layout.gutter);
        if (cursor.x + layout.cell.x * 4 > ImGui::GetScrollX() + width) ImGui::SetScrollX(cursor.x + layout.cell.x * 4 - width);
    }
    m_centerLine = -1;
    m_wantedScroll = -1;
    m_followCursor = false;
}

float CodeView::LineHeight() { return ImFloor(Px(GetSettings().Number("code.text-size") * GetSettings().Number("code.line-height") / 100)); }

void CodeView::Draw(const std::vector<CodeProblem>& problems) {
    DrawFind();
    Refresh();
    const ImVec2 area = ImGui::GetContentRegionAvail();
    const float minimap = area.x > Px(500) && GetSettings().On("code.minimap") ? Px(kMinimapWidth) : 0;
    const ImVec2 corner = ImGui::GetCursorScreenPos();
    if (m_wantsFocus) ImGui::SetNextWindowFocus();
    m_wantsFocus = false;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color::kBackground);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild("##code", {area.x - minimap, area.y}, 0,
                      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_AlwaysVerticalScrollbar);
    PushText(GetFonts().mono, GetSettings().Number("code.text-size") / ImGui::GetStyle().FontScaleMain); // its own size, whatever the size of the rest
    Layout layout;
    layout.cell = {ImGui::CalcTextSize("MMMMMMMMMM").x / 10, LineHeight()};
    layout.gutter = layout.cell.x * static_cast<float>(std::max<size_t>(std::to_string(m_buffer.Lines().size()).size(), 3)) + Px(34);
    layout.origin = ImGui::GetCursorScreenPos();
    m_viewHeight = ImGui::GetWindowHeight();
    const int page = std::max(1, static_cast<int>(m_viewHeight / layout.cell.y) - 1);

    HandleInput(page);
    HandleMouse(layout);
    Refresh();
    m_lastCursor = m_buffer.cursor;

    const ImVec2 cursor(layout.gutter + ColumnX(m_buffer.cursor.line, m_buffer.cursor.column) * layout.cell.x, static_cast<float>(m_buffer.cursor.line) * layout.cell.y);
    Scroll(layout, cursor);
    m_scrollY = ImGui::GetScrollY();
    layout.firstLine = std::max(0, static_cast<int>(m_scrollY / layout.cell.y));
    layout.lastLine = std::min(static_cast<int>(m_buffer.Lines().size()) - 1, layout.firstLine + page + 2);
    DrawText(layout, problems);
    size_t longest = 0;
    for (const std::string& line : m_buffer.Lines()) longest = std::max(longest, line.size());
    ImGui::Dummy({layout.gutter + static_cast<float>(longest + 8) * layout.cell.x, static_cast<float>(m_buffer.Lines().size() + 4) * layout.cell.y});
    const ImVec2 below(layout.origin.x + cursor.x, layout.origin.y + cursor.y + layout.cell.y + Px(2));
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    if (minimap > 0) DrawMinimap({corner.x + area.x - minimap, corner.y}, {minimap, area.y}, problems);
    DrawSuggestions(below);
}

} // namespace next
