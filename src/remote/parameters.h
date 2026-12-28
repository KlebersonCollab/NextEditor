#pragma once
#include "platform/json_text.h"
#include <string>
#include <vector>

namespace next {

/// Throws when a parameter of the operation `name` is unknown, missing or of another type. `known` are its properties, in the
/// form of JSON Schema.
void CheckParameters(const std::string& name, const char* known, const std::vector<std::string>& required, const Json& parameters);
/// An operation for the programs outside: name, description, schema of the input, and if it only reads.
Json DescribeOperation(const char* name, const char* help, const char* parameters, const std::vector<std::string>& required, bool isReading);
/// "a, b and c", for a message that lists what can be used.
std::string Listed(const std::vector<std::string>& names);

} // namespace next
