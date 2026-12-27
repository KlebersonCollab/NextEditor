#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace next {

/// File at the root of a folder, repository or .zip that says that it is a plugin.
inline constexpr const char* kPluginManifest = "plugin.json";

/// What a plugin says about itself in its manifest, and where it came from.
struct PluginPackage {
    std::string id;
    std::string name;
    std::string description;
    std::string version;
    /// The file that runs, in Python.
    std::string entry;
    /// owner/name on GitHub, or the name of the .zip or folder. Empty for one that was made here.
    std::string source;
    /// Every file by its path in the plugin, the manifest too. Empty while only the manifest is known.
    std::map<std::string, std::string> files;
};

/// If a source is a repository, and not a .zip or a folder.
inline bool IsRepository(std::string_view source) { return source.contains('/'); }

/// Reads a manifest. Empty, with the reason in `problem`, when something is missing or wrong.
std::optional<PluginPackage> ReadManifest(std::string_view text, std::string& problem);

/// Owner and name from an address of GitHub or from owner/name. Empty when the text is neither.
std::string RepositoryOf(std::string_view text);

/// A plugin that was read, or why it could not be.
struct PluginDownload {
    std::optional<PluginPackage> package;
    std::string problem;
};

/// Where the repositories are read. The checks use a server of their own on this computer.
struct GitHub {
    std::string raw = "https://raw.githubusercontent.com";
    std::string archive = "https://codeload.github.com";
    bool isOff = false;

    /// Downloads a repository as a .zip. Waits for the network.
    PluginDownload Download(const std::string& repository) const;
};

std::optional<PluginPackage> ReadPluginZip(const std::filesystem::path& file, std::string& problem);
std::optional<PluginPackage> ReadPluginFolder(const std::filesystem::path& folder, std::string& problem);

} // namespace next
