#include "plugins/plugin_source.h"
#include "platform/web.h"
#include "platform/zip.h"
#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <iterator>
#include <json.hpp>
#include <ranges>

namespace next {
namespace {

using Json = nlohmann::json;

constexpr size_t kLargestText = 4u << 20;
constexpr size_t kLargestZip = 16u << 20;
constexpr size_t kPageSize = 100;

std::string Field(const Json& json, const char* name) {
    const auto found = json.find(name);
    return found != json.end() && found->is_string() ? found->get<std::string>() : "";
}

bool IsPlain(std::string_view text) {
    return !text.empty() && std::ranges::all_of(text, [](unsigned char c) { return c < 128 && (std::isalnum(c) || c == '-' || c == '_' || c == '.'); });
}

std::string Lower(std::string text) {
    std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

/// If a path stays inside the folder that it is unpacked to, on Windows.
bool IsInside(const std::string& path) {
    if (path.empty() || path.find_first_of("\\:*?\"<>|") != std::string::npos || path.starts_with('/')) return false;
    for (const auto part : std::views::split(path, '/'))
        if (const std::string_view name(part.begin(), part.end()); name.empty() || name.ends_with('.') || name.ends_with(' ')) return false;
    return true;
}

/// GitHub puts everything in one folder, and people often do the same. Returns that folder, or nothing.
std::string RootOf(const std::map<std::string, std::string>& files) {
    if (files.empty() || files.contains(kPluginManifest)) return "";
    const std::string& first = files.begin()->first;
    const std::string folder = first.substr(0, first.find('/') + 1);
    return std::ranges::all_of(files, [&](const auto& file) { return file.first.starts_with(folder); }) ? folder : "";
}

std::optional<PluginPackage> ReadPackage(std::string_view bytes, std::string& problem) {
    const std::map<std::string, std::string> files = ReadZip(bytes, problem);
    if (!problem.empty()) return {};
    const std::string root = RootOf(files);
    const auto manifest = files.find(root + kPluginManifest);
    if (manifest == files.end()) return problem = std::format("It is not a plugin: there is no {} at its root", kPluginManifest), std::nullopt;
    std::optional<PluginPackage> package = ReadManifest(manifest->second, problem);
    if (!package) return {};
    if (!files.contains(root + package->entry)) return problem = std::format("{} names {}, which is not there", kPluginManifest, package->entry), std::nullopt;
    for (const auto& [path, text] : files) {
        const std::string name = path.substr(root.size());
        if (name.starts_with('.')) continue; // files for git and GitHub
        if (!IsInside(name)) return problem = std::format("The name of the file {} cannot be used", name), std::nullopt;
        package->files[name] = text;
    }
    return package;
}

std::string ProblemOf(int status) {
    if (status == 0) return "GitHub did not answer. Check the connection";
    if (status == 403 || status == 429) return "GitHub limits how often its list is read. Try again later";
    return std::format("GitHub answered with error {}", status);
}

} // namespace

std::optional<PluginPackage> ReadManifest(std::string_view text, std::string& problem) {
    const Json json = Json::parse(text, nullptr, false);
    if (!json.is_object()) return problem = std::format("{} is not valid JSON", kPluginManifest), std::nullopt;
    PluginPackage package;
    package.id = Field(json, "id");
    package.name = Field(json, "name");
    package.description = Field(json, "description");
    package.version = Field(json, "version");
    package.entry = Field(json, "entry");
    if (!IsPlain(package.id) || package.id.starts_with('.') || package.id.ends_with('.')) return problem = std::format("{} needs an \"id\" with only letters, numbers and - _ .", kPluginManifest), std::nullopt;
    if (package.name.empty() || package.version.empty()) return problem = std::format("{} needs a \"name\" and a \"version\"", kPluginManifest), std::nullopt;
    if (!package.entry.ends_with(".lua") && !package.entry.ends_with(".py")) return problem = std::format("{} needs an \"entry\", a .lua or .py file", kPluginManifest), std::nullopt;
    if (!IsInside(package.entry)) return problem = std::format("{} needs an \"entry\" inside the plugin", kPluginManifest), std::nullopt;
    return package;
}

std::string RepositoryOf(std::string_view text) {
    for (const std::string_view start : {"https://", "http://", "www.", "github.com/"})
        if (text.starts_with(start)) text.remove_prefix(start.size());
    const size_t slash = text.find('/');
    if (slash == std::string_view::npos) return "";
    const std::string_view owner = text.substr(0, slash);
    std::string_view name = text.substr(slash + 1);
    name = name.substr(0, name.find_first_of("/?#"));
    if (name.ends_with(".git")) name.remove_suffix(4);
    return IsPlain(owner) && IsPlain(name) ? std::format("{}/{}", owner, name) : "";
}

OfficialList GitHub::ReadOfficial() const {
    OfficialList list;
    if (isOff) return list.problem = ProblemOf(0), list;
    for (size_t page = 1, found = kPageSize; found == kPageSize; ++page) {
        const WebAnswer answer = ReadWeb(std::format("{}/users/{}/repos?per_page={}&page={}", api, kOfficialAccount, kPageSize, page), kLargestText);
        const Json repositories = Json::parse(answer.body, nullptr, false);
        if (answer.status != 200 || !repositories.is_array()) return list.problem = ProblemOf(answer.status), list;
        found = repositories.size();
        for (const Json& repository : repositories) {
            const std::string name = Field(repository, "name");
            if (!IsPlain(name)) continue;
            ++list.repositories;
            const std::string source = std::format("{}/{}", kOfficialAccount, name);
            const WebAnswer manifest = ReadWeb(std::format("{}/{}/HEAD/{}", raw, source, kPluginManifest), kLargestText);
            if (manifest.status == 404) continue;
            std::string problem = manifest.status == 200 ? "" : ProblemOf(manifest.status);
            std::optional<PluginPackage> package = problem.empty() ? ReadManifest(manifest.body, problem) : std::nullopt;
            if (!package) {
                list.problem = std::format("{}: {}", name, problem);
                continue;
            }
            package->origin = PluginOrigin::Official;
            package->source = source;
            list.plugins.push_back(std::move(*package));
        }
    }
    return list;
}

PluginDownload GitHub::Download(const std::string& repository) const {
    // The manifest comes first: what is not a plugin can be very large.
    const WebAnswer manifest = isOff ? WebAnswer{} : ReadWeb(std::format("{}/{}/HEAD/{}", raw, repository, kPluginManifest), kLargestText);
    if (manifest.status == 404) return {{}, std::format("There is no public repository with a {} at its root there. A private one can be added as a .zip", kPluginManifest)};
    if (manifest.status != 200) return {{}, ProblemOf(manifest.status)};
    const WebAnswer answer = ReadWeb(std::format("{}/{}/zip/HEAD", archive, repository), kLargestZip);
    if (answer.isTooLarge) return {{}, std::format("The repository is too large for a plugin: more than {} MB", kLargestZip >> 20)};
    if (answer.status != 200) return {{}, ProblemOf(answer.status)};
    PluginDownload result;
    result.package = ReadPackage(answer.body, result.problem);
    if (!result.package) return result;
    result.package->origin = Lower(repository).starts_with(std::string(kOfficialAccount) + "/") ? PluginOrigin::Official : PluginOrigin::GitHub;
    result.package->source = repository;
    return result;
}

std::optional<PluginPackage> ReadPluginZip(const std::filesystem::path& file, std::string& problem) {
    std::ifstream stream(file, std::ios::binary);
    if (!stream) return problem = "The file could not be opened", std::nullopt;
    const std::string bytes{std::istreambuf_iterator<char>(stream), {}};
    std::optional<PluginPackage> package = ReadPackage(bytes, problem);
    if (!package) return {};
    package->origin = PluginOrigin::Zip;
    const std::u8string name = file.filename().u8string();
    package->source.assign(name.begin(), name.end());
    return package;
}

} // namespace next
