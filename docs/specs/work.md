# The work of a conversation is kept by the editor

Status: step 1 of 3. The code is in `src/agent/work.h` and `Conversation::KeepWorking`. What is still to come is at the end.

A model ends its turn with work left, and nothing wakes it. The editor keeps the work, whatever model does it, and decides if a conversation may rest.

**The record**, saved with the conversation: the words that began it, the list of the model (the todos of the timeline, not a second list), reports of agents that nobody took up, how often it was told to go on, and why it rests. It lives through a restart, another process and a summary. A turn that a restart cut goes on by itself, whatever maker it is. Only the words of the person begin the counts again and take back a stop: two conversations that answer each other would never end.

**Work begins** with a tool that changes something, a command, an agent or an entry in the list. A question and its answer are no work and cost nothing.

**It may rest** when the person stopped it; a question is open (in the box, on the Board, or its last text ends with "?"); a step is checked or waits for the person; something of its own moves; its login is lost; a limit has not returned; or nothing is open. Otherwise the editor tells it to go on, 3 seconds after the last sign, with at most 5 open entries.

- **Agents**: one without a sign for `agent.keep-going-still` (5 minutes) stands still. In the middle of a tool, or from a maker that does not tell what its agents do, it has six times that, 30 minutes: a build says nothing until its end. The wait doubles with each message for nothing.
- **A command in the background** has the same 30 minutes since it last wrote, and counts only while the list has something open. So a silent build of 25 minutes costs no turn, and one that hangs costs one after 30 minutes, then one after 60 and one after 120.
- **A report** that came after the first answer of a turn, with no use of a tool after it, is open and is named once.
- **A model without a list** is asked once if something is left. Not Claude and not Codex: they mostly end for a good reason.
- **A request that failed** goes again after a fifth of that time, then doubled.
- **A limit**: it goes on when the plan says that the limit returned, or after an hour when nobody said when, at most twice. A message of another window that waits there goes in after that, and one that comes during the limit is refused.
- **No progress**: after 3 messages without a tool that does something, 10 without an entry less, or 50 since the person wrote, there are no more, and the conversation says "Stopped with work left".

**Cost**: one turn of that model for each message, about 120 new tokens and the conversation read again, mostly from the cache. Off: `agent.keep-going`.

**To come**: the tool with which the model gives its reason; a larger model asked when nothing moves, the Board and the panel in red, "Let it rest".
