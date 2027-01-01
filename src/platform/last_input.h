#pragma once
#include <windows.h>

namespace next {

/// Since the last input of the person, in any program. When Windows does not say it, they count as there.
inline double SecondsOfRest() {
    LASTINPUTINFO last{sizeof last, 0};
    if (!GetLastInputInfo(&last)) return 0;
    const DWORD rest = GetTickCount() - last.dwTime; // right also when the count of Windows began again at 0
    return rest / 1e3;
}

} // namespace next
