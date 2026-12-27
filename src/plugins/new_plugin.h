#pragma once
#include <string>

namespace next {

class App;

/// Dialog that makes a plugin in the project, with a command and a panel that work, and opens its code.
class NewPlugin {
public:
    void Open() { m_open = true; }
    void Draw(App& app);
    bool IsOpen() const { return m_visible; }

private:
    void DrawQuestion(App& app);

    bool m_open = false;
    bool m_visible = false;
    bool m_isPython = false;
    std::string m_name;
    std::string m_problem;
};

} // namespace next
