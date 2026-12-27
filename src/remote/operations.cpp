#include "remote/operations.h"
#include "app/app.h"
#include <algorithm>
#include <cctype>
#include <format>
#include <stdexcept>

namespace next {
namespace {

bool HasType(const Json& value, const std::string& type) {
    return type == "string" ? value.is_string() : type == "number" ? value.is_number() : type == "integer" ? value.is_number_integer() : type == "boolean" ? value.is_boolean()
         : type == "array" ? value.is_array() : type == "object" ? value.is_object() : value.is_null();
}

} // namespace

const std::vector<RemoteOperation>& RemoteOperations() {
    static const std::vector<RemoteOperation> operations = [] {
        std::vector<RemoteOperation> all;
        for (std::vector<RemoteOperation>& group : std::vector{EditorOperations(), SceneOperations(), MaterialOperations(), NodeOperations(), AnimationOperations(), ImportOperations(), PackageOperations(), PictureOperations(),
                                                              DocumentOperations(), SettingOperations(), EngineOperations(), WindowOperations()}) std::ranges::move(group, std::back_inserter(all));
        return all;
    }();
    return operations;
}

Json DescribeOperations() {
    Json list = Json::array();
    for (const RemoteOperation& operation : RemoteOperations()) {
        if (operation.isInternal) continue;
        Json schema = {{"type", "object"}, {"properties", Json::parse(operation.parameters)}};
        if (!operation.required.empty()) schema["required"] = operation.required;
        schema["additionalProperties"] = false;
        list.push_back({{"name", operation.name}, {"description", operation.help}, {"inputSchema", std::move(schema)}, {"readOnly", operation.effect == RemoteEffect::Reads}});
    }
    return list;
}

void CheckParameters(const RemoteOperation& operation, const Json& parameters) {
    const Json known = Json::parse(operation.parameters);
    if (!parameters.is_object()) throw std::runtime_error("The parameters have to be an object");
    std::vector<std::string> names;
    for (const auto& [name, schema] : known.items()) names.push_back(name);
    for (const auto& [name, value] : parameters.items()) {
        const auto schema = known.find(name);
        if (schema == known.end()) throw std::runtime_error(std::format("{} has no parameter {}. {}", operation.name, name, names.empty() ? "It has none" : "It has " + Listed(names)));
        if (value.is_null() || !schema->contains("type")) continue;
        const Json& type = (*schema)["type"];
        const std::vector<std::string> types = type.is_array() ? type.get<std::vector<std::string>>() : std::vector{type.get<std::string>()};
        if (std::ranges::none_of(types, [&](const std::string& each) { return HasType(value, each); })) throw std::runtime_error(std::format("{} has to be of the type {}", name, Listed(types)));
    }
    for (const std::string& name : operation.required)
        if (!parameters.contains(name) || parameters[name].is_null()) throw std::runtime_error(std::format("{} needs {}", operation.name, name));
}

// ─── Shared by the groups ───────────────────────────────────────────────────

Json MessagesSince(const App& app, long long number, LogLevel lowest, size_t limit) {
    constexpr const char* kLevels[] = {"", "WARNING ", "ERROR "};
    std::vector<std::string> lines;
    for (auto line = app.log.rbegin(); line != app.log.rend() && line->number >= number && lines.size() < limit; ++line) {
        if (line->level < lowest) continue;
        const std::string place = line->file.empty() ? "" : std::format(" ({}:{})", line->file, line->place);
        lines.push_back(std::format("{} {}{}: {}{}", line->time, kLevels[static_cast<int>(line->level)], line->source, line->text, place));
    }
    std::ranges::reverse(lines);
    return lines;
}

EntityId FindEntity(const Scene& scene, const Json& which) {
    if (which.is_number_integer()) {
        const Entity* entity = scene.Find(which.get<EntityId>());
        if (!entity) throw std::runtime_error("There is no entity " + which.dump() + ". The numbers change when the scene is read again");
        return entity->id;
    }
    if (!which.is_string()) throw std::runtime_error("An entity is chosen by its number or by its name");
    const std::string name = which.get<std::string>();
    std::vector<EntityId> found;
    for (const Entity& entity : scene.entities)
        if (entity.name == name || (name.contains(" / ") && scene.PathOf(entity.id) == name)) found.push_back(entity.id);
    if (found.empty()) throw std::runtime_error("There is no entity called " + name);
    if (found.size() == 1) return found.front();
    std::vector<std::string> numbers;
    for (const EntityId id : found) numbers.push_back(std::to_string(id));
    throw std::runtime_error(std::format("{} entities are called {}: {}. Use the number", found.size(), name, Listed(numbers)));
}

std::string Plain(std::string_view name) {
    std::string plain;
    for (const char letter : name)
        if (std::isalnum(static_cast<unsigned char>(letter))) plain += static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
    return plain;
}

std::string Listed(const std::vector<std::string>& names) {
    std::string text;
    for (size_t i = 0; i < names.size(); ++i) text += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + names[i];
    return text;
}

std::array<float, 3> ThreeNumbers(const Json& value, const std::string& name) {
    if (!value.is_array() || value.size() != 3 || !std::ranges::all_of(value, [](const Json& each) { return each.is_number(); })) throw std::runtime_error(name + " has to be a list of three numbers");
    return value.get<std::array<float, 3>>();
}

Json DescribeBox(Vec3 minimum, Vec3 maximum) {
    const auto three = [](Vec3 value) { return Json::array({ShortNumber(value.x), ShortNumber(value.y), ShortNumber(value.z)}); };
    return {{"minimum", three(minimum)}, {"maximum", three(maximum)}, {"size", three(maximum - minimum)}};
}

} // namespace next
