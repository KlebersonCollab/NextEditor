# 0005. A second program updates and reopens the editor

**Status:** accepted, 2026-12-27

## Context

The author will use NextEditor to build NextEditor, so it restarts many times a day. Windows does not let a running program be replaced, and an agent inside the editor may be the one asking for the restart.

## Decision

`nextupdate.exe` is a small program with no interface library. It waits for the editor to close, swaps the build, opens the editor again and goes back to the previous build if the new one does not start.

The editor saves its session all the time, not only when it closes, so a crash also comes back.

## Reasons

- Somebody has to be alive while the editor is not.
- A small program that rarely changes is the safe place for the way back.

## Cost

Programs started by the editor (shells and AIs) stop with it. Their text and conversations come back, but a command that was running does not. Phase 2 of the [spec](../specs/update-and-reopen.md) moves them to a process that survives the restart.
