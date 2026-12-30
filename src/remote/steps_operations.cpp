#include "agent/conversation.h"
#include "app/app.h"
#include "remote/operations.h"
#include "settings/settings.h"
#include <stdexcept>

/// A smaller model hands in a finished step, and waits here for what the supervisor says. See docs/specs/supervisor.md.
namespace next {
namespace {

/// The use of the tool can come after its call.
constexpr double kLongestLook = 5;
/// Of the longest wait for an answer, the part after which the answer comes as a message.
constexpr double kPatience = 0.75;

std::optional<Json> HandIn(App& app, RemoteCall& call) {
    if (!call.notes.contains("ticket")) {
        Conversation* asker = AskerOf(app, "mcp__nexteditor__hand_in", call.parameters);
        if (!asker && call.seconds < kLongestLook) return std::nullopt;
        if (!asker) throw std::runtime_error("Only a conversation of this window hands in a step, with its own tool and not with a script");
        if (!app.supervisor.Applies(app, *asker)) throw std::runtime_error("This conversation has no steps that are checked. Go on without it");
        call.notes["ticket"] = app.supervisor.HandIn(app, *asker, call.parameters);
    }
    const int ticket = call.notes["ticket"].get<int>();
    if (const std::optional<std::string> answer = app.supervisor.TakeAnswer(ticket)) return Json(*answer);
    if (call.seconds < GetSettings().Number("remote.patience") * kPatience) return std::nullopt;
    app.supervisor.SendLater(ticket);
    return Json("It is still being checked. The answer comes as a message by itself: do not hand in again and do not wait with a command. Do what does not need it, or end your answer.");
}

} // namespace

std::vector<RemoteOperation> StepsOperations() {
    return {
        {"hand_in", "Gives a finished step to its check. The next step is refused until it is accepted. Do not say that a step is good yourself.",
         R"({"step": {"type": "string"},
             "work": {"type": "string", "description": "Folder of the piece"},
             "files": {"type": "array", "items": {"type": "string"}, "description": "In the order of the step"},
             "note": {"type": "string", "description": "What is special, short"}})",
         {"step", "work", "files"}, RemoteEffect::Reads, HandIn},
    };
}

} // namespace next
