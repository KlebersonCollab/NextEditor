#pragma once
#include "agent/diff.h"
#include "agent/markdown.h"
#include "agent/text_page.h"
#include <array>
#include <functional>
#include <string>
#include <vector>

namespace next {

struct Picture;

/// How the blocks look. The values are the ones of a conversation.
struct MarkLook {
    float text = metric::kText;
    std::array<float, 6> headings = {18, 16, 14, 13, 13, 13};
    float between = 8;
    float betweenItems = 4;
    float beforeHeading = 12;
    float listIndent = 20;
    float quoteIndent = 12;
    /// A line under the titles of the first two levels.
    bool hasTitleLines = false;
    /// The mark of a quote goes on between two of its blocks.
    bool joinsQuotes = false;
    /// The picture of an address, null for one that cannot be shown, whose words stand in its place. Empty without pictures.
    std::function<const Picture*(const std::string& address)> picture;
};

/// What is kept of a block between two frames.
struct MarkState {
    /// Of a <details>. A click changes it.
    bool isOpen = false;
    /// Of a table without pictures: its columns and the heights of its rows, measured for this width and this size of text, so that
    /// a long one is not measured again in each frame.
    std::vector<float> columns;
    std::vector<float> heights;
    float width = 0;
    float size = 0;
};

/// The space between a block and the one over it, 0 for the first one.
float SpaceAbove(const MarkLook& look, const MarkBlock* before, const MarkBlock& block);
/// Where the first line of code is in its box.
inline constexpr float kCodePadding = 8;
/// Draws one block with the space above it, wrapped at `width`. `before` is the block over it, null for the first one. Without a
/// `state`, everything is measured in each frame. Returns the link that was pressed, empty almost always.
std::string DrawMarkBlock(TextPage& page, const MarkLook& look, const MarkBlock* before, const MarkBlock& block, float width, MarkState* state = nullptr);
/// Draws an answer, wrapped at `width`. Returns the link that was pressed, empty almost always.
std::string DrawMarkdown(TextPage& page, const std::vector<MarkBlock>& blocks, float width);

/// Lines of code or of a terminal in a box that scrolls sideways.
struct CodeBox {
    const std::vector<std::string>* lines = nullptr;
    /// Colours of the lines. Null leaves them in one colour.
    const std::vector<std::vector<Token>>* tokens = nullptr;
    /// Number of the first line, 0 for none.
    int number = 0;
    /// Only so many, 0 for all.
    size_t shown = 0;
    bool hasEdge = true;
};
void DrawCode(TextPage& page, const char* id, const CodeBox& box, float width);
/// The lines of a change, with their numbers, over green and red.
void DrawDiff(TextPage& page, const char* id, const std::vector<DiffLine>& lines, const Language& language, size_t shown, float width);
/// Button in the corner of a box that is seen while the mouse is over it, and copies its text.
void CopyCorner(const char* id, ImVec2 from, ImVec2 to, const std::string& text);

} // namespace next
