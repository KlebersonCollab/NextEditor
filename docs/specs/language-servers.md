# Language servers

A language server is a program that knows one language, such as `clangd` for C++. The editor gives it the open files, and it answers with errors, and later with completion and definitions. They talk in the Language Server Protocol, over the standard input and output of the server.

State: the errors work, tried with a server of the tests (`tests/test_lsp.py`). Completion, definitions, references, rename and format are not written yet, and no real server was tried. The checklist is `.rulebook/tasks/phase5_language-servers/tasks.md`.

## What a person sees

- **In the text:** a line under the exact letters of an error (red), a warning (gold) or a hint (blue). An error or warning also has its message after the line, as the check of Python has now. The mouse over the letters shows the message and who says it.
- **In the Problems tab:** the same, together with what the check of Python, plugins and mods find, by line. A click goes there. The status bar counts errors, and warnings when there are some.
- **When a server does not run**, the Problems tab says why in one line: it is not installed, the folder is not trusted, or it ended and what it said last. For a folder without trust, a button asks the question.
- **Language Servers: Restart** in the command palette starts them again.

## When a server runs

All of these are needed:

1. The switch of language servers in the settings is on.
2. A file of its language is open, has its text on the screen of this window or had it, and is inside of the open folder.
3. The person trusts the folder: `Assistant::IsTrusted()`, the same yes that conversations use.
4. The program is on the computer. The editor looks in PATH and downloads nothing.

It ends when no file of its language was open for 30 seconds, when the switch goes off, and with the window.

## Safety

- A server reads what the project says, and some run programs that it names, so nothing starts before the yes of the person.
- **Which program it is comes only from the settings of the person** (`userOnly`), never from the ones of a folder, and `set_settings` refuses to change it for agents, mods and scripts.
- It runs in the folder of the person in Windows (`HomeOfUser`), so that a program in the project with the name of a usual one is not taken. The project goes in `rootUri`.
- It gets no right to change files: `workspace/applyEdit` is answered with no.
- A server and what it starts are in a job of Windows that ends with the window, however the window ends.

## Limits

| What | Limit | After it |
|---|---|---|
| File that is given to a server | 1 MB | The server does not get it |
| Problems of a file | 1000 | The rest is left out |
| One message | 32 MB | The server is ended |
| Text that is not a message, before one | 64 KB | The server is ended |
| Messages in 10 seconds | 50 000 | The server is ended: it says too much |
| Answer to `initialize` | 60 s | The server is ended |
| Answer to `shutdown` | 3 s | The server is ended |
| Falls | 4 in 3 minutes, with 1, 5 and 25 seconds before the next start | It stays off until the command or a change of the setting |

Only files that are open in the editor have problems. A server that tells about others is not heard.

## Decisions

- **Nothing waits in the thread of the window.** Looking for the program, starting it, reading, writing and making or reading JSON are in other threads. They sleep in Windows while nothing comes, so an idle server costs the editor no processor.
- **Positions are UTF-16**, the one unit that every server knows. A buffer counts bytes, so `src/lsp/protocol.*` translates with the text of the line.
- **A server gets the text as the buffer has it**, with spaces in the place of tabs. So its places are places of the buffer.
- **Each change sends the whole text**, 200 ms after the last key or at once before a question. With files up to 1 MB this is simpler than parts, and every server takes it.
- **Its errors stay with their lines** while the person types: they move when lines come or go above them, until the server answers.
- **The check of Python in the editor stays.** Its error is left out when the server has one in the same line.
- **A server runs below the usual priority**, and so do its children, so that an index does not slow the typing.

## Cost

Off, the only cost is one look at a setting in each frame. No conversation gets anything of this by itself, so it costs no tokens. An agent that asks for the text of a file (`code`) gets its errors and warnings with it, at most 20 of them and then how many more there are.
