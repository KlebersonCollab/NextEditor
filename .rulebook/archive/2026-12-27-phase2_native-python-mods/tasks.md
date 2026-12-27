## 1. Implementation
- [x] 1.1 Decision 0006 and docs/specs/mods.md
- [x] 1.2 CPython ships with the editor, pinned by version and hash in the build
- [x] 1.3 Mods load from the user and from the folder, with permission for the folder
- [x] 1.4 API: commands, panels drawn each frame, events, operations of the editor, state that survives a reload
- [x] 1.5 Reload in the frame after the save; a version with an error leaves the one before running and says file and line
- [x] 1.6 A mod that never ends is interrupted, and the editor goes on
- [x] 1.7 Tests with a hidden editor

## 2. Tail (docs + tests — check or waive with tailWaiver)
- [x] 2.1 Update or create documentation covering the implementation (user-visible change: a `rulebook changelog add` fragment, never CHANGELOG.md edits)
- [x] 2.2 Write tests covering the new behavior
- [x] 2.3 Run tests and confirm they pass
