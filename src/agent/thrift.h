#pragma once
#include "platform/json_text.h"
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace next {

/// Only what was asked, and silence by default. A rule of the editor and no setting, for every model. About 145 tokens.
inline constexpr const char* kSilence =
    "Do exactly what the person ordered and nothing more: no other task, file, change, cleanup or study, also when it looks useful. What the order needs to be right, such as its tests, belongs to it. "
    "Write no text that the person did not ask for: nothing before, between or after tools, no account of what you did, no next steps, no offer. "
    "An order that is done gets one line, an order to stop gets one word, a question gets only its answer, as short as it can be and still whole. "
    "Always say in one line each: a failure, a risk, what was left undone, a decision that only the person can take.";
/// The same with each message of the person, because a long conversation forgets it, and an old one keeps the instructions of its first day. About 60 tokens.
inline constexpr const char* kSilenceAgain =
    "Do only what the person ordered and nothing beside it. Silence by default: only text that the person asked for, and one line for an order that is done. "
    "Still say a failure, a risk, what was left undone and what only the person can decide.";
/// For an agent when it starts. It does not see the instructions of its conversation. About 65 tokens.
inline constexpr const char* kSilenceOfAgent =
    "Do only what your brief asks and nothing beside it. Write no text beside your tools. Your report has at most 5 lines, unless your brief asks for more: the result, the files, the checks, and what failed or was left undone. "
    "Save on text, never on the work.";

/// Saves tokens of the agents without a change of their work, by what the editor answers before and after their tools.
/// The cache of an agent ends after 5 minutes without a request, and then all of its context is paid again.
class Thrift {
public:
    /// Before a command of an agent. One that may take longer than `agent.longest-wait` gets that limit: Claude Code then
    /// lets it go on in the background and the agent goes on too. Null when the command stays as it is.
    Json BeforeCommand(const std::string& agent, const Json& input) const;
    /// What to tell an agent whose context is over `agent.hand-over-at`, once, and again when it grew by a third of that. Usually empty.
    std::string TakeWord(const std::string& agent, int64_t context);

private:
    /// The context of each agent when it was told.
    std::map<std::string, int64_t> m_told;
};

/// The context from which an agent has to hand over, in tokens. 0 is never.
int64_t HandOverAt();
/// The window that Claude Code counts with when it sums a conversation up, in tokens. 0 leaves it to Claude Code. Never more than
/// the room of the model, when Claude Code does not know that by itself.
int64_t CompactAt(int64_t room = 0);

/// Where the table of models writes what it chose for each agent, without a word of the task. Empty when the settings have no folder.
std::filesystem::path ModelCounts();
/// What python/nexteditor_model.py is given: count or on, that file, and the lines of the table. Empty when the table is off.
std::vector<std::string> ModelTable();

} // namespace next
