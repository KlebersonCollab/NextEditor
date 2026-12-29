## 1. Implementation
- [x] 1.1 MCP page: list, add, remove, turn off, state of each server — proof: `src/agent/servers_page.cpp`, `tests/test_mcp_page.py` (8 tests: add, remove, who gets it, account, no agent while the form is open, no value in a crash report), pictures looked at in scale 1 and 2 and in a narrow panel; an add with the real Claude Code was not tried, only the owner's click can
- [ ] 1.2 The same MCP servers given to every provider
- [x] 1.3 Plugins: add from a folder or from GitHub, update, remove, permissions — proof: `AddPluginTest` and `UpdatePluginTest` (10 tests: one click, nothing by itself, off stays off, asks again for more, no network, no request for a plugin that nobody allowed) with a local stand-in for GitHub; page and review looked at in scale 1; the real GitHub was not asked
- [ ] 1.4 Plugin API: commands, panels, status bar, editor events — open: commands and panels are there (PluginRunTest); missing status bar and events, which only mods have (editor.on)
- [x] 1.5 Guide to write a plugin — proof: `docs/plugins.md`; `test_plugins.GuideTest` runs each example of it
- [ ] 1.6 Tests — open: test_plugins covers what is there

## 2. Tail (docs + tests — check or waive with tailWaiver)
- [ ] 2.1 Update or create documentation covering the implementation (user-visible change: a `rulebook changelog add` fragment, never CHANGELOG.md edits)
- [ ] 2.2 Write tests covering the new behavior
- [ ] 2.3 Run tests and confirm they pass
