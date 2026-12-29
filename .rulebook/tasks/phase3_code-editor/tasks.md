## 1. Implementation
- [ ] 1.1 Text buffer that stays fast with very large files — open: one string for each line; never measured with a very large file
- [ ] 1.2 Multiple cursors and column selection
- [x] 1.3 Find and replace: case, word, regular expression, in selection (test_code.FindInTextTest, test_workbench.FindInFileTest)
- [ ] 1.4 Folding, bracket matching, auto close, indent guides — auto close and indent guides are in (29/12: test_code, PairTest); open: folding, planned
- [x] 1.5 Highlighting for the languages in use: C++, Python, TypeScript, Rust, Zig, JSON, Markdown, HTML, CSS, YAML, shell, SQL (test_code.ColorTest, a test for each language)
- [ ] 1.6 Minimap, word wrap, sticky scroll, line numbers, whitespace — open: minimap and line numbers are there; missing word wrap, sticky scroll and whitespace
- [x] 1.7 Line commands: move, copy, comment, join, sort, in the palette and with their keys (test_code.LineTest, test_workbench.LineCommandTest)
- [ ] 1.8 Every option in the settings with the VS Code name — open: only code.text-size, line-height, indent, minimap, suggestions and check, with names of our own
- [x] 1.9 Tests for the buffer and for each command (test_code: TextTest, CursorTest, LineTest, FindInTextTest; test_workbench.LineCommandTest)

## 2. Tail (docs + tests — check or waive with tailWaiver)
- [ ] 2.1 Update or create documentation covering the implementation (user-visible change: a `rulebook changelog add` fragment, never CHANGELOG.md edits)
- [ ] 2.2 Write tests covering the new behavior
- [ ] 2.3 Run tests and confirm they pass
