#pragma once
#include "platform/later.h"
#include "plugins/plugins.h"
#include <filesystem>
#include <optional>
#include <string>

namespace next {

class App;

/// Dialog that adds a plugin, from a folder, a .zip or a repository of GitHub. It shows what was found and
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
    PluginPlace m_place = PluginPlace::Folder;
    Later<PluginDownload> m_reading;
    Later<std::filesystem::path> m_picking;
};

} // namespace next
