#include <windows.h>

#include "ui/emoji_font.h"
#include "ui/theme.h"
#include <algorithm>
#include <cmath>
#include <dwrite_2.h>
#include <filesystem>
#include <imgui_internal.h>
#include <optional>
#include <vector>
#include <wrl/client.h>

namespace next {
namespace {

using Microsoft::WRL::ComPtr;

constexpr size_t kChannels = 4;
/// Stands for the index of a letter that only joins or changes others and has no picture. No font has so many.
constexpr int kUnseen = 0x10000;

EmojiCount g_count;

/// The two forms of a sign, the joiner of a family, the tones of a skin, and the letters of the flags of regions.
bool IsUnseen(ImWchar letter) {
    return letter == 0x200D || letter == 0xFE0E || letter == 0xFE0F || (letter >= 0x1F3FB && letter <= 0x1F3FF) || (letter >= 0xE0020 && letter < 0xE0080);
}
/// Where Unicode has emoji and the signs beside them. A letter of another place must not open the file.
bool CanBeEmoji(ImWchar letter) { return (letter >= 0x203C && letter < 0x2C00) || (letter >= 0x3030 && letter < 0x3300) || (letter >= 0x1F000 && letter < 0x1FC00); }

struct Emoji {
    ComPtr<IDWriteFactory2> factory;
    ComPtr<IDWriteFontFace> face;
    float unitsOfLetter = 1;
};

Emoji Open() {
    Emoji emoji;
    const HMODULE library = LoadLibraryExW(L"dwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) return {};
    const auto create = reinterpret_cast<decltype(&DWriteCreateFactory)>(reinterpret_cast<void (*)()>(GetProcAddress(library, "DWriteCreateFactory")));
    if (!create || FAILED(create(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory2), reinterpret_cast<IUnknown**>(emoji.factory.GetAddressOf())))) return {};
    wchar_t windows[MAX_PATH] = {};
    GetWindowsDirectoryW(windows, MAX_PATH);
    ComPtr<IDWriteFontFile> file;
    if (FAILED(emoji.factory->CreateFontFileReference((std::filesystem::path(windows) / "Fonts/seguiemj.ttf").c_str(), nullptr, &file))) return {};
    if (FAILED(emoji.factory->CreateFontFace(DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, file.GetAddressOf(), 0, DWRITE_FONT_SIMULATIONS_NONE, &emoji.face))) return {};
    DWRITE_FONT_METRICS metrics;
    emoji.face->GetMetrics(&metrics);
    emoji.unitsOfLetter = metrics.designUnitsPerEm;
    g_count.isOpen = true;
    return emoji;
}

const Emoji& GetEmoji() {
    static const Emoji emoji = Open();
    return emoji;
}

struct Tint {
    float red = 1, green = 1, blue = 1, cover = 1;
};

/// One colour of a picture: how much of each pixel it covers.
struct Layer {
    RECT box = {};
    std::vector<BYTE> cover;
    Tint tint;
};

std::optional<Layer> LayerOf(const DWRITE_GLYPH_RUN& run, float x, float y, const Tint& tint) {
    ComPtr<IDWriteGlyphRunAnalysis> shape;
    if (FAILED(GetEmoji().factory->CreateGlyphRunAnalysis(&run, nullptr, DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_DISABLED,
                                                          DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE, x, y, &shape)))
        return std::nullopt;
    Layer layer;
    layer.tint = tint;
    if (FAILED(shape->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &layer.box)) || IsRectEmpty(&layer.box)) return std::nullopt;
    layer.cover.resize(static_cast<size_t>(layer.box.right - layer.box.left) * static_cast<size_t>(layer.box.bottom - layer.box.top));
    if (FAILED(shape->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &layer.box, layer.cover.data(), static_cast<UINT32>(layer.cover.size())))) return std::nullopt;
    return layer;
}

/// From the back to the front. `hasColour` is false for a sign that the font has only as a shape: it takes the colour of the text.
std::vector<Layer> LayersOf(UINT16 index, float size, bool& hasColour) {
    DWRITE_GLYPH_RUN run = {};
    run.fontFace = GetEmoji().face.Get();
    run.fontEmSize = size;
    run.glyphCount = 1;
    run.glyphIndices = &index;
    std::vector<Layer> layers;
    const auto add = [&](std::optional<Layer> layer) {
        if (layer) layers.push_back(std::move(*layer));
    };
    ComPtr<IDWriteColorGlyphRunEnumerator> colours;
    hasColour = SUCCEEDED(GetEmoji().factory->TranslateColorGlyphRun(0, 0, &run, nullptr, DWRITE_MEASURING_MODE_NATURAL, nullptr, 0, &colours));
    if (!hasColour) add(LayerOf(run, 0, 0, {}));
    BOOL hasMore = FALSE;
    while (hasColour && SUCCEEDED(colours->MoveNext(&hasMore)) && hasMore) {
        const DWRITE_COLOR_GLYPH_RUN* each = nullptr;
        if (FAILED(colours->GetCurrentRun(&each))) break;
        constexpr UINT16 kOfText = 0xFFFF;
        const DWRITE_COLOR_F& own = each->runColor;
        add(LayerOf(each->glyphRun, each->baselineOriginX, each->baselineOriginY, each->paletteIndex == kOfText ? Tint{} : Tint{own.r, own.g, own.b, own.a}));
    }
    return layers;
}

/// Puts the layers over each other. The pixels around the picture have its colour too, so that no dark edge comes in between two pixels.
std::vector<BYTE> Blend(const std::vector<Layer>& layers, const RECT& box) {
    const auto width = static_cast<size_t>(box.right - box.left), height = static_cast<size_t>(box.bottom - box.top);
    std::vector<float> sum(width * height * kChannels); // the colours are multiplied by the cover
    for (const Layer& layer : layers) {
        const auto row = static_cast<size_t>(layer.box.right - layer.box.left);
        const auto left = static_cast<size_t>(layer.box.left - box.left), top = static_cast<size_t>(layer.box.top - box.top);
        const float tint[] = {layer.tint.red, layer.tint.green, layer.tint.blue, 1};
        for (size_t i = 0; i < layer.cover.size(); ++i) {
            const float cover = static_cast<float>(layer.cover[i]) / 255 * layer.tint.cover;
            float* pixel = &sum[((top + i / row) * width + left + i % row) * kChannels];
            for (size_t channel = 0; channel < kChannels; ++channel) pixel[channel] = tint[channel] * cover + pixel[channel] * (1 - cover);
        }
    }
    const Tint& back = layers.front().tint;
    const float edge[] = {back.red, back.green, back.blue};
    const auto byteOf = [](float value) { return static_cast<BYTE>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255)); };
    std::vector<BYTE> pixels(sum.size());
    for (size_t pixel = 0; pixel < sum.size(); pixel += kChannels) {
        const float cover = sum[pixel + 3];
        for (size_t channel = 0; channel < 3; ++channel) pixels[pixel + channel] = byteOf(cover > 0 ? sum[pixel + channel] / cover : edge[channel]);
        pixels[pixel + 3] = byteOf(cover);
    }
    return pixels;
}

// ─── What ImGui asks ────────────────────────────────────────────────────────

int IndexOf(ImFontAtlas*, ImFontConfig*, ImWchar letter) {
    if (IsUnseen(letter)) return kUnseen;
    if (!CanBeEmoji(letter) || !GetEmoji().face) return 0;
    const UINT32 code = letter;
    UINT16 index = 0;
    return SUCCEEDED(GetEmoji().face->GetGlyphIndices(&code, 1, &index)) ? index : 0;
}

bool Load(ImFontAtlas* atlas, ImFontConfig* config, ImFontBaked* baked, void*, int found, ImFontGlyph* glyph, float* onlyAdvance) {
    const float size = baked->Size * metric::kText / metric::kLine; // of the letter, as the faces of theme.cpp have it
    const auto index = static_cast<UINT16>(found);
    float own = 0, advance = 0;
    if (found != kUnseen) {
        DWRITE_GLYPH_METRICS metrics;
        if (FAILED(GetEmoji().face->GetDesignGlyphMetrics(&index, 1, &metrics))) return false;
        advance = own = static_cast<float>(metrics.advanceWidth) * size / GetEmoji().unitsOfLetter;
        // In the face of the code a sign takes whole cells, so that the columns after it stay where they are.
        if (const float cell = baked->OwnerFont == GetFonts().mono ? baked->GetCharAdvance('0') : 0; cell > 0) advance = cell * std::max(1.0f, std::round(own / cell));
    }
    if (onlyAdvance) {
        *onlyAdvance = advance;
        return true;
    }
    glyph->AdvanceX = advance;
    if (found == kUnseen) return true;
    const float density = config->RasterizerDensity * baked->RasterizerDensity;
    bool hasColour = false;
    const std::vector<Layer> layers = LayersOf(index, size * density, hasColour);
    if (layers.empty()) return true;
    RECT box = layers.front().box;
    for (const Layer& layer : layers) {
        const RECT before = box;
        UnionRect(&box, &before, &layer.box);
    }
    InflateRect(&box, 1, 1);
    const int width = box.right - box.left, height = box.bottom - box.top;
    const ImFontAtlasRectId place = ImFontAtlasPackAddRect(atlas, width, height);
    if (place == ImFontAtlasRectId_Invalid) return false;
    const float left = std::round((advance - own) / 2), base = std::round(baked->Ascent);
    glyph->X0 = left + static_cast<float>(box.left) / density;
    glyph->Y0 = base + static_cast<float>(box.top) / density;
    glyph->X1 = left + static_cast<float>(box.right) / density;
    glyph->Y1 = base + static_cast<float>(box.bottom) / density;
    glyph->Visible = true;
    glyph->Colored = hasColour;
    glyph->PackId = place;
    ImFontAtlasBakedSetFontGlyphBitmap(atlas, baked, config, glyph, ImFontAtlasPackGetRect(atlas, place), Blend(layers, box).data(), ImTextureFormat_RGBA32,
                                       width * static_cast<int>(kChannels));
    ++g_count.drawn;
    g_count.coloured += hasColour;
    return true;
}

const ImFontLoader* Loader() {
    static const ImFontLoader loader = [] {
        ImFontLoader made;
        made.Name = "emoji of Windows";
        made.FontSrcGetGlyphIndexFromCodepoint = IndexOf;
        made.FontBakedLoadGlyph = Load;
        return made;
    }();
    return &loader;
}

} // namespace

void MergeEmoji(ImFont* face) {
    ImFontConfig config;
    config.MergeMode = true;
    config.DstFont = face;
    config.SizePixels = metric::kLine;
    config.FontLoader = Loader();
    face->OwnerAtlas->AddFont(&config);
}

bool HasLetter(ImFont* face, ImWchar letter) {
    ImFontAtlas* atlas = face->OwnerAtlas;
    return std::ranges::any_of(face->Sources, [&](ImFontConfig* source) {
        const ImFontLoader* loader = source->FontLoader ? source->FontLoader : atlas->FontLoader;
        return loader != Loader() && loader->FontSrcGetGlyphIndexFromCodepoint(atlas, source, letter) != 0;
    });
}

const EmojiCount& CountEmoji() { return g_count; }

} // namespace next
