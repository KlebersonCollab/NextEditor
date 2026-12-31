#pragma once
#include "platform/process.h"
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace next {

class App;
class Assistant;
class Conversation;
struct GivenServer;

/// The part of the page of the MCP servers that a conversation with an agent of another maker has: the servers of Claude Code here, which the
/// person turns on for those agents. See docs/specs/mcp-servers.md.
class GivenList {
public:
    struct Change {
        std::string news;
        /// The process that runs has to start again to have it.
        bool needsStart = false;
    };

    static bool IsFor(const Conversation& tab);
    /// Reads the files again. The page does so when it opens.
    void Look() { m_place.clear(); }
    /// In every frame that shows the page of such a conversation.
    void Update(App& app, Assistant& assistant);
    /// What the person changed in this frame.
    std::optional<Change> Draw(Assistant& assistant);
    /// As a JSON list, for the checks.
    std::string State() const;

private:
    struct Line {
        std::string name, scope, mark;
        /// The program and its arguments, or the address, without what looks like a key.
        std::string starts;
        /// Why it is not for other agents.
        std::string problem;
        /// Why it would not start now.
        std::string lacks;
        /// What the person reads of it.
        std::string state;
    };

    void Take(const std::string& text);
    std::optional<Change> DrawOne(Assistant& assistant, Line& line, const std::vector<GivenServer>& given);
    std::optional<Change> DrawLost(Assistant& assistant, const GivenServer& server);

    ChildProcess m_reader;
    bool m_isReading = false;
    double m_until = 0;
    std::string m_text, m_problem;
    /// Folder and file that the list is of. Empty when it has to be read.
    std::string m_place;
    std::string m_config, m_folder;
    std::vector<Line> m_lines;
    /// The scopes whose file could not be read.
    std::set<std::string> m_isUnread;
};

} // namespace next
