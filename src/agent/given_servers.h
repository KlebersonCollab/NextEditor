#pragma once
#include "platform/json_text.h"
#include <compare>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace next {

/// A server of Claude Code that the person turned on for the agents of the other makers. See docs/specs/mcp-servers.md.
struct GivenServer {
    std::string name;
    /// "local", "project" or "user", as Claude Code calls the place where it is written.
    std::string scope;
    /// The .claude.json of the account that has it.
    std::string config;
    /// Its project. Empty for one of the person, which is for every folder.
    std::string folder;
    /// What it was when the person turned it on, from python/nexteditor_given.py. One that changed after that does not start.
    std::string mark;

    auto operator<=>(const GivenServer&) const = default;
    /// The same one, also after it changed.
    bool IsSame(const GivenServer& other) const { return name == other.name && scope == other.scope && config == other.config && folder == other.folder; }
};

std::set<GivenServer> GivenFrom(const Json& saved);
Json SavedGiven(const std::set<GivenServer>& servers);
/// For the file that all windows write: only what changed here since `before` goes over what is there, so that one that was turned off stays off.
std::set<GivenServer> MergedGiven(std::set<GivenServer> there, const std::set<GivenServer>& before, const std::set<GivenServer>& now);
/// Those of this folder, one for each name, the nearest one as in Claude Code.
std::vector<GivenServer> GivenIn(const std::set<GivenServer>& servers, std::string_view folder);

/// What the person said about the tools of those servers, in one conversation.
class ServerUses {
public:
    struct Use {
        GivenServer server;
        std::string tool;
        Json input;

        /// As Claude Code names it, which the lock of the steps knows.
        std::string Name() const { return "mcp__" + server.name + "__" + tool; }
    };
    struct Answer {
        bool isYes = false;
        std::string words;
    };

    /// The agent asked about a use of a tool by itself and the person allowed it. If that was one of a server, the person is not asked again.
    void Keep(const std::string& tool, const Json& input) { m_yeses.push_back({tool, input, false}); }
    /// The person allowed this one already, once or for the session.
    bool TakeYes(const Use& use);
    /// The name of the question about this use.
    std::string Ask(Use use);
    /// Of a question that is open.
    const Use* Asked(const std::string& question) const;
    /// The answer of the person, once. Nothing before it is there.
    std::optional<Answer> Take(const std::string& question);
    void Forget(const std::string& question) { m_asked.erase(question); }
    /// Nobody waits for this answer any more, so the agent hears of it by a message.
    void AnswerLater(const std::string& question);
    void Say(const std::string& question, Answer answer, bool isForSession);
    /// What to tell the agent of late answers.
    std::vector<std::string> TakeNews();
    void EndTurn();

private:
    struct Yes {
        std::string tool;
        Json input;
        /// The agent was told that it can call again, which it does in its next turn.
        bool isLate = false;
    };
    struct Open {
        Use use;
        std::optional<Answer> answer;
        bool isLate = false;
    };
    std::vector<Yes> m_yeses;
    std::map<std::string, Open> m_asked;
    /// The tools that need no question in this session, with the server as it was.
    std::set<std::pair<GivenServer, std::string>> m_free;
    std::vector<std::string> m_news;
    int m_number = 0;
};

} // namespace next
