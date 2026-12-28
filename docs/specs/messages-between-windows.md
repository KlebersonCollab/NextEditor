# Messages between windows

## Goal

A conversation with Claude in one window of the editor talks to a conversation in the window of another project, such as "continue from where you left off" to one whose Claude is off. The other window is one of this editor, or of UzEditor, the editor of a game engine.

## Tools

They are operations of the editor, so an agent has them as tools of the MCP server `nexteditor`, and a script as methods of the module `nexteditor`.

| Operation | Does |
|-----------|------|
| `windows` | `this` and `others`: editor (`NextEditor` or `UzEditor`), project, folder, process, and for each conversation title, session, name of the account and state |
| `send_message(folder, text, session, editor)` | Gives a message to the active conversation of that window, or to the one of the `session`. `editor` is only for when both editors have that folder open. Answers to whom it was delivered |

```python
ed = nexteditor.connect()
ed.windows()["others"]
ed.send_message(folder="G:/Projects/Other", text="Continue from where you left off")
```

| State | Means |
|-------|-------|
| `idle` | Nothing is being done. Its Claude may be off |
| `working` | In the middle of an answer. A message is read as soon as Claude can |
| `interrupted` | The editor closed in the middle of the work, or the last request ended with a problem |
| `waits for the person` | A question or a permission is open. No message goes in |
| `stopped at the limit of the account` | The person chooses how it goes on. No message goes in |

## What the other side sees

- Claude gets a text that begins with "Another Claude session sent this, from the window of the project ...". It says that the person did not write it and that it is no approval.
- On the screen it is an entry of the work with the name of the project, and never a message of the person. After a restart it is the same, also when Claude Code wrote it in one record with a message of the person.
- A message that was not read when the editor closed goes out at the next start of that window.

The window that sends writes the project and the folder. The one that gets it takes messages only from a process of an editor, so a script cannot bring one with another origin.

## Which program is an editor

Windows says which process is at the other end of the pipe. It is an editor when it has the pipe of one, with its own number, and its program has the name of that same editor. Big and small letters are the same.

| Editor | Pipe | Program |
|--------|------|---------|
| `NextEditor` | `NextEditor-<process>` | `nexteditor.exe`, or `nexteditor_` and more, for another build |
| `UzEditor` | `UzEngine-Editor-<process>` | `uzeditor.exe`, or `uzeditor_` and more |

What is not an editor is not in `windows` either, so it gets no message. This stops scripts and the tools of agents. It does not stop a program of the same user that copies the name and the pipe of an editor: such a program can already do all that the user can.

## Limits

| Limit | Why |
|-------|-----|
| Both folders are in the list of folders that the person trusts. Each editor has its own list: between NextEditor and UzEditor, each one looks for its own folder, when it sends and when it gets | A project from elsewhere does not give orders to another one. A folder gets there when the person answers the question about its settings of Claude Code |
| The setting `agent.messages`, on by default, in both windows | Only the person changes the settings of the agent |
| 6 messages between two windows until the person writes in one of them | Two agents do not answer each other forever. A restart of both begins the count again. Two editors with the same folder are two windows |
| 20000 bytes, in both windows | The rest goes in a file |
| `window_input` still refuses the panel of the agent | A message always says where it is from |

Each window writes one line in its log, with the other project and without the text.

## How it works

`send_message` asks every editor that listens for its internal operation `conversations`, off the thread of the window, and gives the message to the internal operation `take_message` of the right one. UzEditor has the same operations with the same parameters. An editor refuses parameters that it does not know, so a new one here breaks the older editors on the other side. An editor from before these operations is in the list with `takesNoMessages`. A hidden editor and the windows of the person do not see each other.
