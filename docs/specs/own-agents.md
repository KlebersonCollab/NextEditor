# Agents that belong to the editor, for any model

Status: the tools, the report and the queue are built (`agent/own_agents`, `remote/agent_operations.cpp`). So are the rows, closing and reopening the parent, and going on after a restart. Not yet: the report in the row, the text for Kimi and Grok, Claude Code without its own agents, and steps 3 to 5. From reading the code; what was not tried is marked (?).

Today each maker runs its own agents and tells of them in its own way, or not at all. Here the editor runs them: the model asks with a tool, and the editor starts, shows, keeps, resumes and stops the agent, and delivers its report. First for Kimi, Grok and MiniMax.

## An agent is a conversation

An agent is a normal `Conversation` in `m_tabs`, with a parent (`m_parent`) and no open document. Anything smaller would build resuming, limits, questions, tokens and stopping again.

- **There already:** `OpenHelper` opens one without taking the focus; `Saved`/`Restore` bring it back after a restart; `Relay`/`SendRelayed` deliver and wake; its `Id()` (`m_id`) ties it to its parent. `m_briefId` cannot: a fork and a handoff copy it. The same id, which only the server of that conversation has, proves who called.
- **Not `m_isHelper`:** that belongs to the steps of the supervisor and switches `KeepWorking` off, the return of a limit too.
- **Rows in the panel** are worked out from the tabs and not written in the timeline of the parent, which ends the rows it does not know. `FollowTabs` leaves agents out. `OwnAgents::RowsOf` gives the rows: those that work or wait, and for 5 minutes those that ended. Kimi tells no tokens of input and output, so its row says how full the context is. A click opens the agent in a tab, and closing that tab leaves it at work.

## Tools

| Name | Fields | Answer |
|---|---|---|
| `agent_start` | `name`, `task`, `read_only?`, `model?` | `{id, state}` at once, and "end your turn; the report comes by itself" |
| `agent_status` | `id?` | state, last sign, tokens; with `id` the report, which then counts as delivered |
| `agent_message` | `id`, `text` | delivered or queued; wakes one that is done |
| `agent_stop` | `id` or `all` | state |

- No tool waits: how long Kimi and Grok let a tool run is not known.
- A parent that rests gets the report as a new turn. A parent at work reads it in between (Claude Code) or at the end of its turn (ACP).
- The report is the last text, cut at about 6,000 letters; `agent_status` gives the rest.
- The effect is `Reads`, as for `hand_in`, or each start becomes a question. The names go in `ALSO_FOR_OTHERS`.
- `AskerOf` takes the first of two equal requests, so `m_id` goes in the environment of the MCP server.

## Makers

| Maker | How |
|---|---|
| Kimi, Grok | The text of `ShareText` names these tools. No switch found for their own agents (?), so both exist side by side |
| MiniMax | Deny `Agent` in the arguments or settings of Claude Code (?) |
| Claude | Keeps its own; these tools are not listed for it, by the filter of `hand_in` |
| OpenCode | The rule `task` can deny its own |
| Codex | Does not get the server of the editor yet |

## Rights

- The mode is that of the parent and follows it when it becomes stricter. `read_only` is `plan`. A mode that another maker does not know becomes `default`.
- A yes never changes the mode of an agent: `setMode` is taken out of its rules, for the buttons and in `Allow`. One that only plans gets a no when it wants to leave its plan, and one with `read_only` whose maker does not take `plan` is ended as failed.
- A question shows as a gold row in the parent. Same folder as the parent; the folder has to be trusted, whatever maker.
- An agent starts no agents: the editor refuses and does not list the tools. Only the parent hands in a step.
- `agent.most-agents` counts per window; the rest waits in a queue.

## Cost

A new process, the directives read again and no shared cache. Agents of the makers open a context of their own too; the difference is measured in step 1 with `Assistant::Tokens`. Kept low by: no `ShareText`, no made title, a cut report, a process that ends when done, and `agent_message` to one that knows the matter.

## Sign of life

The conversation of the agent shows its texts and tools, for any maker. In a long command: children and CPU, from the table of the guard; that proves it runs, not that it gets on.

## When something falls

| Case | Effect |
|---|---|
| Program dies | Tried 3 times, then the report "failed" with the last text |
| Editor restarts | Comes back with the parent and goes on; for ACP and MiniMax the step in hand is lost, as they have no keeper. Without a session it begins again. One that is over starts no program. When the person closed the window, it is stopped |
| Account changes | Follows the parent; if the session is not found there, the task and `BuildHandoff` are sent again |
| Limit | Waits for its return, tells the parent once, starts nothing new on that plan |
| Parent closed | Stops, leaves the tabs, and comes back stopped when the person opens the closed parent again. The parent reads of it with its next message |
| Person stops it | Works for Kimi and Grok too; does not wake the parent |

`KeepWorking` keeps the limit and the retry for agents, without telling them to go on.

## Steps

1. Four tools, report, resuming, rows, ceiling, `setMode` closed: Kimi, Grok, MiniMax. About 500 lines, in a new `remote/agent_operations.cpp` and the conversation. This alone gives most of the use.
2. The question in the parent, stop all, the queue in sight. About 200 lines.
3. Change of account and limit. About 150.
4. CPU of the children in the row. About 120.
5. Codex and OpenCode. About 150 (?).

Tests with `fake_acp.py` and `fake_claude.py`: start, end the turn, the report wakes; a restart in the middle; one over the ceiling waits; an agent that starts an agent; `setMode` refused. Then once with the true Kimi and Grok: a fake that answers sooner than the true program hides the fault.

It replaces `ShareText`. `TakeSubagent` and `/tasks` stay as long as makers run agents of their own.

## Decisions of the owner (2026-12-30)

1. Claude keeps its own agents. Look at it again after step 1 was measured.
2. An agent uses the model and account of its parent. Others only from a list in Settings that the person fills; it is empty at first.
3. `agent.most-agents` is 4 in a window, and at most 8.
