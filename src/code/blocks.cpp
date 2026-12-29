#include "code/blocks.h"
#include <algorithm>

namespace next {
namespace {

/// Empty lines are looked past up to here, so that many of them cost nothing.
constexpr int kFarthest = 500;

/// Spaces before the text of a line, -1 for one that has no text.
int IndentOf(const std::string& line) {
    const size_t text = line.find_first_not_of(' ');
    return text == std::string::npos ? -1 : static_cast<int>(text);
}

/// The indent of the first line with text from `line` on in a direction, -1 when none is near.
int IndentBeside(const std::vector<std::string>& lines, int line, int direction) {
    for (int left = kFarthest; left > 0 && line >= 0 && line < static_cast<int>(lines.size()); --left, line += direction)
        if (const int indent = IndentOf(lines[static_cast<size_t>(line)]); indent >= 0) return indent;
    return -1;
}

} // namespace

int GuidesOf(const std::vector<std::string>& lines, int line, int indent) {
    if (line < 0 || line >= static_cast<int>(lines.size())) return 0;
    const auto steps = [&](int spaces) { return (spaces + indent - 1) / indent; };
    if (const int own = IndentOf(lines[static_cast<size_t>(line)]); own >= 0) return steps(own);
    const int above = IndentBeside(lines, line, -1), below = IndentBeside(lines, line, 1);
    if (above < 0 || below < 0) return 0;
    return above == below ? steps(below) : 1 + std::min(above, below) / indent; // it is still inside of the block that begins or ends there
}

Guide GuideAround(const std::vector<std::string>& lines, int line, int indent) {
    const int own = GuidesOf(lines, line, indent);
    const bool opens = GuidesOf(lines, line + 1, indent) > own, closes = !opens && GuidesOf(lines, line - 1, indent) > own;
    Guide guide{opens || closes ? own : own - 1, line + opens - closes, line + opens - closes};
    if (guide.step < 0) return {};
    const auto isInside = [&](int at) {
        if (at < 0 || at >= static_cast<int>(lines.size())) return false;
        const int spaces = IndentOf(lines[static_cast<size_t>(at)]);
        return spaces < 0 || spaces > guide.step * indent;
    };
    while (isInside(guide.first - 1)) --guide.first;
    while (isInside(guide.last + 1)) ++guide.last;
    return guide;
}

} // namespace next
