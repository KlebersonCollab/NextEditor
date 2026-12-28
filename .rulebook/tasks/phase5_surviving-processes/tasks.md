## 1. Implementation
- [ ] 1.1 Keeper of a program with lines: start, attach after a number, send, end; its job ends the program when it falls
- [ ] 1.2 kept_process with the interface of ChildProcess, and ClaudeLink on it, behind keep.programs
- [ ] 1.3 A window that is killed and opened again shows the answer that went on meanwhile, with a permission that nobody answered (first thing to see)
- [ ] 1.4 What a program got at its start names no window: the MCP server finds the window by its folder, and the SSH passphrases move to the host
- [ ] 1.5 The person closes a window: its programs end. Restart, change of build and crash: they go on. 2 hours without a window: they end after their answer
- [ ] 1.6 Keeper of a terminal: ConPTY, the last 1 MB and the size again, tried with a program of the whole screen
- [ ] 1.7 Tests: a command and an answer survive a restart, a kill and a new build; a keeper that falls ends only its own program

## 2. Tail (docs + tests — check or waive with tailWaiver)
- [ ] 2.1 Update or create documentation covering the implementation (user-visible change: a `rulebook changelog add` fragment, never CHANGELOG.md edits)
- [ ] 2.2 Write tests covering the new behavior
- [ ] 2.3 Run tests and confirm they pass
