#pragma once
#include "plugins/plugin_source.h"
#include "platform/later.h"
#include <string>

namespace next {

class App;

/// Dialog that adds a plugin of the person, from a repository of GitHub or from a .zip. It shows what was found and
/// runs nothing before the person confirms.
class AddPlugin {
public:
    void Open() { m_open = true; }
    void Draw(App& app);
    /// For checks: closed, ask, reading or review.
    const char* Step() const;
    const std::string& Problem() const { return m_problem; }

private:
    void DrawQuestion(App& app);
    void DrawReview(App& app);
    void Read(App& app);
    void Receive();

    bool m_open = false;
    bool m_visible = false;
    std::string m_text;
    std::string m_problem;
    std::optional<PluginPackage> m_package;
    Later<PluginDownload> m_reading;
    Later<std::filesystem::path> m_picking;
};

} // namespace next
