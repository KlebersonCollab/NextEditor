#include "plugins/plugin_files.h"
#include "platform/files.h"
#include "platform/json_text.h"
#include <algorithm>
#include <cctype>
#include <format>
#include <string_view>

namespace next {
namespace {

namespace fs = std::filesystem;

/// Beside the folders of the plugins: where each one came from.
constexpr const char* kSources = "sources.json";

std::string SourcesFile(const fs::path& project) { return PathText(project / kPluginFolder / kSources); }

Json ReadObject(const fs::path& file) {
    Json json = Json::parse(ReadFile(file), nullptr, false);
    return json.is_object() ? json : Json::object();
}

/// Data that a plugin keeps in its own folder does not start it again.
bool IsCode(const fs::path& file) {
    const std::string extension = PathText(file.extension());
    return extension == ".lua" || extension == ".py" || PathText(file.filename()) == kPluginManifest;
}

/// A number that differs when a file was written, added or taken out. FNV-1a over the names and times.
uint64_t VersionOf(const fs::path& folder) {
    std::vector<std::pair<std::string, long long>> files;
    std::error_code problem;
    for (auto entry = fs::recursive_directory_iterator(folder, problem); !problem && entry != fs::recursive_directory_iterator(); entry.increment(problem))
        if (IsCode(entry->path())) files.emplace_back(PathText(entry->path()), entry->last_write_time(problem).time_since_epoch().count());
    std::ranges::sort(files);
    uint64_t mark = 14695981039346656037ull;
    const auto add = [&](std::string_view bytes) {
        for (const unsigned char byte : bytes) mark = (mark ^ byte) * 1099511628211ull;
    };
    for (const auto& [name, time] : files) add(name), add(std::to_string(time));
    return mark;
}

PluginOrigin OriginOf(const std::string& source) {
    if (source.starts_with(std::string(kOfficialAccount) + "/")) return PluginOrigin::Official;
    return source.contains('/') ? PluginOrigin::GitHub : PluginOrigin::Zip;
}

void Replace(std::string& text, std::string_view what, std::string_view with) {
    for (size_t at = 0; (at = text.find(what, at)) != std::string::npos; at += with.size()) text.replace(at, what.size(), with);
}

} // namespace

std::vector<PluginFolder> ReadPluginFolders(const fs::path& project) {
    std::vector<PluginFolder> found;
    std::error_code problem;
    const Json sources = ReadObject(PathFrom(SourcesFile(project)));
    for (const auto& entry : fs::directory_iterator(project / kPluginFolder, problem)) {
        const std::string name = PathText(entry.path().filename());
        if (name.starts_with('.') || !fs::is_regular_file(entry.path() / kPluginManifest, problem)) continue;
        PluginFolder folder;
        folder.path = std::format("{}/{}", kPluginFolder, name);
        folder.version = VersionOf(entry.path());
        if (std::optional<PluginPackage> package = ReadManifest(ReadFile(entry.path() / kPluginManifest), folder.problem)) folder.package = std::move(*package);
        else folder.package.id = folder.package.name = name, folder.package.entry = kPluginManifest;
        if (folder.problem.empty() && !fs::is_regular_file(entry.path() / PathFrom(folder.package.entry), problem)) folder.problem = std::format("{} names {}, which is not there", kPluginManifest, folder.package.entry);
        if (const auto source = sources.find(name); source != sources.end() && source->is_string()) folder.package.source = source->get<std::string>();
        folder.package.origin = OriginOf(folder.package.source);
        found.push_back(std::move(folder));
    }
    std::ranges::sort(found, {}, &PluginFolder::path);
    return found;
}

std::string WritePlugin(const fs::path& folder, const PluginPackage& package) {
    std::string problem;
    for (const auto& [name, text] : package.files)
        if (problem = WriteWhole(folder / PathFrom(name), text); !problem.empty()) break;
    if (std::error_code ignored; !problem.empty()) fs::remove_all(folder, ignored);
    return problem;
}

std::string WritePluginSource(const fs::path& project, const std::string& folder, const std::string& source) {
    const fs::path file = PathFrom(SourcesFile(project));
    Json sources = ReadObject(file);
    const std::string name = folder.substr(folder.rfind('/') + 1);
    if (source.empty() && !sources.contains(name)) return "";
    if (source.empty()) sources.erase(name);
    else sources[name] = source;
    return WriteWhole(file, JsonText(sources));
}

std::string PluginIdOf(std::string_view name) {
    std::string id;
    for (const unsigned char letter : name)
        if (letter < 128 && std::isalnum(letter)) id += static_cast<char>(std::tolower(letter));
        else if (!id.empty() && id.back() != '-') id += '-';
    while (id.ends_with('-')) id.pop_back();
    return id;
}

std::optional<PluginPackage> MakePlugin(const fs::path& templates, const std::string& name, bool isPython, std::string& problem) {
    PluginPackage package;
    package.id = PluginIdOf(name);
    if (package.id.empty()) return problem = "The name needs letters or numbers", std::nullopt;
    package.name = name;
    package.version = "0.1.0";
    package.entry = isPython ? "main.py" : "main.lua";
    std::string code = ReadFile(templates / package.entry);
    if (code.empty()) return problem = std::format("{} did not come with the editor", PathText(templates / package.entry)), std::nullopt;
    Replace(code, "{id}", package.id);
    package.files[package.entry] = std::move(code);
    package.files[kPluginManifest] = JsonText({{"id", package.id}, {"name", name}, {"description", "Counts the entities of the scene"}, {"version", package.version}, {"entry", package.entry}});
    return package;
}

// ─── Permissions ────────────────────────────────────────────────────────────

void PluginPermissions::Read() {
    if (m_file.empty()) return;
    m_known.clear();
    for (const auto& [folder, isOn] : ReadObject(m_file).items())
        if (isOn.is_boolean()) m_known[folder] = isOn.get<bool>();
}

void PluginPermissions::Open(fs::path file) {
    m_file = std::move(file);
    Read();
}

std::optional<bool> PluginPermissions::Of(const fs::path& folder) const {
    const auto found = m_known.find(PathText(folder));
    return found == m_known.end() ? std::nullopt : std::optional(found->second);
}

std::string PluginPermissions::Set(const fs::path& folder, std::optional<bool> isOn) {
    Read(); // the editor of another project may have written to it
    if (isOn) m_known[PathText(folder)] = *isOn;
    else m_known.erase(PathText(folder));
    if (m_file.empty()) return "";
    Json json = Json::object();
    for (const auto& [known, value] : m_known) json[known] = value;
    return WriteWhole(m_file, JsonText(json));
}

} // namespace next
