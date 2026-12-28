## 1. Implementation
- [ ] 1.1 The board as a tab, with the look of the mod: the band of what waits for the person, the box with ready answers and a field, the agents with their faces, the queue (first thing to see, picture at 100% and 200%)
- [ ] 1.2 The agents at work come from the editor by themselves, for all conversations of the window, and cost no tokens
- [ ] 1.3 A tool board in the MCP server: waiting (id, text, detail, options, what to look at), queue, and lines of its own such as numbers; it changes only what is given, and is kept by project outside of the project folder
- [ ] 1.4 An answer goes to the conversation that asked, as words of the person, together with others of the same moment; a conversation at work reads it without a new turn. An answer can be changed
- [ ] 1.5 Only the person answers: no tool, no mod and no window_input can press an answer, with a test for each
- [ ] 1.6 What it costs is in the spec: bytes of the tool, one wake for an answer, no waiting program; nothing is sent when nothing changed
- [ ] 1.7 A setting turns it off; a number on its icon says how many wait; it opens by itself only the first time that something waits
- [ ] 1.8 Comes back after a restart with what was typed and answered
- [ ] 1.9 The two mods that exist go over to it, and a mod can add a button to it, such as to open a program of the project
- [ ] 1.10 Documentation and changelog fragment
- [ ] 1.11 Tests of each point
- [ ] 1.12 All tests pass

## 2. Tail (docs + tests — check or waive with tailWaiver)
- [ ] 2.1 Update or create documentation covering the implementation (user-visible change: a `rulebook changelog add` fragment, never CHANGELOG.md edits)
- [ ] 2.2 Write tests covering the new behavior
- [ ] 2.3 Run tests and confirm they pass
