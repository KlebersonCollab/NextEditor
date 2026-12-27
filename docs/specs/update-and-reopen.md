# Update and reopen

## Goal

Restart the editor to use a new build, and continue as if nothing had happened.

## What comes back

| State | Phase 1 | Phase 2 |
|-------|---------|---------|
| Folder, window position and size, maximized | yes | yes |
| Tabs, their order and the active one | yes | yes |
| Cursor, selection, scroll and folds of each file | yes | yes |
| Text that was not saved, including files without a name | yes | yes |
| Side bar, bottom panel, agent column and their sizes | yes | yes |
| Agent conversations, account, model and the message being typed | yes, resumed | yes |
| An agent answer that was in progress | continued with a new message | keeps running |
| Terminal: folder, shell and the text on screen | yes | yes |
| Terminal: the program that was running | no | keeps running |
| Undo history | no | yes |

Phase 2 adds `nexthost.exe`, a process without a window that owns the shells and the AI programs. The editor connects to it, so closing the editor does not close them.

## Session file

One JSON file per folder in the user profile, written to a new file and then renamed, so it is never half written. It is saved at most one second after a change and once more when the editor closes. Unsaved text goes to files of its own beside it. It holds no credentials.

## The restart

```
person, agent or command "Restart to update"
  │
  ▼
nexteditor.exe   saves the session
                 starts nextupdate.exe with its own process id, the new build and the folder
                 closes, without asking about unsaved text, because it is in the session
  │
  ▼
nextupdate.exe   waits until the editor has closed (limit: 30 s, then it stops and says why)
                 moves the current build to previous/ and puts the new one in place
                 starts nexteditor.exe --restore
                 waits for the signal "I am ready" (limit: 20 s)
  │
  ├── signal came ──► ends
  └── the editor closed or no signal ──► puts previous/ back, starts it with --restore
                                         and with the reason, which the editor shows
```

## Where a new build comes from

1. **Local build** (first): the editor sees that `zig build` made a newer program and shows "Restart to update" in the status bar. An agent can ask for the same through the control channel.
2. **GitHub release** (after the first release): download, check of the SHA-256, same swap. The person decides whether it is automatic.

## The program in use

Windows locks a running program, so the build must not write over it. `zig build` writes to `zig-out/`; the editor in use runs from its own folder (`app/current/`) and `nextupdate.exe` copies from one to the other.

## Done when

- [ ] A test opens files, types without saving, restarts, and finds the same tabs, cursors, scroll and text.
- [ ] A test gives it a build that ends at once, and the previous one comes back with the reason on the screen.
- [ ] A test kills the editor and it opens with the session of at most one second before.
- [ ] An agent conversation asks for the restart and continues after it.
