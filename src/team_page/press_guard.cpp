#include "team_page/press_guard.h"
#include <algorithm>
#include <imgui_internal.h>

namespace next {
namespace {

/// Seconds after which a person has seen what is there. The same as for a question of the team.
constexpr double kSeen = 0.7;

} // namespace

bool PressGuard::Place::HasMouse() const {
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    return mouse.x >= from.x && mouse.y >= from.y && mouse.x < to.x && mouse.y < to.y;
}

void PressGuard::Begin() {
    const int frame = ImGui::GetFrameCount();
    std::swap(m_before, m_now);
    m_now.clear();
    if (frame != m_frame + 1) m_before.clear(), m_newAt = ImGui::GetTime(); // it was not on the screen, so all of it is new
    m_frame = frame;
}

bool PressGuard::MayPress(ImVec2 from, ImVec2 to, size_t what) {
    const ImRect& seen = ImGui::GetCurrentWindow()->ClipRect;
    const Place place{{std::max(from.x, seen.Min.x), std::max(from.y, seen.Min.y)}, {std::min(to.x, seen.Max.x), std::min(to.y, seen.Max.y)}, what};
    m_now.push_back(place);
    if (!place.HasMouse()) return true;
    const auto before = std::ranges::find_if(m_before, &Place::HasMouse);
    if (before == m_before.end() || before->what != what) m_newAt = ImGui::GetTime();
    return Left() <= 0;
}

double PressGuard::Left() const { return std::max(0.0, m_newAt + kSeen - ImGui::GetTime()); }

} // namespace next
