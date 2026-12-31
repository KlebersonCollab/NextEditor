#include "bar/bar_state.h"

namespace next {
namespace {

std::string TextIn(const Json& json, const char* name) { return json.value(name, std::string()); }

} // namespace

std::optional<BarState> BarStateFrom(const Json& json) {
    if (!json.is_object()) return std::nullopt;
    try {
        BarState state;
        state.opens = json.value("opens", 0LL), state.isShown = json.value("isShown", false), state.isAsked = json.value("isAsked", false);
        state.microphone = json.value("microphone", "none"), state.waiting = json.value("waiting", 0);
        state.canWrite = json.value("canWrite", false), state.problem = TextIn(json, "problem");
        for (const Json& each : json.value("projects", Json::array())) state.projects.push_back({each.value("process", 0UL), TextIn(each, "session"), TextIn(each, "project"), TextIn(each, "title"), TextIn(each, "state")});
        for (const Json& each : json.value("talk", Json::array())) state.talk.push_back({TextIn(each, "who"), TextIn(each, "text")});
        if (json.contains("question")) {
            const Json& asked = json["question"];
            state.question = {TextIn(asked, "id"), TextIn(asked, "project"), TextIn(asked, "title"), TextIn(asked, "detail"), asked.value("choices", std::vector<std::string>()), asked.value("isRisky", false), asked.value("process", 0UL), TextIn(asked, "session"), asked.value("others", 0)};
        }
        if (json.contains("order")) {
            const Json& order = json["order"];
            state.order = {TextIn(order, "id"), TextIn(order, "project"), TextIn(order, "text"), TextIn(order, "note"), order.value("needsConfirm", true), order.value("goesIn", 0)};
        }
        return state;
    } catch (const Json::exception&) {
        return std::nullopt;
    }
}

} // namespace next
