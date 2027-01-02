#pragma once
#ifdef _WIN32
#include <windows.h>
#endif

namespace next {

/// Since the last input of the person, in any program. When the OS does not say it, they count as there.
inline double SecondsOfRest() {
#ifdef _WIN32
    LASTINPUTINFO last{sizeof last, 0};
    if (!GetLastInputInfo(&last)) return 0;
    const DWORD rest = GetTickCount() - last.dwTime; // right also when the count of Windows began again at 0
    return rest / 1e3;
#else
    return 0;
#endif
}

} // namespace next
