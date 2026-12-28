#include "agent/markdown.h"
#include "agent/diff.h"
#include "agent/small_html.h"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <map>
#include <optional>

namespace next {
namespace {

constexpr size_t kTab = 4;
/// Limits for a broken text, far above what anybody writes: a link inside of a link, quotes and lists inside of each other, open
/// tags, and the letters of a name that links have (the one of CommonMark).
constexpr int kMostNested = 3;
constexpr int kMostInside = 32;
constexpr size_t kMostTags = 64;
constexpr size_t kLongestName = 999;

bool IsSpace(char letter) { return letter == ' ' || letter == '\t'; }
bool IsBlank(std::string_view line) { return std::ranges::all_of(line, IsSpace); }
bool IsWord(char letter) { return std::isalnum(static_cast<unsigned char>(letter)) || static_cast<unsigned char>(letter) >= 0x80; }

/// Columns before the first letter.
size_t IndentOf(std::string_view line) {
    size_t columns = 0;
    for (const char letter : line) {
        if (letter == ' ') ++columns;
        else if (letter == '\t') columns += kTab - columns % kTab;
        else break;
    }
    return columns;
}

std::string_view Trimmed(std::string_view text) {
    while (!text.empty() && IsSpace(text.front())) text.remove_prefix(1);
    while (!text.empty() && (IsSpace(text.back()) || text.back() == '\r')) text.remove_suffix(1);
    return text;
}

/// Takes away at most this many columns.
std::string_view WithoutIndent(std::string_view line, size_t columns) {
    while (columns > 0 && !line.empty() && IsSpace(line.front())) {
        columns -= std::min(columns, line.front() == '\t' ? kTab : 1);
        line.remove_prefix(1);
    }
    return line;
}

std::string WithoutTabs(std::string_view line) {
    std::string plain;
    for (const char letter : line)
        if (letter == '\t') plain.append(kTab - plain.size() % kTab, ' ');
        else plain += letter;
    return plain;
}

/// Addresses of a file by the name that links give them, in small letters.
using LinkNames = std::map<std::string, std::string>;

std::string Small(std::string_view text) {
    std::string small(text);
    std::ranges::transform(small, small.begin(), [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
    return small;
}

/// "address "title"" or "<address>" without what is around the address.
std::string_view AddressOf(std::string_view text) {
    text = Trimmed(text);
    if (const size_t title = std::min(text.find(" \""), text.find(" '")); title != std::string_view::npos) text = Trimmed(text.substr(0, title));
    if (text.size() > 1 && text.front() == '<' && text.back() == '>') text = text.substr(1, text.size() - 2);
    return text;
}

/// "720", "720px" or "60%", as MarkSpan has it.
float SizeOf(const std::string& text) {
    float size = 0;
    std::from_chars(text.data(), text.data() + text.size(), size);
    return std::max(text.ends_with('%') ? std::min(size / 100, 1.0f) : size, 0.0f);
}

// ─── Inside a line ──────────────────────────────────────────────────────────

/// Reads the marks inside a text: `code`, **bold**, *italic*, ~~struck~~, links and addresses. With the names of the links of a
/// file, it reads what only a file has.
class SpanReader {
public:
    explicit SpanReader(std::string_view text, const LinkNames* names = nullptr, int nested = 0) : m_text(text), m_names(names), m_nested(nested) {}

    MarkText Read() {
        while (m_at < m_text.size()) Step();
        Close();
        return std::move(m_spans);
    }

private:
    void Close() {
        if (!m_style.text.empty()) m_spans.push_back(m_style);
        m_style.text.clear();
    }

    char Before() const { return m_at ? m_text[m_at - 1] : ' '; }

    void Step() {
        const std::string_view rest = m_text.substr(m_at);
        const char letter = rest.front();
        if (letter == '\\' && rest.size() > 1 && std::ispunct(static_cast<unsigned char>(rest[1]))) {
            m_style.text += rest[1];
            m_at += 2;
        } else if (m_names && ((letter == '<' && TakeTag(rest)) || (letter == '&' && TakeLetter(rest)))) {
            return;
        } else if (!(letter == '`' && TakeCode(rest)) && !((letter == '*' || letter == '_' || letter == '~') && TakeMark(rest)) && !(letter == '[' && TakeLink(rest)) && !(letter == '!' && rest.starts_with("![") && TakePicture(rest)) &&
                   !((letter == 'h' || letter == '<') && TakeAddress(rest))) {
            m_style.text += letter;
            ++m_at;
        }
    }

    bool TakeCode(std::string_view rest) {
        const size_t ticks = std::min(rest.find_first_not_of('`'), rest.size());
        const std::string fence(ticks, '`');
        size_t end = rest.find(fence, ticks);
        while (end != std::string_view::npos && end + ticks < rest.size() && rest[end + ticks] == '`') end = rest.find(fence, rest.find_first_not_of('`', end));
        if (end == std::string_view::npos) return m_style.text += fence, m_at += ticks, true;
        std::string_view code = rest.substr(ticks, end - ticks);
        if (code.size() > 2 && code.front() == ' ' && code.back() == ' ') code = code.substr(1, code.size() - 2);
        Close();
        MarkSpan span = m_style;
        span.text = code, span.isCode = true;
        std::ranges::replace(span.text, '\n', ' ');
        m_spans.push_back(std::move(span));
        m_at += end + ticks;
        return true;
    }

    /// Opens or closes a style. A mark that nothing closes stays a letter.
    bool TakeMark(std::string_view rest) {
        const char letter = rest.front();
        const size_t count = std::min(rest.find_first_not_of(letter), rest.size());
        const size_t length = letter == '~' ? 2 : std::min<size_t>(count, count >= 3 ? 3 : 2);
        if (count < length || (letter == '~' && count != 2)) return false;
        const char after = count < rest.size() ? rest[count] : ' ';
        const bool canOpen = !std::isspace(static_cast<unsigned char>(after)) && (letter != '_' || !IsWord(Before()));
        const bool canClose = !std::isspace(static_cast<unsigned char>(Before())) && (letter != '_' || !IsWord(after));
        const bool isBold = length >= 2 && letter != '~', isItalic = length % 2 == 1 && letter != '~', isStruck = letter == '~';
        const bool closes = canClose && (!isBold || m_style.isBold) && (!isItalic || m_style.isItalic) && (!isStruck || m_style.isStruck);
        if (!closes && (!canOpen || rest.find(std::string(length, letter), count) == std::string_view::npos)) return false;
        Close();
        if (isBold) m_style.isBold = !closes;
        if (isItalic) m_style.isItalic = !closes;
        if (isStruck) m_style.isStruck = !closes;
        m_at += length;
        return true;
    }

    /// Finds the bracket that closes each one, in one pass, so that a text full of open ones is read as fast as any other.
    void MatchBrackets() {
        std::vector<size_t> square, round;
        m_closing.assign(m_text.size(), std::string_view::npos);
        const auto close = [&](std::vector<size_t>& open, size_t at) {
            if (!open.empty()) m_closing[open.back()] = at, open.pop_back();
        };
        for (size_t i = 0; i < m_text.size(); ++i) {
            if (m_text[i] == '[') square.push_back(i);
            else if (m_text[i] == '(') round.push_back(i);
            else if (m_text[i] == ']') close(square, i);
            else if (m_text[i] == ')') close(round, i);
            else if (m_text[i] == '\n') round.clear(); // an address is in one line
        }
    }

    /// Finds the parts of "[text](address)" from its first bracket. `rest` goes to the end of the text.
    bool FindLink(std::string_view rest, size_t& middle, size_t& end) {
        if (m_closing.empty()) MatchBrackets();
        const size_t start = m_text.size() - rest.size(), close = m_closing[start];
        middle = close == std::string_view::npos ? rest.size() : close - start;
        if (middle + 1 >= rest.size() || rest[middle + 1] != '(') return false;
        end = m_closing[start + middle + 1];
        return end != std::string_view::npos && (end -= start, true);
    }

    /// The same with the address, also of "[text][name]" and "[name]" in a file.
    bool FindTarget(std::string_view rest, size_t& middle, size_t& end, std::string& address) {
        if (FindLink(rest, middle, end)) return address = AddressOf(rest.substr(middle + 2, end - middle - 2)), true;
        if (!m_names || middle >= rest.size()) return false;
        std::string_view name = rest.substr(1, middle - 1);
        end = middle;
        if (const size_t close = rest.find(']', middle + 1); close != std::string_view::npos && rest[middle + 1] == '[') {
            if (close > middle + 2) name = rest.substr(middle + 2, close - middle - 2);
            end = close;
        }
        if (name.size() > kLongestName) return false;
        const auto known = m_names->find(Small(name));
        return known != m_names->end() && (address = known->second, true);
    }

    bool TakeLink(std::string_view rest) {
        size_t middle = 0, end = 0;
        std::string address;
        if (m_nested >= kMostNested || !FindTarget(rest, middle, end, address)) return false;
        Close();
        for (MarkSpan& span : SpanReader(rest.substr(1, middle - 1), m_names, m_nested + 1).Read()) {
            span.isBold |= m_style.isBold, span.isItalic |= m_style.isItalic, span.isStruck |= m_style.isStruck;
            span.link = address;
            m_spans.push_back(std::move(span));
        }
        m_at += end + 1;
        return true;
    }

    bool TakePicture(std::string_view rest) {
        size_t middle = 0, end = 0;
        std::string address;
        if (!FindTarget(rest.substr(1), middle, end, address)) return false;
        if (m_names) return AddPicture(rest.substr(2, middle - 1), std::move(address), 0, 0), m_at += end + 2, true;
        ++m_at; // a picture is shown as the link to it
        return TakeLink(rest.substr(1));
    }

    void AddPicture(std::string_view words, std::string address, float width, float height) {
        Close();
        MarkSpan span = m_style;
        span.text = words.empty() ? address.substr(address.find_last_of('/') + 1) : std::string(words);
        std::ranges::replace(span.text, '\n', ' ');
        span.picture = std::move(address), span.width = width, span.height = height;
        m_spans.push_back(std::move(span));
    }

    /// The tags inside of a text that a README uses. The others stay as they are written.
    bool TakeTag(std::string_view rest) {
        if (rest.starts_with("<!--")) {
            const size_t end = m_isOpenComment ? std::string_view::npos : rest.find("-->");
            m_isOpenComment = end == std::string_view::npos; // nothing closes the ones that follow either
            return !m_isOpenComment && (m_at += end + 3, true);
        }
        const std::optional<HtmlTag> tag = TagAt(rest);
        if (!tag) return false;
        const auto is = [&](std::initializer_list<std::string_view> names) { return std::ranges::contains(names, std::string_view(tag->name)); };
        const bool begins = !tag->isEnd;
        if (is({"br"})) m_style.text += '\n';
        else if (is({"img"})) AddPicture(tag->ValueOf("alt"), tag->ValueOf("src"), SizeOf(tag->ValueOf("width")), SizeOf(tag->ValueOf("height")));
        else if (is({"a"})) Close(), m_style.link = begins ? tag->ValueOf("href") : "";
        else if (is({"b", "strong"})) Close(), m_style.isBold = begins;
        else if (is({"i", "em"})) Close(), m_style.isItalic = begins;
        else if (is({"s", "del"})) Close(), m_style.isStruck = begins;
        else if (is({"code", "kbd"})) Close(), m_style.isCode = begins;
        else if (!is({"picture", "source"})) return false;
        m_at += tag->length;
        return true;
    }

    bool TakeLetter(std::string_view rest) {
        const std::optional<HtmlLetter> letter = LetterAt(rest);
        if (!letter) return false;
        m_style.text += letter->text;
        m_at += letter->length;
        return true;
    }

    bool TakeAddress(std::string_view rest) {
        const bool isBetween = rest.front() == '<';
        const std::string_view address = isBetween ? rest.substr(1) : rest;
        if ((!address.starts_with("https://") && !address.starts_with("http://")) || (!isBetween && IsWord(Before()))) return false;
        size_t end = std::min(address.find_first_of(isBetween ? ">\n" : " \t\n<>\"`|"), address.size());
        if (isBetween && (end == address.size() || address[end] != '>')) return false;
        while (!isBetween && end > 0 && std::string_view(".,;:!?*_)'").contains(address[end - 1])) {
            if (address[end - 1] == ')' && address.substr(0, end).contains('(')) break;
            --end;
        }
        Close();
        MarkSpan span = m_style;
        span.text = span.link = address.substr(0, end);
        m_spans.push_back(std::move(span));
        m_at += end + (isBetween ? 2 : 0);
        return true;
    }

    std::string_view m_text;
    const LinkNames* m_names;
    /// How many links this text is inside of.
    int m_nested;
    /// Where the bracket at each place is closed. Empty until the first one.
    std::vector<size_t> m_closing;
    bool m_isOpenComment = false;
    size_t m_at = 0;
    MarkSpan m_style;
    MarkText m_spans;
};

// ─── Lines ──────────────────────────────────────────────────────────────────

struct Marker {
    std::string text;
    /// Column where what belongs to the item begins.
    size_t content = 0;
    std::string_view rest;
};

std::optional<Marker> MarkerOf(std::string_view line) {
    const size_t indent = IndentOf(line);
    const std::string_view text = Trimmed(line);
    size_t length = 0;
    if (!text.empty() && std::string_view("-*+").contains(text.front())) length = 1;
    else {
        while (length < text.size() && length < 9 && std::isdigit(static_cast<unsigned char>(text[length]))) ++length;
        if (!length || length == text.size() || (text[length] != '.' && text[length] != ')')) return {};
        ++length;
    }
    if (length < text.size() && !IsSpace(text[length])) return {};
    const std::string_view rest = Trimmed(text.substr(length));
    return Marker{length == 1 ? "\xe2\x80\xa2" : std::string(text.substr(0, length - 1)) + ".", indent + length + 1, rest};
}

bool IsRule(std::string_view line) {
    const std::string_view text = Trimmed(line);
    return text.size() >= 3 && std::string_view("-*_").contains(text.front()) && std::ranges::all_of(text, [&](char letter) { return letter == text.front() || letter == ' '; }) && std::ranges::count(text, text.front()) >= 3;
}

int HeadingOf(std::string_view line) {
    const std::string_view text = Trimmed(line);
    const size_t level = std::min(text.find_first_not_of('#'), text.size());
    return level >= 1 && level <= 6 && (level == text.size() || IsSpace(text[level])) ? static_cast<int>(level) : 0;
}

/// Length of the fence that begins here, 0 when none does.
size_t FenceOf(std::string_view line) {
    const std::string_view text = Trimmed(line);
    if (!text.starts_with("```") && !text.starts_with("~~~")) return 0;
    const size_t length = std::min(text.find_first_not_of(text.front()), text.size());
    return text.front() == '`' && text.substr(length).contains('`') ? 0 : length;
}

std::vector<std::string_view> CellsOf(std::string_view line) {
    line = Trimmed(line);
    if (line.starts_with('|')) line.remove_prefix(1);
    if (line.ends_with('|') && !line.ends_with("\\|")) line.remove_suffix(1);
    std::vector<std::string_view> cells;
    size_t start = 0;
    bool isCode = false;
    for (size_t i = 0; i <= line.size(); ++i) {
        if (i < line.size() && line[i] == '`') isCode = !isCode;
        if (i < line.size() && (line[i] != '|' || isCode || (i && line[i - 1] == '\\'))) continue;
        cells.push_back(Trimmed(line.substr(start, i - start)));
        start = i + 1;
    }
    return cells;
}

/// The line under the head of a table, such as "|---|:-:|".
bool IsTableLine(std::string_view line) {
    const std::string_view text = Trimmed(line);
    return text.contains('-') && text.contains('|') && std::ranges::all_of(text, [](char letter) { return std::string_view("|-: \t").contains(letter); });
}

/// "[name]: address", with the name in small letters.
std::optional<std::pair<std::string, std::string>> NamedLinkOf(std::string_view line) {
    const std::string_view text = Trimmed(line);
    const size_t middle = text.find("]:");
    if (IndentOf(line) >= kTab || !text.starts_with('[') || text.starts_with("[^") || middle == std::string_view::npos || middle < 2) return {};
    const std::string_view address = AddressOf(text.substr(middle + 2));
    if (address.empty() || address.contains(' ')) return {};
    return std::pair(Small(text.substr(1, middle - 1)), std::string(address));
}

/// The line under a title: 1 for "===", 2 for "---", 0 for any other.
int TitleLineOf(std::string_view line) {
    const std::string_view text = Trimmed(line);
    if (text.size() < 2 || text.find_first_not_of(text.front()) != std::string_view::npos) return 0;
    return text.front() == '=' ? 1 : text.front() == '-' ? 2 : 0;
}

/// Where a tag puts what is inside of it.
MarkBlock::Side SideOf(const HtmlTag& tag, MarkBlock::Side around) {
    const std::string side = Small(tag.ValueOf("align"));
    return side == "center" ? MarkBlock::Side::Middle : side == "right" ? MarkBlock::Side::Right : side == "left" ? MarkBlock::Side::Left : around;
}

/// Tags that begin or end a block.
bool IsOfBlocks(std::string_view name) { return std::ranges::contains(std::initializer_list<std::string_view>{"p", "div", "center", "details", "summary", "hr", "h1", "h2", "h3", "h4", "h5", "h6"}, name); }

// ─── Blocks ─────────────────────────────────────────────────────────────────

class BlockReader {
public:
    explicit BlockReader(std::string_view text, bool isFile = false) : m_isFile(isFile) {
        while (!text.empty()) {
            const size_t end = text.find('\n');
            std::string_view line = text.substr(0, end);
            if (line.ends_with('\r')) line.remove_suffix(1);
            m_lines.push_back(line);
            text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
        }
    }

    MarkFile Read() {
        if (m_isFile) {
            for (const std::string_view line : m_lines)
                if (std::optional<std::pair<std::string, std::string>> link = NamedLinkOf(line)) m_names.insert(std::move(*link));
            TakeFrontMatter();
        }
        while (m_at < m_lines.size()) Step();
        EndText();
        std::vector<int> ends = EndsOfBlocks();
        return {std::move(m_blocks), std::move(m_places), std::move(ends), static_cast<int>(m_lines.size())};
    }

private:
    /// The last line with text before the next block.
    std::vector<int> EndsOfBlocks() const {
        std::vector<int> ends;
        for (size_t i = 0; i < m_places.size(); ++i) {
            int last = (i + 1 < m_places.size() ? m_places[i + 1] : static_cast<int>(m_lines.size())) - 1;
            while (last > m_places[i] && IsBlank(m_lines[static_cast<size_t>(last)])) --last;
            ends.push_back(std::max(last, m_places[i])); // two blocks can be in one line
        }
        return ends;
    }

    /// The line without the marks of its quotes.
    std::string_view Line(size_t index, int& quotes) const {
        std::string_view line = m_lines[index];
        for (quotes = 0; quotes < kMostInside && IndentOf(line) < kTab;) {
            const std::string_view text = Trimmed(line);
            if (!text.starts_with('>')) break;
            line = text.substr(1);
            if (line.starts_with(' ')) line.remove_prefix(1);
            ++quotes;
        }
        return line;
    }

    MarkBlock& Add(MarkBlock::Kind kind) {
        EndText();
        MarkBlock& block = m_blocks.emplace_back();
        m_places.push_back(static_cast<int>(m_at));
        if (!m_tags.empty()) block.side = m_tags.back().side;
        if (!m_details.empty()) block.details = static_cast<int>(m_blocks.size() - 1 - m_details.back());
        block.kind = kind;
        block.depth = static_cast<int>(std::min<size_t>(m_items.size(), kMostInside));
        block.quotes = m_quotes;
        block.marker = std::exchange(m_marker, {});
        block.ticked = std::exchange(m_ticked, -1);
        return block;
    }

    void EndText() {
        if (m_text.empty()) return;
        const std::string text = std::exchange(m_text, {});
        MarkText spans = SpansOf(text);
        if (m_isSummary && !m_details.empty()) return void(m_blocks[m_details.back()].text = std::move(spans));
        const int level = m_tags.empty() ? 0 : m_tags.back().level;
        MarkBlock& block = Add(!m_marker.empty() ? MarkBlock::Kind::Item : level ? MarkBlock::Kind::Heading : MarkBlock::Kind::Paragraph);
        block.level = level;
        block.text = std::move(spans);
        m_places.back() = static_cast<int>(m_textLine);
    }

    MarkText SpansOf(std::string_view text) const { return SpanReader(text, m_isFile ? &m_names : nullptr).Read(); }

    void AddText(std::string_view text) {
        if (m_text.empty()) m_textLine = m_at;
        else m_text += m_breaks ? '\n' : ' ';
        m_breaks = false;
        m_text += text;
    }

    void Step() {
        int quotes = 0;
        std::string_view line = Line(m_at, quotes);
        if (quotes != m_quotes) EndText(), m_quotes = quotes, m_items.clear();
        if (IsBlank(line)) return EndText(), void(++m_at);
        if (m_isFile && TakeHtml(line)) return;
        const size_t indent = IndentOf(line);
        const bool goesOn = !m_text.empty();
        if (const int level = TitleLineOf(line); m_isFile && level && goesOn && m_marker.empty() && indent < kTab) return TakeTitle(level);
        if (!goesOn || HeadingOf(line) || FenceOf(line) || MarkerOf(line))
            while (!m_items.empty() && indent < m_items.back()) EndText(), m_items.pop_back();
        if (m_isFile && !goesOn && NamedLinkOf(line)) return void(++m_at);
        if (m_isFile && !goesOn && m_tags.empty() && !MarkerOf(line) && !Trimmed(line).starts_with('<'))
            if (const size_t least = (m_items.empty() ? 0 : m_items.back()) + kTab; indent >= least) return TakeIndentedCode(least);
        if (const size_t fence = FenceOf(line)) return TakeCode(line, fence);
        if (IsRule(line)) return void(Add(MarkBlock::Kind::Rule)), void(++m_at);
        if (const std::optional<Marker> marker = MarkerOf(line)) return TakeItem(*marker);
        if (const int level = HeadingOf(line)) return TakeHeading(line, level);
        int next = 0;
        if (line.contains('|') && m_at + 1 < m_lines.size() && IsTableLine(Line(m_at + 1, next)) && next == quotes) return TakeTable(line);
        std::string_view text = Trimmed(line);
        if (text.ends_with('\\')) text.remove_suffix(1);
        AddText(text);
        m_breaks = line.ends_with("  ") || line.ends_with('\\');
        ++m_at;
    }

    // ─── What only a file has ────────────────────────────────────────────
    /// The facts that some files have before their text, between two lines of "---".
    void TakeFrontMatter() {
        if (m_lines.size() < 3 || m_lines[0] != "---" || !m_lines[1].contains(':')) return;
        const auto end = std::find(m_lines.begin() + 1, m_lines.end(), "---");
        if (end == m_lines.end()) return;
        MarkBlock& block = Add(MarkBlock::Kind::Code);
        block.language = "yaml";
        block.lines.assign(m_lines.begin() + 1, end);
        block.tokens = Tokenize(LanguageNamed(block.language), block.lines);
        m_at = static_cast<size_t>(end - m_lines.begin()) + 1;
    }

    /// The text until here is a title, because of the line under it.
    void TakeTitle(int level) {
        const std::string text = std::exchange(m_text, {});
        MarkBlock& block = Add(MarkBlock::Kind::Heading);
        block.level = level;
        block.text = SpansOf(text);
        m_places.back() = static_cast<int>(m_textLine);
        ++m_at;
    }

    void TakeIndentedCode(size_t least) {
        MarkBlock& block = Add(MarkBlock::Kind::Code);
        for (; m_at < m_lines.size(); ++m_at) {
            int quotes = 0;
            const std::string_view line = Line(m_at, quotes);
            if (quotes != m_quotes || (!IsBlank(line) && IndentOf(line) < least)) break;
            block.lines.push_back(WithoutTabs(WithoutIndent(line, least)));
        }
        while (IsBlank(block.lines.back())) block.lines.pop_back();
        block.tokens.resize(block.lines.size());
    }

    /// A line with tags that begin or end blocks, or a comment. What is between the tags is text.
    bool TakeHtml(std::string_view line) {
        if (const std::string_view text = Trimmed(line); text.starts_with("<!--") && (!text.contains("-->") || text.ends_with("-->"))) {
            while (m_at < m_lines.size() && !m_lines[m_at].contains("-->")) ++m_at;
            return ++m_at, true;
        }
        if (const std::optional<HtmlTag> tag = TagAt(Trimmed(line)); tag && tag->name == "table" && !tag->isEnd && TakeHtmlTable()) return true;
        bool isCode = false, hasTags = false;
        size_t from = 0;
        const auto addText = [&](size_t to) {
            if (const std::string_view text = Trimmed(line.substr(from, to - from)); !text.empty()) AddText(text);
        };
        for (size_t at = line.find_first_of("<`"); at != std::string_view::npos; at = line.find_first_of("<`", at + 1)) {
            if (line[at] == '`') isCode = !isCode;
            const std::optional<HtmlTag> tag = isCode ? std::nullopt : TagAt(line.substr(at));
            if (!tag || !IsOfBlocks(tag->name)) continue;
            addText(at);
            EndText();
            while (!m_items.empty() && IndentOf(line) < m_items.back()) m_items.pop_back();
            TakeBlockTag(*tag);
            hasTags = true, from = at + tag->length, at = from - 1;
        }
        if (hasTags) addText(line.size()), ++m_at;
        return hasTags;
    }

    /// A table with tags, such as the pictures of a README side by side. False when nothing closes it, which leaves it as text.
    bool TakeHtmlTable() {
        const auto isEnd = [](std::string_view line) { return Small(line).contains("</table>"); };
        const auto last = m_isOpenTable ? m_lines.end() : std::find_if(m_lines.begin() + static_cast<std::ptrdiff_t>(m_at), m_lines.end(), isEnd);
        m_isOpenTable = last == m_lines.end();
        if (m_isOpenTable) return false;
        const size_t end = static_cast<size_t>(last - m_lines.begin());
        std::string all;
        for (size_t i = m_at; i <= end; ++i) {
            int quotes = 0;
            all += std::string(Trimmed(Line(i, quotes))) + " ";
        }
        MarkBlock& block = Add(MarkBlock::Kind::Table);
        block.hasHead = false;
        MarkBlock::Side rowSide = MarkBlock::Side::Left;
        std::string cell;
        bool isInCell = false;
        const auto endCell = [&] {
            if (std::exchange(isInCell, false)) block.rows.back().push_back(SpansOf(Trimmed(cell)));
            cell.clear();
        };
        for (size_t at = 0; at < all.size();) {
            const std::optional<HtmlTag> tag = TagAt(std::string_view(all).substr(at));
            const bool isRow = tag && tag->name == "tr", isHead = tag && tag->name == "th", isCell = isHead || (tag && tag->name == "td");
            if (isRow || isCell || (tag && tag->name == "table")) {
                endCell();
                if (isRow && !tag->isEnd) block.rows.emplace_back(), rowSide = SideOf(*tag, MarkBlock::Side::Left);
                if (isCell && !tag->isEnd) {
                    if (block.rows.empty()) block.rows.emplace_back();
                    if (block.rows.size() == 1 && isHead) block.hasHead = true;
                    if (block.rows.back().size() == block.sides.size()) block.sides.push_back(SideOf(*tag, isHead ? MarkBlock::Side::Middle : rowSide));
                    isInCell = true;
                }
            } else if (tag && (tag->name == "p" || tag->name == "div") && isInCell) {
                if (!Trimmed(cell).empty()) cell += "<br>"; // each one is in a line of its own
            } else {
                cell += tag ? all.substr(at, tag->length) : all.substr(at, 1);
            }
            at += tag ? tag->length : 1;
        }
        endCell();
        std::erase_if(block.rows, [](const std::vector<MarkText>& row) { return row.empty(); });
        return m_at = end + 1, true;
    }

    void TakeBlockTag(const HtmlTag& tag) {
        if (tag.name == "hr") return void(Add(MarkBlock::Kind::Rule));
        if (tag.name == "summary") return void(m_isSummary = !tag.isEnd);
        if (tag.name == "details") {
            if (!tag.isEnd) {
                MarkBlock& block = Add(MarkBlock::Kind::Details);
                block.text.emplace_back().text = "Details";
                block.isOpen = tag.values.contains("open");
                m_details.push_back(m_blocks.size() - 1);
            } else if (!m_details.empty()) {
                m_details.pop_back();
            }
            return void(m_isSummary = false);
        }
        const auto open = std::ranges::find_last(m_tags, tag.name, &OpenTag::name);
        if (tag.isEnd || tag.name == "p") m_tags.erase(open.begin(), m_tags.end()); // a paragraph ends the one before
        if (tag.isEnd || m_tags.size() >= kMostTags) return;
        const MarkBlock::Side around = m_tags.empty() ? MarkBlock::Side::Left : m_tags.back().side;
        m_tags.push_back({tag.name, tag.name == "center" ? MarkBlock::Side::Middle : SideOf(tag, around), tag.name.front() == 'h' ? tag.name.back() - '0' : 0});
    }

    void TakeItem(const Marker& marker) {
        EndText();
        m_items.push_back(marker.content);
        m_marker = marker.text;
        std::string_view rest = marker.rest;
        if (rest.starts_with("[ ] ") || rest.starts_with("[x] ") || rest.starts_with("[X] ")) m_ticked = rest[1] != ' ', rest.remove_prefix(4);
        m_text = rest;
        m_textLine = m_at;
        m_breaks = false;
        if (m_text.empty()) m_text = " ";
        ++m_at;
    }

    void TakeHeading(std::string_view line, int level) {
        std::string_view text = Trimmed(Trimmed(line).substr(static_cast<size_t>(level)));
        while (text.ends_with('#')) text.remove_suffix(1);
        MarkBlock& block = Add(MarkBlock::Kind::Heading);
        block.level = level;
        block.text = SpansOf(Trimmed(text));
        ++m_at;
    }

    void TakeCode(std::string_view line, size_t fence) {
        const size_t indent = IndentOf(line);
        const std::string_view open = Trimmed(line);
        MarkBlock& block = Add(MarkBlock::Kind::Code);
        const std::string_view word = Trimmed(open.substr(fence));
        block.language = word.substr(0, word.find_first_of(" \t{"));
        for (++m_at; m_at < m_lines.size(); ++m_at) {
            int quotes = 0;
            const std::string_view each = m_quotes ? Line(m_at, quotes) : m_lines[m_at];
            const std::string_view text = Trimmed(each);
            if (text.size() >= fence && text.find_first_not_of(open.front()) == std::string_view::npos) {
                ++m_at;
                break;
            }
            block.lines.push_back(WithoutTabs(WithoutIndent(each, indent)));
        }
        block.tokens = Tokenize(LanguageNamed(block.language), block.lines);
    }

    void TakeTable(std::string_view head) {
        MarkBlock& block = Add(MarkBlock::Kind::Table);
        int quotes = 0;
        for (const std::string_view cell : CellsOf(Line(m_at + 1, quotes))) {
            const bool left = cell.starts_with(':'), right = cell.ends_with(':');
            block.sides.push_back(left && right ? MarkBlock::Side::Middle : right ? MarkBlock::Side::Right : MarkBlock::Side::Left);
        }
        const auto add = [&](std::string_view line) {
            std::vector<MarkText>& row = block.rows.emplace_back();
            for (const std::string_view cell : CellsOf(line)) row.push_back(SpansOf(cell));
            if (row.size() > block.sides.size()) row.resize(block.sides.size()); // a short one stays short: filled up, a small file could need all the memory
        };
        add(head);
        for (m_at += 2; m_at < m_lines.size(); ++m_at) {
            const std::string_view line = Line(m_at, quotes);
            if (quotes != m_quotes || !line.contains('|')) break;
            add(line);
        }
    }

    /// A tag that is open around the blocks.
    struct OpenTag {
        std::string name;
        MarkBlock::Side side = MarkBlock::Side::Left;
        /// Of a title, 0 for the others.
        int level = 0;
    };

    bool m_isFile;
    LinkNames m_names;
    std::vector<OpenTag> m_tags;
    /// Numbers of the <details> that are open, from the outer one.
    std::vector<size_t> m_details;
    /// The text is the one that a <details> shows while it is closed.
    bool m_isSummary = false;

    std::vector<std::string_view> m_lines;
    /// Nothing closes a table with tags from here on.
    bool m_isOpenTable = false;
    std::vector<MarkBlock> m_blocks;
    /// Line where each block begins, and where the text that is being read does.
    std::vector<int> m_places;
    size_t m_textLine = 0;
    size_t m_at = 0;
    int m_quotes = 0;
    /// Column of what is inside each open item, from the outer one.
    std::vector<size_t> m_items;
    std::string m_marker;
    int m_ticked = -1;
    std::string m_text;
    bool m_breaks = false;
};

} // namespace

std::vector<MarkBlock> ReadMarkdown(std::string_view text) { return BlockReader(text).Read().blocks; }
MarkFile ReadMarkdownFile(std::string_view text) { return BlockReader(text, true).Read(); }

const Language& LanguageNamed(std::string_view name) {
    // Names that are not the ending of a file.
    constexpr std::pair<std::string_view, std::string_view> kEndings[] = {{"python", "py"}, {"c++", "cpp"}, {"javascript", "js"}, {"typescript", "ts"}, {"rust", "rs"}, {"csharp", "cs"}, {"c#", "cs"}, {"java", "cs"},
        {"shell", "sh"}, {"console", "sh"}, {"powershell", "ps1"}, {"pwsh", "ps1"}, {"golang", "go"}, {"glsl", "hlsl"}, {"ini", "toml"}};
    const std::string plain = Small(name);
    const auto known = std::ranges::find(kEndings, std::string_view(plain), &std::pair<std::string_view, std::string_view>::first);
    return LanguageOf("a." + (known == std::end(kEndings) ? plain : std::string(known->second)));
}

} // namespace next
