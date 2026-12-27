#pragma once
#include <map>
#include <string>
#include <string_view>

namespace next {

/// Files of a .zip, by their path inside it. Unpacks in memory and writes nothing to disk.
/// Empty, with the reason in `problem`, when the file is damaged or too large.
std::map<std::string, std::string> ReadZip(std::string_view bytes, std::string& problem);

} // namespace next
