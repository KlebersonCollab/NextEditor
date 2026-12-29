# Find, replace and the commands for lines

## Goal

Changing a text needs no other program: what VS Code does with Find and with whole lines works here, with the same keys.

## Find and replace in a file

| Keys | Does |
|------|------|
| `Ctrl+F`, `Ctrl+H` | Open the box, without or with the field for the new text. A word that is selected goes into it |
| `Enter`, `Shift+Enter`, `F3`, `Shift+F3` | The next match and the one before it, around the ends of the file |
| `Alt+C`, `Alt+W`, `Alt+R` | Match case, match whole word, use a regular expression |
| `Alt+L` | Find in the selection: only the part that is selected now is looked at. The part grows and shrinks with its text |
| `Enter` in the field for the new text | Replaces this match and goes to the next one |
| `Escape` | Closes the box |

- **The new text** takes `$1` and `$&` from a regular expression. Without one, every sign is only itself.
- **Replace All is one step of undo.**
- **The window never waits for a search.** It runs beside the window, and the box says `Searching...`. An expression that is wrong or takes too long is told in the box.
- **A narrow box** has the options, the count and the arrows under the field, in as many lines as they need. The count is left out where it has no room.

## Commands for lines

They work on the lines of the selection, or on the one of the cursor. All are in the command palette, and each is one step of undo.

| Command | Keys |
|---------|------|
| Copy Line Up, Copy Line Down | `Shift+Alt+Up`, `Shift+Alt+Down` |
| Move Line Up, Move Line Down | `Alt+Up`, `Alt+Down` |
| Toggle Line Comment | `Ctrl+/` |
| Join Lines | None. A line alone takes the one below it |
| Sort Lines Ascending, Sort Lines Descending | None. By the alphabet of the person. Without a selection, the whole text |

- **The keys count only while the text has the keyboard.** In the terminal, in the message of a conversation and in Find they are not commands. Others are chosen in the settings, as for every command.
- A line where the selection ends before its first letter does not count.
- A language without a comment for one line has no Toggle Line Comment.

## Checks

`tests/test_code.py` checks the text without a window: `CursorTest`, `LineTest`, `FindInTextTest`. `tests/test_workbench.py` does it as a person does: `FindInFileTest`, `LineCommandTest`.
