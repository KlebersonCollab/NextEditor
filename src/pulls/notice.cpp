#include "pulls/notice.h"
#include <cwchar>
#include <utility>
#include <windows.h>
// After windows.h, which it needs.
#include <shellapi.h>

namespace next {
namespace {

constexpr UINT kNews = WM_APP + 1;
constexpr const wchar_t* kClass = L"NextEditorNotice";

template <size_t N>
void Copy(wchar_t (&to)[N], const std::string& text) {
    std::wstring wide(text.size(), L'\0');
    wide.resize(static_cast<size_t>(MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), static_cast<int>(wide.size()))));
    if (wide.size() >= N) wide = wide.substr(0, N - 2) + L"\u2026";
    std::wmemcpy(to, wide.c_str(), wide.size() + 1);
}

} // namespace

struct Notice::State {
    HWND window = nullptr;
    bool isShown = false;
    bool wasPressed = false;

    NOTIFYICONDATAW Icon() const {
        NOTIFYICONDATAW icon{};
        icon.cbSize = sizeof(icon), icon.hWnd = window, icon.uID = 1;
        return icon;
    }
    void Remove() {
        NOTIFYICONDATAW icon = Icon();
        if (std::exchange(isShown, false)) Shell_NotifyIconW(NIM_DELETE, &icon);
    }
    static LRESULT CALLBACK Take(HWND window, UINT message, WPARAM word, LPARAM data) {
        State* state = reinterpret_cast<State*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message != kNews || !state) return DefWindowProcW(window, message, word, data);
        if (data == NIN_BALLOONUSERCLICK) state->wasPressed = true;
        if (data == NIN_BALLOONUSERCLICK || data == NIN_BALLOONTIMEOUT) state->Remove(); // the icon is only there for the notice
        return 0;
    }
};

Notice::Notice() : m_state(std::make_unique<State>()) {}

Notice::~Notice() {
    m_state->Remove();
    if (m_state->window) DestroyWindow(m_state->window);
}

void Notice::Show(const std::string& title, const std::string& text) {
    State& state = *m_state;
    if (!state.window) {
        WNDCLASSW kind{};
        kind.lpfnWndProc = State::Take, kind.hInstance = GetModuleHandleW(nullptr), kind.lpszClassName = kClass;
        RegisterClassW(&kind);
        state.window = CreateWindowExW(0, kClass, L"", 0, 0, 0, 0, 0, nullptr, nullptr, kind.hInstance, nullptr);
        if (!state.window) return;
        SetWindowLongPtrW(state.window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state));
    }
    state.Remove();
    state.wasPressed = false;
    NOTIFYICONDATAW icon = state.Icon();
    icon.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_INFO;
    icon.uCallbackMessage = kNews, icon.dwInfoFlags = NIIF_USER | NIIF_RESPECT_QUIET_TIME;
    wchar_t program[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, program, MAX_PATH);
    ExtractIconExW(program, 0, nullptr, &icon.hIcon, 1);
    Copy(icon.szTip, "NextEditor"), Copy(icon.szInfoTitle, title), Copy(icon.szInfo, text);
    state.isShown = Shell_NotifyIconW(NIM_ADD, &icon) != FALSE;
    if (icon.hIcon) DestroyIcon(icon.hIcon);
}

bool Notice::WasPressed() { return std::exchange(m_state->wasPressed, false); }

} // namespace next
