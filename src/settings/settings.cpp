#include "settings/settings.h"
#include "platform/crash_report.h"
#include "platform/files.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <json.hpp>
#include <stdexcept>

namespace next {
namespace {

using Json = nlohmann::ordered_json;

/// Seconds between two looks at the files, for what other programs change in them.
constexpr double kLookEvery = 1;

/// The value in the terms of the setting, or nothing when it does not fit. A number out of the limits goes to the nearest one.
std::optional<SettingValue> Fit(const Setting& setting, const Json& value) {
    switch (setting.type) {
    case SettingType::Switch:
        if (value.is_boolean()) return value.get<bool>();
        break;
    case SettingType::Number:
        if (value.is_number()) return std::clamp(value.get<double>(), setting.minimum, setting.maximum);
        break;
    case SettingType::Choice:
        if (value.is_string() && std::ranges::contains(setting.options, value.get<std::string>())) return value.get<std::string>();
        break;
    case SettingType::Keys:
    case SettingType::Text:
    case SettingType::Picture:
        if (value.is_string()) return value.get<std::string>();
        break;
    }
    return std::nullopt;
}

Json ToJson(const SettingValue& value) {
    if (const double* number = std::get_if<double>(&value); number && *number == std::floor(*number)) return static_cast<long long>(*number);
    return std::visit([](const auto& any) { return Json(any); }, value);
}

Setting ReadSetting(const Json& from) {
    constexpr std::string_view kTypes[] = {"switch", "number", "choice", "keys", "text", "picture"};
    Setting setting;
    setting.id = from.at("id"), setting.title = from.at("title"), setting.detail = from.at("detail");
    setting.isStudy = from.value("study", false);
    setting.place = from.value("place", ""), setting.canBeNone = from.value("none", false);
    const auto type = std::ranges::find(kTypes, from.at("type").get<std::string>());
    if (type == std::end(kTypes)) throw std::runtime_error(setting.id + " has an unknown type");
    setting.type = static_cast<SettingType>(type - std::begin(kTypes));
    if (setting.type == SettingType::Number) setting.minimum = from.at("minimum"), setting.maximum = from.at("maximum"), setting.step = from.at("step"), setting.unit = from.at("unit");
    if (setting.type == SettingType::Choice) setting.options = from.at("options").get<std::vector<std::string>>();
    const std::optional<SettingValue> standard = Fit(setting, from.at("default"));
    if (!standard) throw std::runtime_error(setting.id + " has a default that does not fit its type");
    setting.standard = *standard;
    return setting;
}

/// "window.title" as the way to it in the file.
Json::json_pointer PointerTo(const std::string& place) {
    std::string way = "/" + place;
    std::ranges::replace(way, '.', '/');
    return Json::json_pointer(way);
}

/// Takes the value out, and the group around it when nothing else is there.
void Remove(Json& all, const std::string& place) {
    const Json::json_pointer way = PointerTo(place);
    if (!all.contains(way)) return;
    Json& group = all[way.parent_pointer()];
    group.erase(way.back());
    if (group.empty() && !way.parent_pointer().empty()) Remove(all, place.substr(0, place.rfind('.')));
}

} // namespace

Settings& GetSettings() {
    static Settings settings;
    return settings;
}

// ─── Declaration ────────────────────────────────────────────────────────────

std::string Settings::Declare(const std::filesystem::path& defaults) {
    try {
        for (const Json& from : Json::parse(ReadFile(defaults)).at("sections")) {
            SettingSection section{from.at("title"), {}};
            for (const Json& setting : from.at("settings")) {
                section.settings.push_back(ReadSetting(setting));
                section.settings.back().isStudy |= from.value("study", false);
            }
            Declare(std::move(section));
        }
    } catch (const std::exception& problem) {
        return problem.what();
    }
    return "";
}

void Settings::Declare(SettingSection section) {
    m_sections.push_back(std::move(section));
    Apply();
}

const Setting* Settings::Find(std::string_view id) const {
    for (const SettingSection& section : m_sections)
        for (const Setting& setting : section.settings)
            if (setting.id == id) return &setting;
    return nullptr;
}

// ─── Values ─────────────────────────────────────────────────────────────────

const SettingValue& Settings::Value(std::string_view id) const {
    const auto found = m_values.find(id);
    if (found == m_values.end()) throw std::logic_error("setting not declared: " + std::string(id));
    return found->second;
}

const SettingValue& Settings::ValueIn(SettingLayer layer, const Setting& setting) const {
    if (layer == SettingLayer::Project)
        if (const auto own = layers.project.find(setting.id); own != layers.project.end()) return own->second;
    if (layer != SettingLayer::Default)
        if (const auto own = layers.editor.find(setting.id); own != layers.editor.end()) return own->second;
    return setting.standard;
}

SettingLayer Settings::Origin(std::string_view id) const { return layers.project.contains(id) ? SettingLayer::Project : layers.editor.contains(id) ? SettingLayer::Editor : SettingLayer::Default; }

int Settings::Choice(std::string_view id) const {
    const std::string& chosen = Text(id); // says so when the setting is not declared
    const std::vector<std::string>& options = Find(id)->options;
    return static_cast<int>(std::ranges::find(options, chosen) - options.begin());
}

void Settings::Apply() {
    m_applied = layers;
    m_values.clear();
    for (const SettingSection& section : m_sections)
        for (const Setting& setting : section.settings) m_values[setting.id] = ValueIn(SettingLayer::Project, setting);
    for (const auto& [id, value] : m_forced) m_values[id] = value;
    ++m_version;
}

bool Settings::Force(std::string_view assignment) {
    const size_t equal = assignment.find('=');
    if (equal == std::string_view::npos) return false;
    const Setting* setting = Find(assignment.substr(0, equal));
    if (!setting) return false;
    const std::string text(assignment.substr(equal + 1));
    Json value = Json::parse(text, nullptr, false);
    if (value.is_discarded() || setting->type == SettingType::Choice || setting->type == SettingType::Keys || setting->type == SettingType::Text || setting->type == SettingType::Picture) value = text;
    const std::optional<SettingValue> fitted = Fit(*setting, value);
    if (!fitted) return false;
    m_forced[setting->id] = *fitted;
    Apply();
    return true;
}

// ─── Files ──────────────────────────────────────────────────────────────────

void Settings::Open(const std::filesystem::path& editorFile, const std::filesystem::path& projectFile, const std::filesystem::path& gameFile) {
    m_editorFile.path = editorFile;
    m_projectFile.path = projectFile;
    m_gameFile.path = gameFile;
    for (File* file : {&m_editorFile, &m_projectFile, &m_gameFile}) Read(*file);
    Apply();
}

void Settings::Read(File& file) {
    std::error_code missing;
    file.time = std::filesystem::last_write_time(file.path, missing);
    file.problem.clear();
    file.text = missing ? "{}" : ReadFile(file.path);
    Json all;
    try {
        all = Json::parse(file.text);
        if (!all.is_object()) throw std::runtime_error("it has to be a list of names and values between { and }");
    } catch (const std::exception& problem) {
        file.problem = problem.what(); // the values from before stay in use
        WriteLog("error", "Settings", file.path.filename().string() + ": " + file.problem);
        return;
    }
    SettingValues& values = Of(LayerOf(file));
    std::erase_if(values, [&](const auto& known) { return Holds(file, *Find(known.first)); });
    const auto take = [&](const std::string& name, const Setting* setting, const Json& value) {
        const std::optional<SettingValue> fitted = setting ? Fit(*setting, value) : std::nullopt;
        if (fitted) values[setting->id] = *fitted;
        else WriteLog("warning", "Settings", std::format("{}: {} {}", file.path.filename().string(), name, setting ? "has a value that does not fit" : "is not known"));
    };
    if (&file != &m_gameFile) {
        for (const auto& [id, value] : all.items()) {
            const Setting* setting = Find(id);
            take(id, setting && Holds(file, *setting) ? setting : nullptr, value);
        }
        return;
    }
    for (const SettingSection& section : m_sections)
        for (const Setting& setting : section.settings)
            if (!setting.place.empty() && all.contains(PointerTo(setting.place))) take(setting.place, &setting, all[PointerTo(setting.place)]);
}

/// What this version does not know, or could not use, stays in the file.
void Settings::Write(File& file) {
    file.isPending = false;
    if (file.path.empty() || !file.problem.empty()) return;
    const bool isGame = &file == &m_gameFile;
    const SettingValues& values = Of(LayerOf(file));
    Json all = Json::parse(file.text);
    for (const SettingSection& section : m_sections) {
        for (const Setting& setting : section.settings) {
            if (!Holds(file, setting)) continue;
            const Json::json_pointer way = isGame ? PointerTo(setting.place) : Json::json_pointer() / setting.id;
            if (const auto value = values.find(setting.id); value != values.end()) all[way] = ToJson(value->second);
            else if (all.contains(way) && Fit(setting, all[way])) isGame ? Remove(all, setting.place) : static_cast<void>(all.erase(setting.id));
        }
    }
    file.text = all.dump(isGame ? 2 : 4) + "\n"; // each as its file is born
    if (const std::string problem = WriteWhole(file.path, file.text); !problem.empty()) WriteLog("error", "Settings", file.path.filename().string() + " could not be written: " + problem);
    std::error_code missing;
    file.time = std::filesystem::last_write_time(file.path, missing);
}

void Settings::ReadChangedFiles() {
    for (File* file : {&m_editorFile, &m_projectFile, &m_gameFile}) {
        std::error_code missing;
        if (file->path.empty() || file->isPending || std::filesystem::last_write_time(file->path, missing) == file->time) continue;
        Read(*file);
        Apply();
        ++m_reloads;
    }
}

bool Settings::HasChanged(const File& file) const {
    const auto own = [&](const SettingLayers& from) {
        SettingValues values = LayerOf(file) == SettingLayer::Project ? from.project : from.editor;
        std::erase_if(values, [&](const auto& known) { return !Holds(file, *Find(known.first)); });
        return values;
    };
    return own(layers) != own(m_applied);
}

void Settings::Update(double now, bool isIdle) {
    if (layers != m_applied) {
        for (File* file : {&m_editorFile, &m_projectFile, &m_gameFile}) file->isPending |= HasChanged(*file);
        Apply();
    }
    if (!isIdle) return;
    for (File* file : {&m_editorFile, &m_projectFile, &m_gameFile})
        if (file->isPending) Write(*file);
    if (now < m_nextLook) return;
    m_nextLook = now + kLookEvery;
    ReadChangedFiles();
}

} // namespace next
