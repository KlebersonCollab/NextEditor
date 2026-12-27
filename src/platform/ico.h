#pragma once
#include <filesystem>
#include <vector>

namespace next {

/// Rows of RGBA without space between them. Empty when there is no picture.
struct Pixels {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> rgba;
};

bool IsIco(const std::filesystem::path& file);
/// The largest image of an .ico file, as Windows shows it.
Pixels ReadIco(const std::filesystem::path& file);

} // namespace next
