#pragma once
#include <filesystem>
#include <string>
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
/// An .ico file with every size that Windows asks for, made from another picture. One that is not square gets empty sides.
/// Empty when the picture cannot be read.
std::string MakeIco(const std::filesystem::path& picture);

} // namespace next
