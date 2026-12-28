#pragma once
#include "terminal/terminal_screen.h"
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace next {

/// Letters of a terminal, from the first one to the one after the last. A long line goes over more than one row.
struct TerminalRange {
    TerminalPlace from;
    TerminalPlace to;
};

struct TerminalLink {
    TerminalRange range;
    /// An address of the web, or the whole path of a file with ":12" when its line is known.
    std::string target;
};

/// The address or the file under the mouse, as compilers, Python and git write them: "a.cpp:12:5", "a.cpp(12,5)" and
/// 'File "a.py", line 12'. A file has to exist, and `folder` is where a short path begins. No path of the network is looked
/// at: that would send the login of the person to a computer that a program named.
std::optional<TerminalLink> LinkAt(const TerminalScreen& screen, TerminalPlace at, const std::filesystem::path& folder);
/// Every place of the text, from the oldest. Large and small letters are the same.
std::vector<TerminalRange> FindText(const TerminalScreen& screen, std::string_view text);

} // namespace next
