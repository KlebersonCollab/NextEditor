#pragma once
#include "code/syntax.h"
#include <string>
#include <string_view>
#include <vector>

namespace next {

/// A stretch of text that is all in the same style.
struct MarkSpan {
    bool operator==(const MarkSpan&) const = default;

    std::string text;
    bool isBold = false;
    bool isItalic = false;
    bool isCode = false;
    bool isStruck = false;
    /// Address or file, empty for plain text.
    std::string link;
    /// Address or file of a picture, whose words are the text. Only in a file: an answer shows a picture as a link.
    std::string picture;
    /// Size that the author wants for the picture, 0 for its own. Up to 1 it is a part of the room, above it pixels.
    float width = 0;
    float height = 0;
};
/// Text of one place. A "\n" inside a span is a line that the author broke.
using MarkText = std::vector<MarkSpan>;

/// A part of an answer that stands by itself, in the order of the text.
struct MarkBlock {
    bool operator==(const MarkBlock&) const = default;

    enum class Kind { Paragraph, Heading, Item, Code, Table, Rule, Details };
    enum class Side { Left, Middle, Right };
    Kind kind = Kind::Paragraph;
    /// Of a heading, from 1.
    int level = 0;
    /// How many lists and how many quotes it is inside of.
    int depth = 0;
    int quotes = 0;
    /// "1." or a bullet, for the first block of an item. Empty for the ones that follow in the same item.
    std::string marker;
    /// An item with a box to tick: -1 is one without it.
    int ticked = -1;
    MarkText text;
    /// Of a code block: the word after the fence, the lines and their colours.
    std::string language;
    std::vector<std::string> lines;
    std::vector<std::vector<Token>> tokens;
    /// Of a table, with one side for each column. A row may have fewer cells than that.
    std::vector<std::vector<MarkText>> rows;
    std::vector<Side> sides;
    /// The first row is its head.
    bool hasHead = true;
    /// Where a file puts its text or its pictures.
    Side side = Side::Left;
    /// How many blocks before this one the <details> is that hides it, 0 for none.
    int details = 0;
    /// Of a <details>: it shows what is inside from the start.
    bool isOpen = false;
};

/// A file of Markdown with its places.
struct MarkFile {
    std::vector<MarkBlock> blocks;
    /// Lines where each block begins and ends, from 0.
    std::vector<int> lines;
    std::vector<int> ends;
    /// How many lines the file has.
    int count = 0;
};

/// Reads Markdown as Claude writes it: GitHub's kind, without raw HTML. A text that is still being written is read as far
/// as it goes, so an open fence is a code block already.
std::vector<MarkBlock> ReadMarkdown(std::string_view text);
/// The same for a file, which also has pictures, links by name, titles with a line under them and the little HTML of a README. Any
/// thread can call it.
MarkFile ReadMarkdownFile(std::string_view text);
/// The language of a fence, such as "cpp", as the code editor knows it.
const Language& LanguageNamed(std::string_view name);

} // namespace next
