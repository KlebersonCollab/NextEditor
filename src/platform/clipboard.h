#pragma once
#include <filesystem>
#include <vector>

namespace next {

/// Files that were copied in the Explorer of Windows.
std::vector<std::filesystem::path> ClipboardFiles();
/// A picture that was copied, as the bytes of a PNG or BMP file. Empty when there is none.
std::vector<unsigned char> ClipboardPicture();

} // namespace next
