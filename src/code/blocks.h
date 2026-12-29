#pragma once
#include <string>
#include <vector>

namespace next {

/// How many guides stand at the left of a line, one for each step of `indent`. An empty line has the ones of the lines around it.
int GuidesOf(const std::vector<std::string>& lines, int line, int indent);

/// One guide, and the lines that it goes along. `step` counts from 0 at the left, -1 for none.
struct Guide {
    int step = -1;
    int first = 0;
    int last = -1;
};

/// The guide of the block that a line is in, opens or closes.
Guide GuideAround(const std::vector<std::string>& lines, int line, int indent);

} // namespace next
