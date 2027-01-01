#pragma once
#include <imgui.h>
#include <vector>

namespace next {

/// Keeps a click from what came under the mouse by itself: a list that changes while somebody is about to press. What the mouse was
/// moved to counts at once.
class PressGuard {
public:
    /// Once in each frame in which the list is drawn, before it.
    void Begin();
    /// If a press counts on what is there now. `what` is another number when a press would do another thing.
    bool MayPress(ImVec2 from, ImVec2 to, size_t what);
    /// Seconds until the one under the mouse counts, 0 when it does.
    double Left() const;

private:
    struct Place {
        ImVec2 from, to;
        size_t what = 0;
        bool HasMouse() const;
    };
    /// Of the frame before, and of this one.
    std::vector<Place> m_before, m_now;
    double m_newAt = 0;
    int m_frame = -2;
};

} // namespace next
