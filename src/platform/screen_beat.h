#pragma once
#include <windows.h>

struct IDXGIOutput;

namespace next {

/// Waits for the screen where a window is. With screens of two rates, the wait of Present follows the clock of the other
/// one, and the frames come in uneven steps such as 7, 7, 7, 7 and 14 milliseconds, which the eye sees in a turn.
class ScreenBeat {
public:
    ScreenBeat() = default;
    ~ScreenBeat();
    ScreenBeat(const ScreenBeat&) = delete;
    ScreenBeat& operator=(const ScreenBeat&) = delete;

    /// Returns false when that screen has no beat to wait for: it was unplugged, or is off.
    bool Wait(HWND window);

private:
    void Find(HMONITOR screen);

    HMONITOR m_screen = nullptr;
    IDXGIOutput* m_output = nullptr;
    /// When to look for the screen again, after it gave no beat.
    ULONGLONG m_nextTry = 0;
};

} // namespace next
