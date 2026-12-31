#pragma once
#include "nexthost/part.h"
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>

namespace next::services {

/// Asks the window if this is the number of the button that the person just pressed there. A mod runs inside of a window, so what
/// Windows says of the program is not enough here. Without a press the call fails with `refusal`.
inline std::function<Json()> AskForPress(HostBase& host, const HostCall& call, const char* refusal) {
    struct Said {
        bool isThere = false;
        bool isPressed = false;
        std::string problem;
    };
    const auto said = std::make_shared<Said>();
    host.AskWindow(call.process, "service_press", {{"press", call.Get<std::string>("press", "")}}, [said](const Json& answer, const std::string& problem) {
        said->isThere = true, said->problem = problem;
        said->isPressed = problem.empty() && answer.is_object() && answer.value("isPressed", false);
    });
    return [said, refusal]() -> Json {
        if (!said->isThere) return {};
        if (!said->problem.empty()) throw std::runtime_error("The window could not say that its button was pressed: " + said->problem);
        if (!said->isPressed) throw std::runtime_error(refusal);
        return true;
    };
}

} // namespace next::services
