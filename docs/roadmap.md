# Roadmap

Each phase ends with something that can be used. The checklists live in `.rulebook/tasks/`, one folder per task.

| Phase | Result | Tasks |
|-------|--------|-------|
| **1. Base** | A window like VS Code that opens a folder, edits, runs a terminal and talks to Claude | `phase1_workbench-base` |
| **2. Restart** | Update and reopen without losing anything, the rulebook in every folder, and mods in Python that change the editor while it runs | `phase2_update-and-reopen`, `phase2_learning-and-rulebook`, `phase2_native-python-mods` |
| **3. Daily work** | Enough to leave VS Code | `phase3_code-editor`, `phase3_explorer-and-search`, `phase3_git-and-diff` |
| **4. Any AI** | Other AIs, accounts of each, and a switch that keeps the context | `phase4_agent-providers`, `phase4_mcp-and-plugins`, `phase4_host-base`, `phase4_assistant`, `phase4_ai-services`, `phase4_model-by-task` |
| **5. Deeper** | Language servers, editor groups, processes that survive a restart, pull requests that are reviewed and merged from the editor | `phase5_language-servers`, `phase5_editor-groups`, `phase5_surviving-processes`, `phase5_pull-requests` |
| **6. Public** | First public release | `phase6_first-release` |

Phase 2 comes this early on purpose: from there on, the editor is built from inside itself.
