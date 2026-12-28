#include "remote/parameters.h"
#include <format>
#include <stdexcept>

namespace next {
namespace {

bool HasType(const Json& value, const std::string& type) {
    return type == "string" ? value.is_string() : type == "number" ? value.is_number() : type == "integer" ? value.is_number_integer() : type == "boolean" ? value.is_boolean()
         : type == "array" ? value.is_array() : type == "object" ? value.is_object() : value.is_null();
}

} // namespace

void CheckParameters(const std::string& operation, const char* properties, const std::vector<std::string>& required, const Json& parameters) {
    const Json known = Json::parse(properties);
    if (!parameters.is_object()) throw std::runtime_error("The parameters have to be an object");
    std::vector<std::string> names;
    for (const auto& [name, schema] : known.items()) names.push_back(name);
    for (const auto& [name, value] : parameters.items()) {
        const auto schema = known.find(name);
        if (schema == known.end()) throw std::runtime_error(std::format("{} has no parameter {}. {}", operation, name, names.empty() ? "It has none" : "It has " + Listed(names)));
        if (value.is_null() || !schema->contains("type")) continue;
        const Json& type = (*schema)["type"];
        std::vector<std::string> types;
        if (type.is_array()) types = type.get<std::vector<std::string>>();
        else types.push_back(type.get<std::string>());
        bool isRight = false;
        for (const std::string& each : types) isRight = isRight || HasType(value, each);
        if (!isRight) throw std::runtime_error(std::format("{} has to be of the type {}", name, Listed(types)));
    }
    for (const std::string& name : required)
        if (!parameters.contains(name) || parameters[name].is_null()) throw std::runtime_error(std::format("{} needs {}", operation, name));
}

Json DescribeOperation(const char* name, const char* help, const char* parameters, const std::vector<std::string>& required, bool isReading) {
    Json schema = {{"type", "object"}, {"properties", Json::parse(parameters)}};
    if (!required.empty()) schema["required"] = required;
    schema["additionalProperties"] = false;
    return {{"name", name}, {"description", help}, {"inputSchema", std::move(schema)}, {"readOnly", isReading}};
}

std::string Listed(const std::vector<std::string>& names) {
    std::string text;
    for (size_t i = 0; i < names.size(); ++i) text += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + names[i];
    return text;
}

} // namespace next
