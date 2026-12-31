#include "agent/conversation.h"
#include "app/app.h"
#include "remote/operations.h"
#include "settings/settings.h"
#include <algorithm>
#include <cctype>
#include <stdexcept>

/// Before a tool of a server that the person gave to an agent runs, python/nexteditor_given.py asks here. See docs/specs/mcp-servers.md.
namespace next {
namespace {

/// Of the longest wait for an answer, the part after which the answer comes as a message.
constexpr double kPatience = 0.75;
/// OpenCode gives a tool up after 30 seconds, and the others wait longer.
constexpr double kPatienceOfAgents = 25;
constexpr size_t kLongestName = 128;

bool IsName(const std::string& name) {
    return !name.empty() && name.size() <= kLongestName && std::ranges::all_of(name, [](unsigned char letter) { return std::isalnum(letter) || letter == '_' || letter == '-' || letter == '.'; });
}

std::optional<Json> CallServer(App& app, RemoteCall& call) {
    const auto tab = std::ranges::find_if(app.chat.Tabs(), [&](const auto& each) { return !call.conversation.empty() && each->Id() == call.conversation; });
    if (tab == app.chat.Tabs().end()) throw std::runtime_error("This server works only for an agent that this window started, and its conversation is not open any more");
    Conversation& chat = **tab;
    if (!call.notes.contains("question")) {
        const std::string server = call.Get<std::string>("server", ""), tool = call.Get<std::string>("tool", "");
        if (!IsName(server) || !IsName(tool)) throw std::runtime_error("The call has no right name");
        const std::string question = chat.UseServer(app, server, tool, call.parameters["input"]);
        if (question.empty()) return Json(true);
        call.notes["question"] = question;
    }
    const std::string question = call.notes["question"].get<std::string>();
    if (chat.HasYes(question)) return Json(true);
    if (call.seconds < std::min(GetSettings().Number("remote.patience") * kPatience, kPatienceOfAgents)) return std::nullopt;
    chat.AnswerLater(question);
    throw std::runtime_error("The person was asked and did not answer yet, so nothing was done. Do not call again and do not wait with a command: when they say yes, a message tells you. Without one it was a no. Do what does not need it, or end your answer.");
}

} // namespace

std::vector<RemoteOperation> ServerOperations() {
    return {
        {"server_call", "If a tool of a server that the person gave to this conversation may run now.",
         R"({"server": {"type": "string"},
             "tool": {"type": "string"},
             "input": {"type": "object"}})",
         {"server", "tool", "input"}, RemoteEffect::Reads, CallServer, true},
    };
}

} // namespace next
