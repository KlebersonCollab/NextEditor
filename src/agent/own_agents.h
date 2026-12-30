#pragma once
#include "platform/json_text.h"
#include <cstdint>
#include <string>

namespace next {

class App;
class Conversation;

/// What a conversation is when another one started it: an agent that the editor runs, for any model. See docs/specs/own-agents.md.
struct OwnAgent {
    enum class State { Waits, Works, Done, Failed, Stopped };
    /// Id of the conversation that started it.
    std::string parent;
    std::string name;
    /// What it is told when its turn comes, empty after that: first the task, and later a message to one that was over.
    std::string next;
    State state = State::Waits;
    /// It only plans, whatever its parent may do.
    bool readsOnly = false;
    /// Its parent has the report, or needs none.
    bool isDelivered = false;
    /// How often the last request was sent again.
    int tries = 0;
    /// What it said at its end.
    std::string report;
    int64_t begun = 0;
    int64_t ended = 0;

    /// It neither works nor waits for its turn.
    bool IsOver() const { return state != State::Waits && state != State::Works; }
    Json Saved() const;
    static OwnAgent From(const Json& saved);

    // Only of this window.
    /// The mode as it was last compared with that of the parent, so that a maker who refuses one is not asked in each frame.
    std::string seenMode;
    /// Since when nothing goes on in it, by ImGui, 0 while something does.
    double quietSince = 0;
};

/// The agents of all conversations of this window. They are kept in their conversations, so this has nothing of its own.
class OwnAgents {
public:
    struct Order {
        std::string name;
        std::string task;
        /// "provider/model", "provider", or a model of the maker of the parent. Empty is that of the parent.
        std::string model;
        bool readsOnly = false;
    };
    /// If this conversation gets the tools: Kimi, Grok and each model of others in Claude Code. An agent starts no agents.
    static bool AreFor(const Conversation& chat);
    /// The one that asks, by the id that only the tools of its own process have. Throws for anybody else.
    static Conversation& ParentOf(App& app, const std::string& id);

    // What the tools do. They answer at once, and what is wrong is thrown with a text for the model.
    static Json Start(App& app, Conversation& parent, const Order& order);
    static Json Status(App& app, const Conversation& parent, const std::string& id);
    static Json Tell(App& app, const Conversation& parent, const std::string& id, const std::string& text);
    /// All of them for an empty id.
    static Json Stop(App& app, const Conversation& parent, const std::string& id);

    /// Starts those whose turn it is, sees their end and gives the report to the parent. Once in each frame.
    static void Update(App& app);
    /// The rules of an answer without those that change the mode: a yes to an agent never gives it more than its parent has.
    static Json RulesFor(const Json& rules);
    /// If it is held to a plan, by its order or because its parent plans.
    static bool OnlyPlans(App& app, const Conversation& agent);
    /// If a report still comes to this conversation, which then does not have to be told to go on.
    static bool AreAtWork(App& app, const Conversation& parent);
    /// What the parent did not hear yet and is not woken for: the agents that the person stopped. It goes with its next message.
    static std::string TakeStopped(App& app, const Conversation& parent);
};

} // namespace next
