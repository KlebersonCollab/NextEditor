#pragma once
#include "plugins/plugins.h"
#include <string>

namespace next {

class App;

/// Dialog that makes a plugin, with a command and a panel that work, and opens its code.
class NewPlugin {
public:
    void Open() { m_open = true; }
    void Draw(App& app);
    bool IsOpen() const { return m_visible; }

private:
    void DrawQuestion(App& app);

    bool m_open = false;
    bool m_visible = false;
    PluginPlace m_place = PluginPlace::Folder;
    std::string m_name;
    std::string m_problem;
};

} // namespace next
