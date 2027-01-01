#pragma once
#include "platform/json_text.h"
#include <functional>
#include <string>

namespace next {

/// Something that is asked once more before it is done.
struct TeamQuestion {
    std::string text, detail;
    const char* icon = "";
    const char* yes = "";
    const char* operation = "";
    Json parameters = Json::object();
    /// Gets the answer of the host when it is no error.
    std::function<void(const Json& answer)> then = {};
};

} // namespace next
