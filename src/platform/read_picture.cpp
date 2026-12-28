#include <windows.h>

#include <initguid.h>

#include "platform/read_picture.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <d2d1_3.h>
#include <format>
#include <new>
#include <objidl.h>
#include <optional>
#include <string_view>
#include <wincodec.h>
#include <wrl/client.h>

namespace next {
namespace {

using Microsoft::WRL::ComPtr;

constexpr int kChannels = 4;
/// With 4 bytes for each one, and a third more on the card for the smaller copies.
constexpr uint64_t kMostPixels = 100'000'000;
/// The longest side that Direct3D 11 takes.
constexpr UINT kLongestSide = 16384;
/// A drawing gets at least so many pixels, so that it stays sharp when it is made larger.
constexpr float kDrawingSide = 2048;
constexpr float kLongestDrawing = 4096;
/// The size of a drawing that does not say its own.
constexpr float kUsualDrawing = 512;

struct ComTurn {
    ComTurn() : isOpen(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {}
    ~ComTurn() {
        if (isOpen) CoUninitialize();
    }
    ComTurn(const ComTurn&) = delete;
    ComTurn& operator=(const ComTurn&) = delete;
    bool isOpen;
};

PictureRead Problem(std::string problem, std::string detail) {
    PictureRead read;
    read.problem = std::move(problem), read.detail = std::move(detail);
    return read;
}

PictureRead Damaged() { return Problem("This picture is damaged", "A part of the file is missing or broken"); }

/// All the pixels as RGBA. False when a part of the file is missing.
bool TakePixels(IWICImagingFactory* factory, IWICBitmapSource* source, PictureRead& read) {
    ComPtr<IWICFormatConverter> converter;
    UINT width = 0, height = 0;
    if (FAILED(factory->CreateFormatConverter(&converter)) || FAILED(converter->Initialize(source, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(converter->GetSize(&width, &height)))
        return false;
    Pixels& pixels = read.pixels;
    pixels.width = static_cast<int>(width), pixels.height = static_cast<int>(height);
    pixels.rgba.resize(size_t{width} * height * kChannels);
    if (FAILED(converter->CopyPixels(nullptr, width * kChannels, static_cast<UINT>(pixels.rgba.size()), pixels.rgba.data()))) return false;
    for (size_t i = kChannels - 1; i < pixels.rgba.size() && !read.isTransparent; i += kChannels) read.isTransparent = pixels.rgba[i] != 255;
    return true;
}

// ─── Drawings ───────────────────────────────────────────────────────────────

/// The first tag of an .svg, empty when the text is not one.
std::string_view RootOf(std::string_view text) {
    if (text.substr(0, 1024).contains('\0')) return {};
    const size_t start = text.find("<svg");
    return start == std::string_view::npos ? std::string_view() : text.substr(start, text.find('>', start) - start);
}

std::string_view AttributeOf(std::string_view tag, std::string_view name) {
    for (size_t at = tag.find(name); at != std::string_view::npos; at = tag.find(name, at + 1)) {
        const size_t mark = at + name.size();
        if (at == 0 || !std::string_view(" \t\r\n").contains(tag[at - 1]) || mark + 1 >= tag.size() || tag[mark] != '=') continue;
        const size_t end = tag.find(tag[mark + 1], mark + 2);
        if (end != std::string_view::npos) return tag.substr(mark + 2, end - mark - 2);
    }
    return {};
}

/// A length in pixels, 0 for one that depends on what is around the drawing.
float LengthOf(std::string_view text) {
    constexpr std::pair<std::string_view, float> kUnits[] = {{"", 1.0f}, {"px", 1.0f}, {"in", 96.0f}, {"cm", 96 / 2.54f}, {"mm", 96 / 25.4f}, {"pt", 96 / 72.0f}, {"pc", 16.0f}};
    const std::string copy(text);
    char* end = nullptr;
    const float number = std::strtof(copy.c_str(), &end);
    std::string_view unit(end);
    while (unit.ends_with(' ')) unit.remove_suffix(1);
    const auto* known = std::ranges::find(kUnits, unit, &std::pair<std::string_view, float>::first);
    return known == std::end(kUnits) || !std::isfinite(number) ? 0 : std::max(number, 0.0f) * known->second;
}

D2D1_SIZE_F SizeOf(std::string_view root) {
    D2D1_SIZE_F size{LengthOf(AttributeOf(root, "width")), LengthOf(AttributeOf(root, "height"))}, box{};
    std::string numbers(AttributeOf(root, "viewBox"));
    std::ranges::replace(numbers, ',', ' ');
    char* at = numbers.data();
    std::strtof(at, &at), std::strtof(at, &at);
    box.width = std::strtof(at, &at), box.height = std::strtof(at, &at);
    if (!(box.width > 0 && box.height > 0) || !std::isfinite(box.width) || !std::isfinite(box.height)) box = {kUsualDrawing, kUsualDrawing};
    if (size.width > 0 && size.height <= 0) size.height = size.width * box.height / box.width;
    else if (size.height > 0 && size.width <= 0) size.width = size.height * box.width / box.height;
    else if (size.width <= 0) size = box;
    return size;
}

/// Without the lines before the drawing: Windows refuses a text with a DOCTYPE, which many programs write.
std::string_view WithoutStart(std::string_view text) { return text.substr(text.find("<svg")); }

/// How many tags are inside of each other. Windows would go as deep, until the thread has no room.
int DepthOf(std::string_view text) {
    int depth = 0, deepest = 0;
    for (size_t at = text.find('<'); at != std::string_view::npos && at + 1 < text.size(); at = text.find('<', at + 1)) {
        if (text.substr(at).starts_with("<!--")) {
            at = std::min(text.find("-->", at), text.size() - 1);
        } else if (text[at + 1] == '/') {
            --depth;
        } else if (text[at + 1] != '!' && text[at + 1] != '?') {
            const size_t end = text.find('>', at);
            if (end != std::string_view::npos && text[end - 1] != '/') deepest = std::max(deepest, ++depth);
        }
    }
    return deepest;
}

/// What Windows leaves out of a drawing without a word.
std::string MissingIn(std::string_view text) {
    constexpr std::pair<std::string_view, std::string_view> kLeftOut[] = {{"<text", "text"}, {"<style", "styles"}, {"<filter", "filters"}, {"<mask", "masks"}, {"<foreignObject", "HTML"}};
    std::string missing;
    for (const auto& [tag, name] : kLeftOut)
        if (text.contains(tag)) missing += (missing.empty() ? "Shown without its " : ", ") + std::string(name);
    return missing;
}

PictureRead ReadDrawing(IWICImagingFactory* factory, std::string_view text, std::string_view root) {
    constexpr int kDeepest = 200;
    const D2D1_SIZE_F own = SizeOf(root);
    const float longest = std::max(own.width, own.height), scale = std::clamp(kDrawingSide / longest, 1.0f, std::max(kLongestDrawing / longest, 1e-6f));
    const UINT width = static_cast<UINT>(std::max(std::ceil(own.width * scale), 1.0f)), height = static_cast<UINT>(std::max(std::ceil(own.height * scale), 1.0f));
    if (DepthOf(text) > kDeepest) return Problem("This drawing cannot be shown", std::format("It has more than {} parts inside of each other", kDeepest));
    PictureRead read;
    read.width = std::max(static_cast<int>(std::lround(own.width)), 1), read.height = std::max(static_cast<int>(std::lround(own.height)), 1);
    read.isDrawing = true, read.note = MissingIn(text);

    const std::string_view drawing = WithoutStart(text);
    ComPtr<ID2D1Factory> drawer;
    ComPtr<IWICBitmap> page;
    ComPtr<ID2D1RenderTarget> target;
    ComPtr<ID2D1DeviceContext5> context;
    ComPtr<IWICStream> stream;
    ComPtr<ID2D1SvgDocument> document;
    const D2D1_RENDER_TARGET_PROPERTIES properties{D2D1_RENDER_TARGET_TYPE_SOFTWARE, {DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_UNKNOWN}, 96, 96, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT};
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(&drawer))) || FAILED(factory->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &page)) ||
        FAILED(drawer->CreateWicBitmapRenderTarget(page.Get(), properties, &target)) || FAILED(target.As(&context)))
        return Problem("This drawing cannot be shown", "This version of Windows does not draw SVG");
    if (FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(const_cast<char*>(drawing.data())), static_cast<DWORD>(drawing.size()))) ||
        FAILED(context->CreateSvgDocument(stream.Get(), own, &document)))
        return Problem("This drawing is damaged", "Something in the text of the file is not right");
    context->BeginDraw();
    context->Clear(D2D1_COLOR_F{0, 0, 0, 0});
    context->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
    context->DrawSvgDocument(document.Get());
    if (FAILED(context->EndDraw()) || !TakePixels(factory, page.Get(), read)) return Problem("This drawing cannot be shown", "Windows could not draw it");
    return read;
}

// ─── Pictures ───────────────────────────────────────────────────────────────

uint32_t NumberAt(std::string_view bytes, size_t at, bool startsLarge) {
    uint32_t number = 0;
    for (size_t i = 0; i < 4; ++i) number = number << 8 | static_cast<unsigned char>(bytes[at + (startsLarge ? i : 3 - i)]);
    return number;
}

/// The end of the file is missing. Windows reads such a file without a word and leaves the rest black.
bool IsCut(std::string_view bytes) {
    constexpr std::string_view kPng = "\x89PNG\r\n\x1a\n", kJpeg = "\xff\xd8\xff", kJpegEnd = "\xff\xd9";
    if (bytes.starts_with(kJpeg)) return bytes.rfind(kJpegEnd) == std::string_view::npos;
    if (bytes.starts_with("RIFF")) return bytes.size() < 12 || uint64_t{NumberAt(bytes, 4, false)} + 8 > bytes.size();
    if (!bytes.starts_with(kPng)) return false;
    // Each part is its length, four letters, the content and a sum of four bytes. The last one is IEND.
    for (uint64_t at = kPng.size(); at + 12 <= bytes.size(); at += uint64_t{NumberAt(bytes, at, true)} + 12)
        if (bytes.substr(at + 4, 4) == "IEND") return false;
    return true;
}

/// An icon has the same picture in many sizes, and the largest one with the most colors is the one to see. The others show
/// their first picture.
UINT BestFrame(IWICBitmapDecoder* decoder) {
    UINT count = 0, best = 0;
    GUID kind{};
    if (FAILED(decoder->GetContainerFormat(&kind)) || kind != GUID_ContainerFormatIco || FAILED(decoder->GetFrameCount(&count))) return 0;
    uint64_t most = 0;
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IWICBitmapFrameDecode> frame;
        UINT width = 0, height = 0;
        if (SUCCEEDED(decoder->GetFrame(i, &frame)) && SUCCEEDED(frame->GetSize(&width, &height)) && uint64_t{width} * height > most) most = uint64_t{width} * height, best = i;
    }
    return best;
}

/// How a camera was held, as the file says it.
WICBitmapTransformOptions TurnOf(IWICBitmapFrameDecode* frame) {
    ComPtr<IWICMetadataQueryReader> metadata;
    PROPVARIANT value;
    PropVariantInit(&value);
    if (FAILED(frame->GetMetadataQueryReader(&metadata)) || FAILED(metadata->GetMetadataByName(L"System.Photo.Orientation", &value)) || value.vt != VT_UI2) return PropVariantClear(&value), WICBitmapTransformRotate0;
    switch (value.uiVal) {
    case 2: return WICBitmapTransformFlipHorizontal;
    case 3: return WICBitmapTransformRotate180;
    case 4: return WICBitmapTransformFlipVertical;
    case 5: return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal);
    case 6: return WICBitmapTransformRotate90;
    case 7: return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal);
    case 8: return WICBitmapTransformRotate270;
    default: return WICBitmapTransformRotate0;
    }
}

PictureRead ReadFrame(IWICImagingFactory* factory, IWICBitmapFrameDecode* frame) {
    UINT width = 0, height = 0;
    if (FAILED(frame->GetSize(&width, &height)) || !width || !height) return Damaged();
    if (uint64_t{width} * height > kMostPixels)
        return Problem("This picture is too large to show", std::format("It has {} x {} pixels, which is {} million. Up to {} million are shown", width, height, uint64_t{width} * height / 1'000'000, kMostPixels / 1'000'000));
    ComPtr<IWICBitmapSource> source = frame;
    if (const UINT longest = std::max(width, height); longest > kLongestSide) {
        ComPtr<IWICBitmapScaler> scaler;
        const auto shorter = [&](UINT side) { return std::max(static_cast<UINT>(uint64_t{side} * kLongestSide / longest), 1u); };
        if (FAILED(factory->CreateBitmapScaler(&scaler)) || FAILED(scaler->Initialize(source.Get(), shorter(width), shorter(height), WICBitmapInterpolationModeFant))) return Damaged();
        source = scaler;
    }
    if (const WICBitmapTransformOptions turn = TurnOf(frame); turn != WICBitmapTransformRotate0) {
        ComPtr<IWICBitmap> whole; // it is read by columns, and the file only gives rows
        ComPtr<IWICBitmapFlipRotator> turner;
        if (FAILED(factory->CreateBitmapFromSource(source.Get(), WICBitmapCacheOnLoad, &whole)) || FAILED(factory->CreateBitmapFlipRotator(&turner)) || FAILED(turner->Initialize(whole.Get(), turn))) return Damaged();
        source = turner;
        if (turn & WICBitmapTransformRotate90) std::swap(width, height);
    }
    PictureRead read;
    read.width = static_cast<int>(width), read.height = static_cast<int>(height);
    return TakePixels(factory, source.Get(), read) ? std::move(read) : Damaged();
}

PictureRead Read(const std::vector<unsigned char>& file) {
    const std::string_view bytes(reinterpret_cast<const char*>(file.data()), file.size());
    if (file.empty()) return Problem("This file is empty", "There is no picture in it");
    const ComTurn com;
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) return Problem("This picture cannot be shown", "Windows does not give its reader of pictures");
    if (const std::string_view root = RootOf(bytes); !root.empty()) return ReadDrawing(factory.Get(), bytes, root);
    if (IsCut(bytes)) return Problem("This picture is not complete", "The end of the file is missing");
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(file.data()), static_cast<DWORD>(file.size())))) return Damaged();
    if (const HRESULT opened = factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder); FAILED(opened)) {
        if (opened != WINCODEC_ERR_COMPONENTNOTFOUND && opened != WINCODEC_ERR_UNKNOWNIMAGEFORMAT) return Damaged();
        if (bytes.starts_with("RIFF") && bytes.substr(8, 4) == "WEBP") return Problem("Windows cannot read WebP here", "It needs the WebP Image Extensions of the Microsoft Store");
        constexpr std::string_view kStarts[] = {"\x89PNG", "\xff\xd8\xff", "GIF8", "II*", "MM"};
        if (std::ranges::any_of(kStarts, [&](std::string_view start) { return bytes.starts_with(start); })) return Damaged();
        return Problem("This file is not a picture", "Its name says that it is one, but its content is something else");
    }
    ComPtr<IWICBitmapFrameDecode> frame;
    return SUCCEEDED(decoder->GetFrame(BestFrame(decoder.Get()), &frame)) ? ReadFrame(factory.Get(), frame.Get()) : Damaged();
}

} // namespace

PictureRead ReadPicture(const std::vector<unsigned char>& file) {
    try {
        return Read(file);
    } catch (const std::bad_alloc&) {
        return Problem("This picture is too large to show", "There is not enough free memory for it");
    }
}

} // namespace next
