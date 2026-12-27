#include "platform/ico.h"
#include <utility>
#include <windows.h>

namespace next {
namespace {

constexpr int kChannels = 4;
constexpr int kLargest = 256;
constexpr WORD kBits = 32;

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

} // namespace next
