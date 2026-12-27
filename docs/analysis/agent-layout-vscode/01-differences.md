# 01 — Agent panel against the Claude Code extension 2.1.358 (r5)

Source: `%USERPROFILE%\.vscode\extensions\anthropic.claude-code-2.1.358-win32-x64\webview\` (index.css, index.js), read
only. 2.1.357 has the same index.css and newLook.css, and no visible text or class name that differs in index.js.

The extension loads `newLook.css` only with `claudeCode.newLook` on (default off, and off in the owner's settings), so the
reference is the classic look, `index.css`. Where r7 (02) and the extension disagree, r7 wins: the extension has one
column for everything, the panel has the chat and the work apart.

Status: **pending**. This file is the list; the changes come in a later pass. Nothing here is done yet unless marked.

| Area | Extension 2.1.358 (read in the source) | NextEditor now | What changes |
|---|---|---|---|
| Header | title (weight 500, ellipsis, pencil on hover renames, "Untitled" when empty), spacer, Session history, New session; padding 6, edge under it | tabs of conversations, work button, history, new, "..." menu, hide; account row under it | keep the tabs (several conversations are a feature of the editor); nothing to remove |
| Past sessions | dropdown under the button, `min(400px, 100vw-32px)` wide, max `min(500px, 50vh)`, radius 12; search "Search sessions…"; rows 28 high with relative age (`5m`, `2h`), actions on hover | list under the history button, 420 wide | compare row height, search placeholder and relative age |
| Person message | left, `inline-block` (as wide as its text, up to 100%), padding 4×6, 1 px input border, radius 6, input background | box as wide as the column, padding 8, radius 6 | make the box as wide as its text |
| Answer text | no box, Markdown, full width | same | none |
| Timeline dots | column of 30, dot 7×7 at left 9 (centre 12.5), line 1 px at 12; success `#74c991`, failure `#c74e39`, warning `#e1c08d`, running blinks | same column, dot radius 3.5 at 12.5, theme green/red/blue, running pulses | none in size; colours come from the theme (not changed here: the theme belongs to another agent) |
| Thinking | "Thinking...", "Thought for Ns", chevron, secondary colour, opacity .8 | "Thinking...", "Thought for Ns", chevron | none; it lives in the work now (02) |
| Spinner | 1.85em line, icon `#d97757`, verb weight 500 ("Accomplishing", "Baking", "Pondering"…, "Compacting") | spinner and own verbs, now in the logo cyan (r21) | the owner asked for the editor's colours (r21), so the orange stays out |
| Tool block | bold name + mono path/command at .85em, 2 lines at most; body .5 px edge, editor background, radius 5; IN/OUT rows, content cut at 60 px with a fade, click opens it all | bold name + path link + note; IN/OUT box, cut at 3/6 lines with "N more lines" | similar; in the work column (02) |
| Consecutive reads | Read, Grep, Glob, TodoWrite and MCP read/get/list/search tools in a row become one row "Explored N" (expands on click); Edit, Write, Bash stay apart | each tool is its own row | candidate for the work column |
| Composer box | radius 8, 1 px edge, input background, shadow; focus edge orange with a 3 px ring; text padding 10/36/10/14, up to 200 px | similar box | focus edge in brand colour instead of orange |
| Placeholder | "Ask Claude to edit…", "Queue another message…" while busy, "Alt+Y to focus or unfocus Claude" | "Reply..." / "Queue another message..." | the message queue belongs to the chat-core work now; leave the busy text to it |
| Footer, left to right | "+" (Attach file, Mention file, Browse the web), "/" command menu, context use (only past a threshold), model pill ("Switch model"), selection chip, spacer, mode button, Stop, Send 26×26 radius 5 | "+", "/", model, file chip, context ring, spacer, mode, send | order matches; context shows always in the editor |
| Modes | "Manual" (Asks before edits and most commands), "Accept edits", "Plan", "Auto" (Runs what it judges lower-risk…), "Bypass permissions"; then "Effort" | "Ask before edits" and the editor's own names | rename to the extension's labels if the owner wants the same words |
| Model menu | "Select a model", name over description (.85em, opacity .5), check on the active one | list from `initialize` with names and descriptions | compare item layout |
| "/" menu | full composer width, sections Context, Model, Customize, Settings, Slash Commands, Support, MCP servers | own command list | compare sections |
| Permission card | over the composer, radius 8, padding 8, bold title ("Make this edit to <file>?"), stacked full-width buttons numbered 1, 2, 3, last field "Tell Claude what to do instead", "Esc to cancel" | question box with choices | compare numbering and the "instead" field |
| Questions | tabs underlined 2 px, radio/checkbox options with descriptions, "Other" with "Type your answer…", "Submit answer(s)" | tabs and options, "Send the answers" | labels |
| Empty state | logo and a random line ("What to do first? Ask about this codebase or we can start writing code.", "// TODO: Everything. Let's start." …), recent sessions | "What do we make?" with three ideas | keep the editor's own welcome unless asked |

Where the facts came from: the classes `timelineMessage_07S1Yg`, `userMessage_07S1Yg` (messages), `aqhumA` (header),
`OOQiHg` (sessions), `inputContainer_cKsPxg` (composer), `gGYT1w` (footer), `toolBody*_ZUQaOA` (tools) in index.css, and
in index.js the footer `className:`${Go.inputFooter}``, `label:"Manual",description:`, `ariaLabel:"New session"`.
