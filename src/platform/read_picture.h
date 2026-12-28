#pragma once
#include "platform/ico.h"
#include <string>
#include <vector>

namespace next {

/// A picture as its file has it.
struct PictureRead {
    /// Its own size. The pixels are fewer when a side is longer than a card can hold, and more for a drawing.
    int width = 0;
    int height = 0;
    Pixels pixels;
    bool isTransparent = false;
    /// It is made of lines and not of pixels, as an .svg is.
    bool isDrawing = false;
    /// What is missing in what is shown, empty for nothing.
    std::string note;
    /// Why there is no picture, and more about it. Empty when there is one.
    std::string problem;
    std::string detail;
};

/// Reads the bytes of a file with what Windows knows: PNG, JPEG, GIF, BMP, ICO, TIFF, WebP and SVG. What is in the bytes
/// decides, and not the name. It takes long for a large one, so it is for another thread than the one of the window.
PictureRead ReadPicture(const std::vector<unsigned char>& file);

} // namespace next
