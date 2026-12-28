#include "code/editor_picture.h"
#include "app/app.h"
#include "platform/read_picture.h"
#include "ui/icons.h"
#include "ui/item_names.h"
#include "ui/widgets.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>

namespace next {
namespace {

namespace fs = std::filesystem;

constexpr double kLookEvery = 0.5;
/// A program that is writing the file leaves it broken for a moment. The picture of before stays so long.
constexpr double kPatience = 2;
constexpr uintmax_t kLargestFile = uintmax_t{512} << 20;
/// The steps of the zoom.
constexpr std::array kSteps{0.02f, 0.03f, 0.05f, 0.07f, 0.1f, 0.15f, 0.2f, 0.25f, 0.33f, 0.5f, 0.67f, 0.8f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 12.0f, 16.0f, 24.0f, 32.0f, 64.0f};
/// From here on a pixel is a square with sharp edges. With less, some would be wider than others.
constexpr float kSharp = 2;
/// The squares behind what is transparent. Black and white are both seen on them.
constexpr float kSquare = 10;
constexpr ImU32 kDarkSquare = IM_COL32(92, 92, 92, 255), kLightSquare = IM_COL32(124, 124, 124, 255);

std::string EndingOf(const std::string& path) {
    std::string ending = path.substr(std::min(path.rfind('.'), path.size()));
    std::ranges::transform(ending, ending.begin(), [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
    return ending;
}

std::string SizeText(uintmax_t bytes) {
    const double size = static_cast<double>(bytes);
    return bytes < 1024 ? std::format("{} bytes", bytes) : bytes < 1024 * 1024 ? std::format("{:.1f} KB", size / 1024) : std::format("{:.1f} MB", size / (1024 * 1024));
}

std::string ZoomText(float zoom) { return std::format("{:.{}f}%", zoom * 100, zoom < 0.1f ? 1 : 0); }

} // namespace

PictureEditor::PictureEditor(std::string path) : m_path(std::move(path)) {}

void PictureEditor::BeginFrame(App&, float) {
    if (ImGui::GetFrameCount() > m_lastActive + 1) m_wantsFocus = true; // the document has just come to the front
    m_lastActive = ImGui::GetFrameCount();
}

void PictureEditor::Restore(PicturePlace place) {
    if (!std::isfinite(place.zoom) || !std::isfinite(place.x) || !std::isfinite(place.y)) return;
    m_place = {place.zoom > 0 ? std::clamp(place.zoom, kSteps.front(), kSteps.back()) : 0, std::clamp(place.x, 0.0f, 1.0f), std::clamp(place.y, 0.0f, 1.0f)};
}

// ─── The file ───────────────────────────────────────────────────────────────

PictureEditor::Look PictureEditor::LookAt(const fs::path& file, const std::string& known, const LiveTexture::Card& card) {
    Look look;
    std::error_code missing;
    look.bytes = fs::file_size(file, missing);
    const auto written = missing ? fs::file_time_type() : fs::last_write_time(file, missing);
    look.version = missing ? "missing" : std::format("{} {}", written.time_since_epoch().count(), look.bytes);
    if (look.version == known) return look;
    look.isNew = true;
    if (missing) {
        look.bytes = 0, look.problem = "This file is not there", look.detail = "It was moved, or another program is writing it";
        return look;
    }
    if (look.bytes > kLargestFile) {
        look.problem = "This picture is too large to show";
        look.detail = std::format("The file has {}. Up to {} are read", SizeText(look.bytes), SizeText(kLargestFile));
        return look;
    }
    PictureRead read;
    {
        std::vector<unsigned char> bytes(look.bytes);
        std::ifstream stream(file, std::ios::binary);
        stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!stream.is_open()) {
            look.problem = "This file cannot be read", look.detail = "Another program has it, or you may not read it";
            return look;
        }
        bytes.resize(static_cast<size_t>(stream.gcount()));
        stream.close(); // so that who writes it does not wait for the picture
        read = ReadPicture(bytes);
    }
    look.width = read.width, look.height = read.height;
    look.isTransparent = read.isTransparent, look.isDrawing = read.isDrawing;
    look.note = std::move(read.note), look.problem = std::move(read.problem), look.detail = std::move(read.detail);
    if (!look.problem.empty()) return look;
    look.texture = LiveTexture::Still(card, read.pixels.rgba.data(), static_cast<uint32_t>(read.pixels.width), static_cast<uint32_t>(read.pixels.height));
    if (!look.texture) look.problem = "This picture cannot be shown", look.detail = "The graphics card has no room for it";
    return look;
}

void PictureEditor::Follow(App& app) {
    if (std::optional<Look> look = m_looking.Take()) Take(std::move(*look));
    if (m_looking.IsWorking() || ImGui::GetTime() < m_nextLook) return;
    m_nextLook = ImGui::GetTime() + kLookEvery;
    const bool isLost = m_shown.texture && m_shown.texture->IsLost();
    m_looking.Start([file = app.Resolve(m_path), known = isLost ? "" : m_shown.version, card = LiveTexture::CardOf(app.host)] { return LookAt(file, known, card); });
}

void PictureEditor::Take(Look look) {
    if (!look.isNew) return void(m_failedAt = -1);
    if (look.problem.empty()) {
        m_failedAt = -1, ++m_versions;
    } else if (m_shown.texture) {
        if (m_failedAt < 0) m_failedAt = ImGui::GetTime();
        if (ImGui::GetTime() - m_failedAt < kPatience) return; // the next look tries again
    }
    m_shown = std::move(look);
}

// ─── The place ──────────────────────────────────────────────────────────────

float PictureEditor::Fit() const {
    if (m_shown.width <= 0 || m_shown.height <= 0 || m_room.x < 1 || m_room.y < 1) return 1;
    return std::min({1.0f, m_room.x / static_cast<float>(m_shown.width), m_room.y / static_cast<float>(m_shown.height)});
}

PicturePlace PictureEditor::Settled() const {
    const float zoom = Shown();
    const auto inside = [&](float place, float room, int side) {
        const float half = room / (2 * zoom * static_cast<float>(std::max(side, 1)));
        return half >= 0.5f ? 0.5f : std::clamp(place, half, 1 - half);
    };
    return {m_place.zoom, inside(m_place.x, m_room.x, m_shown.width), inside(m_place.y, m_room.y, m_shown.height)};
}

void PictureEditor::ZoomTo(float zoom) {
    if (!m_shown.texture) return;
    const PicturePlace from = Settled();
    const float before = Shown(), width = static_cast<float>(m_shown.width), height = static_cast<float>(m_shown.height);
    const ImVec2 mouse = ImGui::GetMousePos(), away(mouse.x - m_corner.x - m_room.x / 2, mouse.y - m_corner.y - m_room.y / 2);
    m_place = {zoom, from.x, from.y};
    const float after = Shown();
    m_place.x += (away.x / before - away.x / after) / width;
    m_place.y += (away.y / before - away.y / after) / height;
    m_place = Settled();
}

void PictureEditor::Zoom(int direction) {
    const float now = Shown(), fit = Fit();
    if (direction == 0) return ZoomTo(0);
    if (direction > 0) {
        const auto next = std::ranges::find_if(kSteps, [&](float step) { return step > now * 1.001f; });
        return ZoomTo(next == kSteps.end() ? kSteps.back() : *next);
    }
    const auto next = std::find_if(kSteps.rbegin(), kSteps.rend(), [&](float step) { return step < now * 0.999f; });
    ZoomTo(next == kSteps.rend() || *next <= fit ? 0 : *next); // smaller than the tab it only gets harder to see
}

/// Between all of it and its own size. One that is small enough to be seen whole at its own size gets as large as the tab lets it.
void PictureEditor::PressPicture() {
    if (m_place.zoom > 0) return ZoomTo(0);
    if (Fit() < 1) return ZoomTo(1);
    const float most = std::min(m_room.x / static_cast<float>(std::max(m_shown.width, 1)), m_room.y / static_cast<float>(std::max(m_shown.height, 1)));
    const auto next = std::find_if(kSteps.rbegin(), kSteps.rend(), [&](float step) { return step <= most; });
    if (next != kSteps.rend() && *next > 1) ZoomTo(*next);
}

bool PictureEditor::TakesZoom() const { return m_isUnderMouse && m_hasKeys && m_shown.texture && m_lastDrawn >= ImGui::GetFrameCount() - 1; }

void PictureEditor::HandleMouse() {
    const ImGuiIO& io = ImGui::GetIO();
    m_isUnderMouse = ImGui::IsItemHovered();
    m_hasKeys = ImGui::IsWindowFocused();
    ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
    if (ImGui::IsItemActivated()) m_isDragged = false;
    if (ImGui::IsItemActive() && (m_isDragged || ImGui::IsMouseDragging(ImGuiMouseButton_Left))) {
        const ImVec2 moved = m_isDragged ? io.MouseDelta : ImGui::GetMouseDragDelta(ImGuiMouseButton_Left);
        m_isDragged = true;
        m_place = Settled();
        m_place.x -= moved.x / Shown() / static_cast<float>(std::max(m_shown.width, 1));
        m_place.y -= moved.y / Shown() / static_cast<float>(std::max(m_shown.height, 1));
        m_place = Settled();
    }
    if (ImGui::IsItemDeactivated() && !m_isDragged && m_isUnderMouse) PressPicture();
    if (ImGui::IsItemActive() && m_isDragged) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    if (!m_isUnderMouse) return void(m_wheel = 0);
    if (io.KeyCtrl) {
        for (m_wheel += io.MouseWheel; std::abs(m_wheel) >= 1; m_wheel -= std::copysign(1.0f, m_wheel)) Zoom(m_wheel > 0 ? 1 : -1);
    } else if (io.MouseWheel != 0 || io.MouseWheelH != 0) {
        const float step = Px(80) / Shown();
        m_place = Settled();
        m_place.x -= io.MouseWheelH * step / static_cast<float>(std::max(m_shown.width, 1));
        m_place.y -= io.MouseWheel * step / static_cast<float>(std::max(m_shown.height, 1));
        m_place = Settled();
    }
}

// ─── Drawing ────────────────────────────────────────────────────────────────

void PictureEditor::DrawPicture() const {
    const PicturePlace place = Settled();
    const float zoom = Shown(), width = static_cast<float>(m_shown.width) * zoom, height = static_cast<float>(m_shown.height) * zoom;
    const ImVec2 from(std::round(m_corner.x + m_room.x / 2 - place.x * width), std::round(m_corner.y + m_room.y / 2 - place.y * height)), to(from.x + width, from.y + height);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    if (m_shown.isTransparent) {
        const ImVec2 first(std::max(from.x, m_corner.x), std::max(from.y, m_corner.y)), last(std::min(to.x, m_corner.x + m_room.x), std::min(to.y, m_corner.y + m_room.y));
        const float square = Px(kSquare);
        draw->AddRectFilled(first, last, kDarkSquare);
        bool startsLight = false;
        for (float y = first.y; y < last.y; y += square, startsLight = !startsLight)
            for (float x = first.x + (startsLight ? 0 : square); x < last.x; x += 2 * square) draw->AddRectFilled({x, y}, {std::min(x + square, last.x), std::min(y + square, last.y)}, kLightSquare);
    }
    const bool isSharp = zoom >= kSharp && !m_shown.isDrawing;
    if (isSharp) draw->AddCallback(ImGui::GetPlatformIO().DrawCallback_SetSamplerNearest, nullptr);
    draw->AddImage(reinterpret_cast<ImTextureID>(m_shown.texture->View()), from, to);
    if (isSharp) draw->AddCallback(ImGui::GetPlatformIO().DrawCallback_SetSamplerLinear, nullptr);
}

void PictureEditor::Draw(App& app) {
    const auto start = std::chrono::steady_clock::now();
    m_lastDrawn = ImGui::GetFrameCount();
    Follow(app);
    if (std::exchange(m_wantsFocus, false)) ImGui::SetNextWindowFocus();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color::kBackground);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild("##picture", {0, 0}, 0, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    m_corner = ImGui::GetCursorScreenPos(), m_room = ImGui::GetContentRegionAvail();
    if (m_shown.texture && m_shown.texture->View() && m_room.x >= 1 && m_room.y >= 1) {
        ImGui::InvisibleButton("##view", m_room);
        NameItem("Picture");
        HandleMouse();
        DrawPicture();
    } else if (!m_shown.problem.empty()) {
        EmptyState(icon::kImage, m_shown.problem.c_str(), m_shown.detail.c_str());
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    m_slowest = std::max(m_slowest, std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count());
}

std::string PictureEditor::Status() const {
    if (!m_shown.texture) return m_shown.bytes ? SizeText(m_shown.bytes) : "";
    return std::format("{}{}{} x {}    {}    {}", m_shown.note, m_shown.note.empty() ? "" : "    ", m_shown.width, m_shown.height, SizeText(m_shown.bytes), ZoomText(Shown()));
}

std::string PictureEditor::State() const {
    const PicturePlace place = Settled();
    return std::format("\"picture\":{},\"pictureSize\":[{},{}],\"textureSize\":[{},{}],\"zoom\":{:.4f},\"fits\":{},\"place\":[{:.4f},{:.4f}],\"transparent\":{},\"pictureStatus\":{},\"pictureProblem\":{},\"pictureDetail\":{},\"versions\":{},\"slowest\":{:.1f}", Quoted(m_path),
                       m_shown.width, m_shown.height, m_shown.texture ? m_shown.texture->Width() : 0, m_shown.texture ? m_shown.texture->Height() : 0, Shown(), m_place.zoom <= 0, place.x, place.y, m_shown.isTransparent, Quoted(Status()), Quoted(m_shown.problem),
                       Quoted(m_shown.detail), m_versions, m_slowest);
}

bool IsSvg(const std::string& path) { return EndingOf(path) == ".svg"; }

bool IsPicture(const std::string& path) {
    constexpr std::array<std::string_view, 10> kEndings{".png", ".jpg", ".jpeg", ".gif", ".bmp", ".webp", ".ico", ".tif", ".tiff", ".svg"};
    return std::ranges::contains(kEndings, EndingOf(path));
}

} // namespace next
