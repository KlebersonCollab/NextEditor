#pragma once
#include "plugins/plugin_source.h"
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace next {

/// Folder of the plugins of a project. Each one has a folder of its own there.
inline constexpr const char* kPluginFolder = "plugins";

/// A folder of a project with a manifest.
struct PluginFolder {
    /// From the folder of the project, such as plugins/fog-tools.
    std::string path;
    /// What the manifest says. The files are not read.
    PluginPackage package;
    /// Why it cannot run, empty when it can.
    std::string problem;
    /// Changes when a script or the manifest does.
    uint64_t version = 0;
};

/// The plugins that are in the folder of a project.
std::vector<PluginFolder> ReadPluginFolders(const std::filesystem::path& project);
/// Writes the files of a package to a folder that does not exist yet. Returns what went wrong, and leaves nothing then.
std::string WritePlugin(const std::filesystem::path& folder, const PluginPackage& package);
/// Writes down where a plugin came from, for everyone in the project. An empty source forgets it.
std::string WritePluginSource(const std::filesystem::path& project, const std::string& folder, const std::string& source);

/// A new plugin with one command and one panel. The id comes from the name. Empty, with the reason, when it cannot be made.
std::optional<PluginPackage> MakePlugin(const std::filesystem::path& templates, const std::string& name, bool isPython, std::string& problem);
/// "Fog tools" as "fog-tools".
std::string PluginIdOf(std::string_view name);

/// The plugins that the person allowed on this computer, and which of them are on. A project of someone else can bring
/// plugins, and none of them runs before the person says so here.
class PluginPermissions {
public:
    /// An empty file keeps them only until the editor closes.
    void Open(std::filesystem::path file);
    /// On or off. Nothing while the person did not decide.
    std::optional<bool> Of(const std::filesystem::path& folder) const;
    /// Returns what went wrong with the file, empty when nothing did.
    std::string Set(const std::filesystem::path& folder, std::optional<bool> isOn);

private:
    void Read();

    std::filesystem::path m_file;
    std::map<std::string, bool> m_known;
};

} // namespace next
