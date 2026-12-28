#include "terminal/terminal_screen.h"
#include <imgui_internal.h>
#include <algorithm>
#include <format>
#include <imgui.h>
#include <span>
#include <utility>

namespace next {
namespace {

constexpr int kTab = 8;
constexpr size_t kLongestTitle = 256;
constexpr size_t kMostNumbers = 32;
constexpr int kLargestNumber = 9999;

/// The colors of a terminal in the dark theme of VS Code: black, red, green, yellow, blue, magenta, cyan and white, and
/// then the bright ones.
constexpr uint32_t kColors[] = {IM_COL32(0, 0, 0, 255),       IM_COL32(205, 49, 49, 255),   IM_COL32(13, 188, 121, 255), IM_COL32(229, 229, 16, 255),
                                IM_COL32(36, 114, 200, 255),  IM_COL32(188, 63, 188, 255),  IM_COL32(17, 168, 205, 255), IM_COL32(229, 229, 229, 255),
                                IM_COL32(102, 102, 102, 255), IM_COL32(241, 76, 76, 255),   IM_COL32(35, 209, 139, 255), IM_COL32(245, 245, 67, 255),
                                IM_COL32(59, 142, 234, 255),  IM_COL32(214, 112, 214, 255), IM_COL32(41, 184, 219, 255), IM_COL32(229, 229, 229, 255)};
/// What an inverted cell uses in the place of the colors of the theme.
constexpr uint32_t kText = IM_COL32(204, 204, 204, 255);
constexpr uint32_t kBackground = IM_COL32(24, 24, 24, 255);

/// Color of the table of 256: the 16 above, a cube of 6 by 6 by 6 and 24 grays.
/// @ref Dickey, Moy "XTerm Control Sequences", the file 256colres.h
uint32_t ColorOf(int number) {
    if (number < 0 || number > 255) return 0;
    if (number < 16) return kColors[number];
    if (number >= 232) {
        const int gray = 8 + (number - 232) * 10;
        return IM_COL32(gray, gray, gray, 255);
    }
    const auto level = [](int step) { return step ? 55 + step * 40 : 0; };
    number -= 16;
    return IM_COL32(level(number / 36), level(number / 6 % 6), level(number % 6), 255);
}

struct Range {
    char32_t first;
    char32_t last;
};
/// Letters of two cells: those of Asia and the pictures.
/// @ref Unicode Standard Annex 11 "East Asian Width", the classes W and F
constexpr Range kWide[] = {{0x1100, 0x115F}, {0x231A, 0x231B}, {0x23E9, 0x23EC}, {0x25FD, 0x25FE}, {0x2614, 0x2615}, {0x26AA, 0x26AB}, {0x2705, 0x2705},   {0x274C, 0x274C},   {0x2753, 0x2755},   {0x2795, 0x2797},
                           {0x2B1B, 0x2B1C}, {0x2B50, 0x2B50}, {0x2E80, 0x303E}, {0x3041, 0xA4CF}, {0xAC00, 0xD7A3}, {0xF900, 0xFAFF}, {0xFE30, 0xFE6F}, {0xFF00, 0xFF60}, {0xFFE0, 0xFFE6}, {0x1F300, 0x1F64F}, {0x1F680, 0x1F6FF}, {0x1F900, 0x1F9FF}, {0x20000, 0x3FFFD}};
/// Marks that sit on the letter before them.
constexpr Range kNarrow[] = {{0x0300, 0x036F}, {0x200B, 0x200F}, {0x20D0, 0x20FF}, {0xFE00, 0xFE0F}, {0xFEFF, 0xFEFF}};

bool IsIn(std::span<const Range> ranges, char32_t letter) {
    return std::ranges::any_of(ranges, [&](const Range& range) { return letter >= range.first && letter <= range.last; });
}

uint32_t Dimmed(uint32_t color) { return (color & 0x00FFFFFFu) | 0x90000000u; }

} // namespace

TerminalScreen::TerminalScreen(int columns, int rows, size_t keptRows) : m_columns(columns), m_rows(rows), m_keptRows(keptRows), m_bottom(rows - 1) { m_screen.assign(static_cast<size_t>(rows), BlankRow()); }

std::string TerminalScreen::TextOf(size_t index) const {
    std::string text;
    for (const TerminalCell& cell : Row(index).cells) {
        if (cell.isContinued) continue;
        char letter[5] = {};
        ImTextCharToUtf8(letter, cell.letter);
        text += letter;
    }
    return text.erase(text.find_last_not_of(' ') + 1);
}

// ─── Letters ────────────────────────────────────────────────────────────────

void TerminalScreen::Write(std::string_view text) {
    for (const char each : text) {
        const auto byte = static_cast<unsigned char>(each);
        if (m_missingBytes && (byte & 0xC0) == 0x80) {
            m_letter = m_letter << 6 | (byte & 0x3F);
            if (!--m_missingBytes) Take(m_letter);
            continue;
        }
        m_missingBytes = byte >= 0xF0 ? 3 : byte >= 0xE0 ? 2 : byte >= 0xC0 ? 1 : 0;
        if (m_missingBytes) m_letter = byte & (0x3F >> m_missingBytes);
        else Take(byte < 0x80 ? byte : 0xFFFD);
    }
}

void TerminalScreen::Take(char32_t letter) {
    constexpr char32_t kEscape = 0x1B, kBell = 7;
    switch (m_state) {
    case State::Text:
        if (letter == kEscape) m_state = State::Escape;
        else if (letter < 32) Control(letter);
        else if (letter != 127) Put(letter);
        return;
    case State::Escape: return Escape(letter);
    case State::Charset: m_state = State::Text; return;
    case State::Sequence:
        if (letter == kEscape) m_state = State::Escape;
        else if (letter < 32) Control(letter);
        else if (letter >= '0' && letter <= '9') m_numbers.back() = std::min(std::max(m_numbers.back(), 0) * 10 + static_cast<int>(letter - '0'), kLargestNumber);
        else if (letter == ';' || letter == ':') { if (m_numbers.size() < kMostNumbers) m_numbers.push_back(-1); }
        else if (letter < 0x40) m_mark = static_cast<char>(letter);
        else m_state = State::Text, Sequence(static_cast<char>(letter));
        return;
    case State::Title:
        if (letter == kBell) m_state = State::Text;
        else if (letter == kEscape) m_state = State::TitleEscape;
        else if (m_text.size() < kLongestTitle) {
            char bytes[5] = {};
            ImTextCharToUtf8(bytes, letter);
            m_text += bytes;
        }
        break;
    case State::TitleEscape: m_state = State::Text; break;
    case State::Ignored:
        if (letter == kEscape) m_state = State::IgnoredEscape;
        return;
    case State::IgnoredEscape: m_state = letter == '\\' ? State::Text : State::Ignored; return;
    }
    // "0;text" and "2;text" are titles, and the others are not for this terminal.
    if (m_state == State::Text && (m_text.starts_with("0;") || m_text.starts_with("2;"))) m_title = m_text.substr(2);
}

void TerminalScreen::Control(char32_t letter) {
    if (letter == '\r') m_column = 0;
    else if (letter == '\n' || letter == 11 || letter == 12) NextRow();
    else if (letter == '\b') m_column = std::max(0, std::min(m_column, m_columns - 1) - 1);
    else if (letter == '\t') m_column = std::min((m_column / kTab + 1) * kTab, m_columns - 1);
}

void TerminalScreen::Escape(char32_t letter) {
    m_state = State::Text;
    if (letter == '[') m_state = State::Sequence, m_numbers.assign(1, -1), m_mark = 0;
    else if (letter == ']') m_state = State::Title, m_text.clear();
    else if (letter == 'P' || letter == 'X' || letter == '^' || letter == '_') m_state = State::Ignored;
    else if (letter == '(' || letter == ')' || letter == '*' || letter == '+' || letter == '#') m_state = State::Charset;
    else if (letter == '7') m_savedRow = m_row, m_savedColumn = m_column, m_savedStyle = m_style;
    else if (letter == '8') MoveTo(m_savedRow, m_savedColumn), m_style = m_savedStyle;
    else if (letter == 'D') NextRow();
    else if (letter == 'E') m_column = 0, NextRow();
    else if (letter == 'M') {
        if (m_row == m_top) Scroll(m_top, -1);
        else m_row = std::max(0, m_row - 1);
    } else if (letter == 'c') {
        m_style = {}, m_top = 0, m_bottom = m_rows - 1, m_showsCursor = true, m_hasApplicationKeys = m_marksPaste = m_hasLongMouse = false, m_mouse = 0;
        EraseRows(0, m_rows), MoveTo(0, 0);
    }
}

void TerminalScreen::Put(char32_t letter) {
    if (IsIn(kNarrow, letter)) return;
    const int width = letter >= 0x1100 && IsIn(kWide, letter) ? 2 : 1;
    if (m_column + width > m_columns) {
        m_screen[static_cast<size_t>(m_row)].isWrapped = true;
        m_column = 0;
        NextRow();
    }
    uint32_t color = m_style.basic ? kColors[m_style.basic - 1 + (m_style.isBold ? 8 : 0)] : m_style.color, back = m_style.back;
    if (m_style.isInverse) std::swap(color, back), color = color ? color : kBackground, back = back ? back : kText;
    if (m_style.isDim) color = Dimmed(color ? color : kText);
    std::vector<TerminalCell>& cells = Cells(m_row);
    for (int i = 0; i < width && m_column + i < m_columns; ++i) cells[static_cast<size_t>(m_column) + static_cast<size_t>(i)] = {i ? U' ' : letter, color, back, m_style.isUnderlined, i > 0};
    m_column += width; // one past the last column until the next letter comes
    m_last = letter;
}

// ─── Sequences ──────────────────────────────────────────────────────────────

void TerminalScreen::Sequence(char letter) {
    const int count = Number(0, 1), column = std::min(m_column, m_columns - 1);
    if (m_mark == '?' && (letter == 'h' || letter == 'l')) return SetMode(letter == 'h');
    if (m_mark == '>' || m_mark == '=' || m_mark == '<' || m_mark == '!' || m_mark == ' ' || m_mark == '$') return;
    switch (letter) {
    case 'A': return MoveTo(m_row - count, column);
    case 'B': case 'e': return MoveTo(m_row + count, column);
    case 'C': case 'a': return MoveTo(m_row, column + count);
    case 'D': return MoveTo(m_row, column - count);
    case 'E': return MoveTo(m_row + count, 0);
    case 'F': return MoveTo(m_row - count, 0);
    case 'G': case '`': return MoveTo(m_row, count - 1);
    case 'H': case 'f': return MoveTo(count - 1, Number(1, 1) - 1);
    case 'd': return MoveTo(count - 1, column);
    case 'J': {
        const int what = Number(0, 0);
        if (what == 0) EraseCells(m_row, column, m_columns), EraseRows(m_row + 1, m_rows);
        else if (what == 1) EraseRows(0, m_row), EraseCells(m_row, 0, column + 1);
        else if (what == 2) EraseRows(0, m_rows);
        else ForgetPast();
        return;
    }
    case 'K': {
        const int what = Number(0, 0);
        return EraseCells(m_row, what == 0 ? column : 0, what == 1 ? column + 1 : m_columns);
    }
    case 'L': if (m_row >= m_top && m_row <= m_bottom) Scroll(m_row, -count); return;
    case 'M': if (m_row >= m_top && m_row <= m_bottom) Scroll(m_row, count); return;
    case 'S': return Scroll(m_top, count);
    case 'T': return Scroll(m_top, -count);
    case 'X': return EraseCells(m_row, column, column + count);
    case '@': case 'P': {
        std::vector<TerminalCell>& cells = Cells(m_row);
        const auto from = cells.begin() + column;
        const auto moved = static_cast<size_t>(std::min(count, m_columns - column));
        if (letter == '@') cells.insert(from, moved, Blank()), cells.resize(static_cast<size_t>(m_columns));
        else cells.erase(from, from + static_cast<std::ptrdiff_t>(moved)), cells.resize(static_cast<size_t>(m_columns), Blank());
        return;
    }
    case 'b': for (int i = 0; i < std::min(count, m_columns * m_rows); ++i) Put(m_last); return;
    case 'm': return SetStyle();
    case 'r':
        m_top = std::clamp(count - 1, 0, m_rows - 1), m_bottom = std::clamp(Number(1, m_rows) - 1, 0, m_rows - 1);
        if (m_top >= m_bottom) m_top = 0, m_bottom = m_rows - 1;
        return MoveTo(0, 0);
    case 's': m_savedRow = m_row, m_savedColumn = m_column; return;
    case 'u': return MoveTo(m_savedRow, m_savedColumn);
    case 'n':
        if (Number(0, 0) == 5) m_answers += "\x1b[0n";
        else if (Number(0, 0) == 6) m_answers += std::format("\x1b[{};{}R", m_row + 1, column + 1);
        return;
    case 'c': m_answers += "\x1b[?1;2c"; return; // a VT100 with the advanced video option
    default: return;
    }
}

void TerminalScreen::SetMode(bool on) {
    for (const int mode : m_numbers) {
        if (mode == 1) m_hasApplicationKeys = on;
        else if (mode == 25) m_showsCursor = on;
        else if (mode == 2004) m_marksPaste = on;
        else if (mode == 1000 || mode == 1002 || mode == 1003) m_mouse = on ? mode : 0;
        else if (mode == 1006) m_hasLongMouse = on;
        else if (mode == 47 || mode == 1047 || mode == 1049) ShowFullScreen(on);
    }
}

void TerminalScreen::ShowFullScreen(bool on) {
    if (on == IsFullScreen()) return;
    if (on) {
        m_savedRow = m_row, m_savedColumn = m_column;
        m_saved = std::exchange(m_screen, std::vector<TerminalRow>(static_cast<size_t>(m_rows), BlankRow()));
        return MoveTo(0, 0);
    }
    m_screen = std::exchange(m_saved, {});
    m_top = 0, m_bottom = m_rows - 1;
    MoveTo(m_savedRow, m_savedColumn);
}

uint32_t TerminalScreen::ReadColor(size_t& at) const {
    const int kind = Number(at + 1, 0);
    if (kind == 5) return at += 2, ColorOf(Number(at, 0));
    if (kind != 2) return 0;
    at += 4;
    return IM_COL32(Number(at - 2, 0) & 255, Number(at - 1, 0) & 255, Number(at, 0) & 255, 255);
}

void TerminalScreen::SetStyle() {
    for (size_t i = 0; i < m_numbers.size(); ++i) {
        const int code = Number(i, 0);
        if (code == 0) m_style = {};
        else if (code == 1) m_style.isBold = true;
        else if (code == 2) m_style.isDim = true;
        else if (code == 4) m_style.isUnderlined = true;
        else if (code == 7) m_style.isInverse = true;
        else if (code == 22) m_style.isBold = m_style.isDim = false;
        else if (code == 24) m_style.isUnderlined = false;
        else if (code == 27) m_style.isInverse = false;
        else if (code >= 30 && code <= 37) m_style.basic = code - 29;
        else if (code == 38) m_style.basic = 0, m_style.color = ReadColor(i);
        else if (code == 39) m_style.basic = 0, m_style.color = 0;
        else if (code >= 40 && code <= 47) m_style.back = kColors[code - 40];
        else if (code == 48) m_style.back = ReadColor(i);
        else if (code == 49) m_style.back = 0;
        else if (code >= 90 && code <= 97) m_style.basic = 0, m_style.color = kColors[code - 82];
        else if (code >= 100 && code <= 107) m_style.back = kColors[code - 92];
    }
}

// ─── Rows ───────────────────────────────────────────────────────────────────

TerminalCell TerminalScreen::Blank() const {
    TerminalCell cell;
    cell.back = m_style.back;
    return cell;
}

void TerminalScreen::MoveTo(int row, int column) { m_row = std::clamp(row, 0, m_rows - 1), m_column = std::clamp(column, 0, m_columns - 1); }

void TerminalScreen::NextRow() {
    if (m_row == m_bottom) Scroll(m_top, 1);
    else m_row = std::min(m_row + 1, m_rows - 1);
}

void TerminalScreen::Keep(TerminalRow row) {
    m_past.push_back(std::move(row));
    if (m_past.size() > m_keptRows) m_past.pop_front(), ++m_forgotten;
}

void TerminalScreen::Scroll(int top, int count) {
    const auto first = m_screen.begin() + top, end = m_screen.begin() + m_bottom + 1;
    const int moved = std::min(std::abs(count), m_bottom + 1 - top);
    if (count < 0) {
        std::rotate(first, end - moved, end);
        for (auto row = first; row != first + moved; ++row) *row = BlankRow();
        return;
    }
    for (auto row = first; row != first + moved; ++row) {
        if (top == 0 && !IsFullScreen()) Keep(std::move(*row));
        *row = BlankRow();
    }
    std::rotate(first, first + moved, end);
}

void TerminalScreen::EraseRows(int from, int to) {
    for (int row = from; row < to; ++row) m_screen[static_cast<size_t>(row)] = BlankRow();
}

void TerminalScreen::EraseCells(int row, int from, int to) {
    std::vector<TerminalCell>& cells = Cells(row);
    std::fill(cells.begin() + from, cells.begin() + std::min(to, m_columns), Blank());
    if (to >= m_columns) m_screen[static_cast<size_t>(row)].isWrapped = false;
}

void TerminalScreen::Resize(int columns, int rows) {
    if (columns == m_columns && rows == m_rows) return;
    m_columns = columns;
    m_style.back = 0;
    const auto fit = [&](std::vector<TerminalRow>& screen, int& row, bool isKept) {
        // The rows below the cursor go first, and then the oldest ones.
        while (static_cast<int>(screen.size()) > rows && static_cast<int>(screen.size()) - 1 > row) screen.pop_back();
        const int extra = std::max(0, static_cast<int>(screen.size()) - rows);
        for (int i = 0; i < extra && isKept; ++i) Keep(std::move(screen[static_cast<size_t>(i)]));
        screen.erase(screen.begin(), screen.begin() + extra);
        row = std::max(0, row - extra);
        screen.resize(static_cast<size_t>(rows), BlankRow());
        for (TerminalRow& each : screen) each.cells.resize(static_cast<size_t>(columns));
    };
    if (IsFullScreen()) fit(m_saved, m_savedRow, true), fit(m_screen, m_row, false);
    else fit(m_screen, m_row, true);
    m_rows = rows;
    m_top = 0, m_bottom = rows - 1;
    MoveTo(m_row, m_column);
}

} // namespace next
