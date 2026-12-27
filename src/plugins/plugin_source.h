#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace next {

/// Account whose repositories hold the official plugins.
inline constexpr const char* kOfficialAccount = "uzmigames";
/// File at the root of a repository or .zip that says that it is a plugin.
inline constexpr const char* kPluginManifest = "uzplugin.json";

enum class PluginOrigin { Official, GitHub, Zip };

/// What a plugin says about itself in its manifest, and where it came from.
struct PluginPackage {
    std::string id;
    std::string name;
    std::string description;
    std::string version;
    /// The file that runs, .lua or .py.
    std::string entry;
    PluginOrigin origin = PluginOrigin::Zip;
    /// owner/name on GitHub, or the .zip. Empty for one that was made in the project.
    std::string source;
    /// Every file by its path in the plugin, the manifest too. Empty while only the manifest is known.
    std::map<std::string, std::string> files;
};

/// Reads a manifest. Empty, with the reason in `problem`, when something is missing or wrong.
std::optional<PluginPackage> ReadManifest(std::string_view text, std::string& problem);

/// Owner and name from an address of GitHub or from owner/name. Empty when the text is neither.
std::string RepositoryOf(std::string_view text);

/// A plugin that was read, or why it could not be.
struct PluginDownload {
    std::optional<PluginPackage> package;
    std::string problem;
};

struct OfficialList {
    std::vector<PluginPackage> plugins;
    size_t repositories = 0;
    std::string problem;
};

/// Where the repositories are read. The checks use a server of their own on this computer.
struct GitHub {
    std::string api = "https://api.github.com";
    std::string raw = "https://raw.githubusercontent.com";
    std::string archive = "https://codeload.github.com";
    bool isOff = false;

    /// Reads all the public repositories of the official account and keeps those with a manifest. Waits for the network.
    OfficialList ReadOfficial() const;
    /// Downloads a repository as a .zip. Waits for the network.
    PluginDownload Download(const std::string& repository) const;
};

std::optional<PluginPackage> ReadPluginZip(const std::filesystem::path& file, std::string& problem);

} // namespace next
