#include "platform/ico.h"
#include "platform/files.h"
#include <algorithm>
#include <cstdint>
#include <memory>
#include <stb_image.h>
#include <stb_image_resize2.h>
#include <stb_image_write.h>
#include <windows.h>

namespace next {
namespace {

constexpr int kChannels = 4;
constexpr int kLargest = 256;
/// Of the title of a window, the bar of tasks and the folders, at the scales of the screen.
constexpr int kSizes[] = {16, 24, 32, 48, 64, 128, kLargest};
constexpr std::uint16_t kIcon = 1;
constexpr std::uint16_t kBits = 32;

template <typename T>
void Add(std::string& bytes, const T& value) { bytes.append(reinterpret_cast<const char*>(&value), sizeof value); }

/// The picture in the middle of a square, as a PNG. Windows takes PNG in an .ico since Vista.
std::string SquarePng(const stbi_uc* pixels, int width, int height, int side) {
    const int longest = std::max(width, height);
    const int smallWidth = std::max(1, width * side / longest), smallHeight = std::max(1, height * side / longest);
    std::vector<unsigned char> square(static_cast<size_t>(side) * side * kChannels);
    unsigned char* first = square.data() + (static_cast<size_t>((side - smallHeight) / 2) * side + (side - smallWidth) / 2) * kChannels;
    stbir_resize_uint8_srgb(pixels, width, height, 0, first, smallWidth, smallHeight, side * kChannels, STBIR_RGBA);
    std::string png;
    stbi_write_png_to_func([](void* to, void* bytes, int size) { static_cast<std::string*>(to)->append(static_cast<const char*>(bytes), size); }, &png, side, side, kChannels, square.data(), 0);
    return png;
}

} // namespace

bool IsIco(const std::filesystem::path& file) { return _wcsicmp(file.extension().c_str(), L".ico") == 0; }

Pixels ReadIco(const std::filesystem::path& file) {
    Pixels pixels;
    const auto icon = static_cast<HICON>(LoadImageW(nullptr, file.c_str(), IMAGE_ICON, kLargest, kLargest, LR_LOADFROMFILE));
    if (!icon) return pixels;
    ICONINFO parts{};
    BITMAP color{};
    if (GetIconInfo(icon, &parts) && parts.hbmColor && GetObjectW(parts.hbmColor, sizeof color, &color)) {
        pixels.width = color.bmWidth, pixels.height = color.bmHeight;
        pixels.rgba.resize(static_cast<size_t>(pixels.width) * pixels.height * kChannels);
        BITMAPINFO rows{};
        rows.bmiHeader = {sizeof(BITMAPINFOHEADER), pixels.width, -pixels.height, 1, kBits, BI_RGB, 0, 0, 0, 0, 0};
        const HDC screen = GetDC(nullptr);
        if (!GetDIBits(screen, parts.hbmColor, 0, static_cast<UINT>(pixels.height), pixels.rgba.data(), &rows, DIB_RGB_COLORS)) pixels = {};
        ReleaseDC(nullptr, screen);
        for (size_t i = 0; i < pixels.rgba.size(); i += kChannels) std::swap(pixels.rgba[i], pixels.rgba[i + 2]);
    }
    if (parts.hbmColor) DeleteObject(parts.hbmColor);
    if (parts.hbmMask) DeleteObject(parts.hbmMask);
    DestroyIcon(icon);
    return pixels;
}

/// @ref Microsoft "ICO file format", ICONDIR and ICONDIRENTRY
std::string MakeIco(const std::filesystem::path& picture) {
    const std::string bytes = ReadFile(picture);
    int width = 0, height = 0;
    const std::unique_ptr<stbi_uc, void (*)(void*)> pixels(stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()), static_cast<int>(bytes.size()), &width, &height, nullptr, kChannels), stbi_image_free);
    if (!pixels) return "";
    constexpr size_t kHeader = 6, kEntry = 16;
    std::string file, images;
    Add(file, std::uint16_t{0}), Add(file, kIcon), Add(file, static_cast<std::uint16_t>(std::size(kSizes)));
    for (const int side : kSizes) {
        const std::string png = SquarePng(pixels.get(), width, height, side);
        const auto shown = static_cast<std::uint8_t>(side == kLargest ? 0 : side); // 0 is 256
        Add(file, shown), Add(file, shown), Add(file, std::uint16_t{0}); // no table of colors
        Add(file, std::uint16_t{1}), Add(file, kBits);
        Add(file, static_cast<std::uint32_t>(png.size())), Add(file, static_cast<std::uint32_t>(kHeader + kEntry * std::size(kSizes) + images.size()));
        images += png;
    }
    return file + images;
}

} // namespace next
