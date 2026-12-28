#pragma once
#include <memory>
#include <string>

namespace next {

/// A notice of Windows in the corner of the screen, for when no window of the editor is in front.
class Notice {
public:
    Notice();
    ~Notice();
    void Show(const std::string& title, const std::string& text);
    /// True once after the person clicked on it.
    bool WasPressed();

private:
    struct State;
    std::unique_ptr<State> m_state;
};

} // namespace next
