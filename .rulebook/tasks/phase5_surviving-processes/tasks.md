## 1. Implementation
- [x] 1.1 Keeper of a program with lines: start, attach after a number, send, end; its job ends the program when it falls (def9397; test_keep.LinesTest, test_keep.WindowTest, test_a_keeper_that_falls_ends_only_its_own_program)
- [x] 1.2 kept_process with the interface of ChildProcess, and ClaudeLink on it, behind keep.programs (def9397; test_keep.ProcessTest, test_kept_chat.KeptChatTest)
- [x] 1.3 A window that is killed and opened again shows the answer that went on meanwhile, with a permission that nobody answered (f442643; test_kept_chat.KeptChatTest, also with agents, pictures, a process that was not ready, one that was alone for too long, and a second window)
- [ ] 1.4 What a program got at its start names no window: the MCP server finds the window by its conversation, and the SSH passphrases move to the host — there: the MCP server, `nexteditor.connect()` and the guard find the window that has the conversation, also after two restarts, and never another one (test_kept_chat.KeptToolsTest, test_kept_chat.KeptRestartTest, test_guard.GuardTest: a conversation learns it once); missing only: the SSH passphrases
- [x] 1.5 The person closes a window: its programs end. Restart, change of build and crash: they go on. 2 hours without a window: they end after their answer, and the next window waits for the person (test_kept_chat.KeptRestartTest, test_kept_chat.KeptChatTest: a window and a tab that the person closes, and what ended alone)
- [ ] 1.6 Keeper of a terminal: ConPTY, the last 1 MB and the size again, tried with a program of the whole screen — there: the keeper and `KeptTerminal` (src/platform/kept_process.h), tried with a probe and a program of the whole screen (test_keep.TerminalTest, test_keep.KeptTerminalTest). Missing, part 2, in src/terminal/draw_terminal.cpp:
  - `Shell::console` is a `PseudoConsole` or a `KeptTerminal`, by `keep.programs`; the keeper is saved with the shell. A refusal comes later, in `Problem`, for example for a shell in `C:\`, where every program is in the folder: then start a `PseudoConsole`
  - After `Attach`: an empty screen of `SizeBefore`, not the saved lines, or they are there twice; no `TakeAnswers` while `WasBefore`; then `Resize`, always
  - `Leave` on a restart and a change of build, `Kill` when the person closes the terminal or the window; a second window with the same folder leaves the terminal to the first; a terminal that was alone for too long says so
  - `NEXTEDITOR` in a kept shell names the window that started it (`nexteditor.connect()`), and so do the passphrases of 1.4
- [ ] 1.7 Tests: a command and an answer survive a restart, a kill and a new build; a keeper that falls ends only its own program — open: a keeper that falls and an answer that goes on are tested with a probe (test_keep.LifeTest, test_keep.ClaudeTest); missing the same in the editor, and a command

## 2. Tail (docs + tests — check or waive with tailWaiver)
- [ ] 2.1 Update or create documentation covering the implementation (user-visible change: a `rulebook changelog add` fragment, never CHANGELOG.md edits)
- [ ] 2.2 Write tests covering the new behavior
- [ ] 2.3 Run tests and confirm they pass
