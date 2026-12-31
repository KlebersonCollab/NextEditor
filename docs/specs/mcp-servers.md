# MCP servers of a conversation

The page *MCP servers* (`/mcp`, or the menu of a conversation) lists the servers that Claude Code has for this conversation, with the
state of each. There a person turns one off or on, connects it again, adds one and removes one. Code: `src/agent/servers_page.*`.

## Who writes
Claude Code does, with `claude mcp add-json` and `claude mcp remove`, in the folder of the project and for the account of the
conversation. The editor writes none of its files. A server is for the person in this project (`local`), for everyone in it
(`project`, the file `.mcp.json`), or for all projects of the person (`user`). Only servers of these three can be removed here.

## Keys
- The values of variables and headers can be keys. The whole server goes to the program through its input (`add-json NAME -`), because
  other programs can read a command line. `claude mcp add` with `-e` or `-H` would show them there, so it is not used.
- They are typed in hidden fields. A crash report clears them, the form is wiped when it is sent or left, and they are taken out of an
  error of Claude Code. No log and no state of a check has them.
- Claude Code keeps them as plain text in its own file. For `.mcp.json`, which other people get, the page asks for `${NAME}` instead.
- A server is a program that starts by itself, so only the person adds or removes one: the buttons are off while an agent uses the
  window, and no agent uses or photographs the window while the form is open.

## When a change counts
A process of Claude Code does not learn of a server that was added after its start (tried with 2.1.337: `mcp_reconnect` answers "Server
not found"). A new conversation starts its process again by itself, which costs nothing. One with messages keeps its servers, and the
page offers to start it again and says the price: its next message is read with all that was said, without the price of the cache.
The list itself, and a server that still connects, cost no tokens.

## The agents of other makers
In a conversation with one of them (every provider but Claude and Antigravity) the page has a part *Servers of Claude Code*
(`src/agent/given_list.*`). It lists the servers that Claude Code has here, for the account in use, and each is off until the person
turns it on. Then the agents of other makers get it, in the project of that server or in all projects.

- **The agent never gets the server, only a bridge** (`python/nexteditor_given.py`), which reads the server from the file of Claude Code
  and starts it or speaks http with it. So no key goes to the agent, to a command line or to a log. The page hides in the arguments what
  looks like a key. The editor keeps the name, the scope, the file, the folder and a mark of the definition (`given` in `assistant.json`).
- **Each use asks the person**, whatever the agent asks by itself. A yes to the question of the agent for the same tool and input counts
  for the bridge too. The mode that never asks lets it run, the mode plan refuses it.
- **A change turns it off**: when the program, the arguments, the address or the names of the variables are not those that were turned on,
  the bridge does not start it, and the page shows *changed* with *Turn on again*. For `.mcp.json`, which others change, the values count too.
- **It cannot**: a server of the type `sse`, one with `headersHelper` and one with an incomplete definition say so and have no button that
  works. One whose program or variable is missing says that, and can be turned on.
- One that Claude Code forgot, or that is of another account, stays on the list until it is turned off.
- An agent that runs gets a new one *from the next start*. The page offers that start and says its price. It never comes by itself after
  something was said. One that is turned off counts at once, also in other windows.
- Only the person turns one on or off: an agent cannot use the panel of a conversation, and the buttons are off while one uses the window.

Codex gets them through the settings of its thread (`config.mcp_servers`), under the name `nexteditor_<name>`, and not the server of the
editor itself, so the page does not list that one for Codex. See [0003](../decisions/0003-agent-providers.md).

### What it costs
- The page, the list and the question cost no tokens.
- A server that is on adds its tools to **every request** of these agents, also when it is not used. That is why each is off at first, and
  the page says it.
- The answer to a question goes back as the result of the tool, in the same request. After 25 seconds (or three quarters of
  `remote.patience`, when that is less) the agent hears that nobody answered. A yes after that is one message, so one more request; so is
  a no with words. A plain no then costs nothing.
- *Start this one again* makes the next message read all that was said again, without the price of the cache. A turned-on server alone
  never does.

## Checks
`tests/test_mcp_page.py`, with `tests/fake_mcp.py` in the place of `claude mcp`; `GivenPageTest` there is the part for other makers.
`tests/test_given_to_agents.py` has who gets a server and who says yes, `tests/test_given_servers.py` the bridge.
