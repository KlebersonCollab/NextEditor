#pragma once
#include <filesystem>
#include <string>

namespace next {

/// All of a file, empty when it cannot be read.
std::string ReadFile(const std::filesystem::path& file);
/// Writes the file whole or not at all: a crash in the middle leaves the old one. Makes its folder when it is missing.
/// Returns what went wrong, empty when nothing did.
std::string WriteWhole(const std::filesystem::path& file, const std::string& text);
/// Path as text in UTF-8, with /.
std::string PathText(const std::filesystem::path& path);
std::filesystem::path PathFrom(const std::string& text);

} // namespace next
