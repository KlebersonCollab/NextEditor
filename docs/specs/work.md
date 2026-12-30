# The work of a conversation is kept by the editor

Status: steps 1 and 3 of 3. The code is in `src/agent/work.h` and `Conversation::KeepWorking`. What is still to come is at the end.

A model ends its turn with work left, and nothing wakes it. The editor keeps the work, whatever model does it, and decides if a conversation may rest.

**The record**, saved with the conversation: the words that began it, the list of the model (the todos of the timeline, not a second list), reports of agents that nobody took up, how often it was told to go on, and why it rests. It lives through a restart, another process and a summary. A turn that a restart cut goes on by itself, whatever maker it is. Only the words of the person begin the counts again and take back a stop: two conversations that answer each other would never end.

**Work begins** with a tool that changes something, a command, an agent or an entry in the list. A question and its answer are no work and cost nothing.

**It may rest** when the person stopped it; a question is open (in the box, on the Board, or its last text ends with "?"); a step is checked or waits for the person; something of its own moves; its login is lost; a limit has not returned; or nothing is open. Otherwise the editor tells it to go on, 3 seconds after the last sign, with at most 5 open entries.

- **Agents**: one without a sign for `agent.keep-going-still` (5 minutes) stands still. In the middle of a tool, or from a maker that does not tell what its agents do, it has six times that, 30 minutes: a build says nothing until its end. The wait doubles with each message for nothing.
- **A command in the background** has the same 30 minutes since it last wrote, and counts only while the list has something open, or while a model without a list was not asked yet if something is left. So a silent build of 25 minutes costs no turn, and one that hangs costs one after 30 minutes, then one after 60 and one after 120.
- **A report** that came after the first answer of a turn, with no use of a tool after it, is open and is named once.
- **A model without a list** is asked once if something is left. Not Claude and not Codex: they mostly end for a good reason.
- **A request that failed** goes again after a fifth of that time, then doubled.
- **A limit**: it goes on when the plan says that the limit returned, or after an hour when nobody said when, at most twice. A message of another window that waits there goes in after that, and one that comes during the limit is refused.
- **No progress**: after 3 messages without a tool that does something, 10 without an entry less, or 50 since the person wrote, there are no more, and it stands still.

**It stands still.** The order is: 3 messages for nothing, one advice, at most 3 more, red, silence.

- **Advice**: a larger model is asked once for the same words of the person what the conversation does next (`Supervisor::AdviseWork`). Only where the steps of a smaller model are checked: a model of another company, a trusted project with `.nexteditor/steps.json`, `agent.supervisor` not off and a check left in the day. Elsewhere, and after three requests that failed, it is red at once. After the advice 3 messages without an entry less are the end, also with a tool in each. Advice that only the person can follow makes no turn: it is what the red text says.
- **Red**: a band on the Board with since when, what is open and what it said last, the tab, a card above the box, the number on the icon of the Board, and "stands still with work left" in `windows`. A click on its name on the Board goes to it. The Board reads the conversations and keeps no list of its own.
- **It ends** with words of the person, a tool that changes something, an entry less, or "Let it rest", which holds until the person writes.
- **The editor does not wake it again.** After a restart it is still red. If it stood still beside an agent, that agent ended with the restart, and the next message of the person says so. A message of another window gets its one answer, and it is red again after that.

**Kimi and Grok are told to use agents** (`ShareText` in `conversation.cpp`), because they do all the work in the main conversation by themselves: coordinate, give each part that can stand alone to a subagent, read each report, go on. Once in a conversation, in its first message that is no plain question, also when it began in an editor of before, and again only after a change of maker. A plain question is one short line that begins with a word such as "what" or "como" and ends with "?". Only in a folder with `AGENTS.md`, `CLAUDE.md`, `AGENTS.override.md` or `.rulebook`; there is no setting of its own. **Cost**: about 80 tokens once, which stay in the conversation.

**The agents of Grok** come from its own messages `_x.ai/session/update` (also without `_`, and as `session_notification`): `subagent_spawned`, `subagent_progress`, `subagent_finished`, by `subagent_id`. These names are in its manual and in its program 1.0.122; no true run was seen, so the other way to write them counts too. A progress message in which nothing more was used is no sign of life. The editor takes none while an old session is read again. It cannot stop them.

**Kimi in the background.** An agent or a command there has no result while it runs: that text goes only to the model of Kimi, and one that ends after its turn is not told at all (read in its program 2.11.1). So a tool without a result at the end of a turn goes on: its row and its line stay, `windows` counts it, and the editor asks `/tasks` after the turn and then every 15 seconds, which costs no tokens, until that list does not have it any more. Then it is "ended", because nobody tells how. That covers one that was resumed and a command that Kimi moves there by itself when its time is over. After a turn that was stopped only what the list has stays, and after a restart the list alone says what still runs. A command of Grok there comes from `task_backgrounded` and `task_completed`, with the same doubt as its agents. A program that a command starts and leaves behind is in neither, so the editor does not see it.

**The time of old lines.** When a conversation of another maker opens again, its program repeats what was said. Grok tells a time with each line (`_meta.agentTimestampMs`), and that one is shown; that it is the old one after a restart was not seen in a true run. Kimi tells none, so none is shown.

**The row of an agent** says "no sign for 7 min" after 2 minutes, in gold after 10. Not while one of its tools runs, while it waits for something of its own, or for one of Kimi, which tells only the call and the result.

**Cost**: one turn of that model for each message, about 120 new tokens and the conversation read again, mostly from the cache. The most for one that stands still: 3 turns; with advice 3, one question to the larger model with at most 2000 bytes each of the request and the answer (it counts in `agent.supervisor-most`), one turn for the advice and 3 more, so 7 turns. One that uses a tool each time and closes nothing: 10, and with advice 14. The red costs nothing. Off: `agent.keep-going`.

**To come**: the tool with which the model gives its reason.
