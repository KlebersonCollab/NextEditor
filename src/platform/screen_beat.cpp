#include "platform/screen_beat.h"
#include <dxgi1_2.h>
#include <chrono>
#include <utility>

namespace next {
namespace {

constexpr ULONGLONG kTryAgain = 1000;
/// No screen is this fast: a wait that ends sooner twice in a row did not wait for a screen.
constexpr std::chrono::microseconds kShortestBeat{500};

} // namespace

ScreenBeat::~ScreenBeat() {
    if (m_output) m_output->Release();
}

void ScreenBeat::Find(HMONITOR screen) {
    if (m_output) std::exchange(m_output, nullptr)->Release();
    m_screen = screen;
    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return;
    IDXGIAdapter* adapter = nullptr;
    for (UINT card = 0; !m_output && SUCCEEDED(factory->EnumAdapters(card, &adapter)); ++card) {
        IDXGIOutput* output = nullptr;
        for (UINT place = 0; !m_output && SUCCEEDED(adapter->EnumOutputs(place, &output)); ++place) {
            DXGI_OUTPUT_DESC description{};
            if (SUCCEEDED(output->GetDesc(&description)) && description.Monitor == screen) m_output = output;
            else output->Release();
        }
        adapter->Release();
    }
    factory->Release();
}

bool ScreenBeat::Wait(HWND window) {
    const ULONGLONG now = GetTickCount64();
    const HMONITOR screen = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    if (now < m_nextTry && screen == m_screen) return false;
    if (screen != m_screen || !m_output) Find(screen);
    for (int i = 0; m_output && i < 2; ++i) {
        const auto start = std::chrono::steady_clock::now();
        if (FAILED(m_output->WaitForVBlank())) break;
        if (std::chrono::steady_clock::now() - start > kShortestBeat) return m_nextTry = 0, true;
    }
    if (m_output) std::exchange(m_output, nullptr)->Release();
    m_nextTry = now + kTryAgain;
    return false;
}

} // namespace next
