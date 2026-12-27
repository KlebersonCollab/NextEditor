## 1. Implementation
- [x] 1.1 Session file per folder: tabs, cursors, scroll, unsaved text, panels, terminals, conversations; atomic write, at most 1 s behind
- [x] 1.2 nexteditor --restore brings the session back
- [x] 1.3 nextupdate.exe: wait, swap, start, wait for the ready signal, go back to the previous build
- [x] 1.4 Command, status bar button and control channel operation to restart into a new build
- [ ] 1.5 The agent conversation that asked for the restart continues after it
- [x] 1.6 Tests: restore, build that does not start, killed editor

## 2. Tail (docs + tests — check or waive with tailWaiver)
- [ ] 2.1 Update or create documentation covering the implementation (user-visible change: a `rulebook changelog add` fragment, never CHANGELOG.md edits)
- [x] 2.2 Write tests covering the new behavior
- [x] 2.3 Run tests and confirm they pass
