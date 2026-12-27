# Mods

## Goal

Python inside the editor that changes it while it runs: save the file of a mod and the window changes in the next frame, without a restart. Why it is inside the process and not a plugin: [decision 0006](../decisions/0006-mods-inside-the-editor.md).

## Where they are

| Place | Folder | Runs |
|-------|--------|------|
| User | `mods` beside the settings of the user, such as `%APPDATA%\NextEditor\mods` | at once |
| Folder | `.nexteditor/mods` of the open folder | after the person allows it on this computer |

A mod is a `.py` file, or a folder with `__init__.py` whose other modules it imports with `from .words import WORD`. Names that start with `_` or `.` are left out. A mod of the user runs as the module `mod_<name>`, one of the folder as `folder_mod_<name>`.

The page **Plugins** in the activity bar lists them with their state, turns them on and off, allows the ones of the folder, and opens the line of an error. What the person allows or turns off is kept in `allowed-plugins.json`, beside the settings, and counts the next time too. An agent cannot allow one: `window_input` refuses that page.

Commands: **Mods: New Mod** (writes `new_mod.py` from `python/mods/example_mod.py` and opens it, in the folder of the user, or in `.nexteditor/mods` when the editor keeps no settings, and then it is allowed at once), **Mods: Open Folder** and **Mods: Reload All**.

| Setting | Default | Does |
|---------|---------|------|
| `mods.start` | on | Off leaves all of them stopped until the person turns them on. Counts from the next start |
| `mods.patience` | 2 s | How long the window waits for a mod before it stops it |

After a crash (`--after-crash`) the mods wait until the person turns them on, because one of them may have caused it. An editor without mods never starts Python.

## The API

`import editor` and `from editor import ui`. The text of `python/mods/editor/__init__.py` and `ui.py` beside the program says the same, function by function.

### editor

| Name | Does |
|------|------|
| `command(id, title, run)` | Adds a command to the palette. `run` takes no arguments |
| `panel(title, draw)` | Adds a panel that opens at once. `draw` runs in every frame while it is open. The palette gets **Show** / **Hide** *title*, with the id `<mod>/panel/<title>` |
| `on(event, run)` | Calls `run` when something happens (table below) |
| `call(operation, then=None, **parameters)` | An operation of the editor, one of `nexteditor --operations`, and returns its answer |
| `document()` | The file of text in front as a `Document`, or None |
| `state` | A dict that the next version of the mod gets, until the editor closes or the mod is turned off |
| `theme` | The colors of the editor by name: `editor.theme["panel"] = "#402030"`. What a mod changes goes back when it ends |
| `folder` | Path of the open folder |
| `log(*values)`, `warn(*values)` | A line in the Output. `print` writes there too, and `sys.stderr` as a warning |
| `Error` | What the editor raises when a mod asks for something wrong |

Events:

| Event | Arguments | When |
|-------|-----------|------|
| `frame` | none | every frame, to draw over the window |
| `open` | path | a file was opened in a tab |
| `close` | path | its tab was closed |
| `save` | path | a file was saved in the editor |
| `document` | path, or None | the file in front changed |
| `selection` | path | its cursor, selection or text changed |
| `unload` | none | this version of the mod ends |

`Document` has `text`, `selection`, `cursor` and `anchor` (line and column, from 1), which can be read and written, and `revision` and `language`, which are only read. Each change is one step of undo, named after the mod. Writing `selection` puts the text in the place of the selection, or at the cursor when nothing is selected.

`call` answers at once. An operation of several frames, such as `files`, gives its answer to `then`. Without `then`, one that only reads raises an `Error` that says so, and one that changes something goes on and returns None.

### ui

Lengths are pixels at 100 percent scale. Places `(x, y)` start at the corner of the window. A color is `"#89b9ef"`, `"#89b9ef80"`, `(137, 185, 239)` or a name of `editor.theme`, such as `"blue"`. What is not drawn again in the next frame is gone.

| Where | Functions |
|-------|-----------|
| In a panel, one under the other | `text`, `value`, `button`, `checkbox`, `slider`, `input`, `combo`, `same_line`, `separator`, `space`, `image`, `with ui.child(name, width, height)` |
| About the last control | `tooltip`, `hovered`, `clicked` |
| Anywhere, in a panel or in the event `frame` | `line`, `rect`, `circle`, `text_at`, `text_size`, `image_at`, `area`, `mouse` |

The controls of a panel raise `Error` outside of a panel. A picture is a path from the folder of the mod.

## Reload

The editor looks at the folders every half second, and at once after a save in the editor. A mod whose files changed runs again at the start of the next frame, as a new module:

1. The new version runs with a copy of `editor.state`.
2. It worked: the version of before gets `unload`, and its commands, panels, colors and pictures leave. The new one takes its place, and its copy of `state`.
3. It failed: the version of before goes on running, untouched. The page Plugins, the Output and the tool `mods` give the error as `file:line: text`. The line is the last one of the mod in the trace, also for a `SyntaxError`.

Deleting the file takes the mod out. Loading and unloading happen only at the start of a frame, so a mod never takes itself out while it runs.

## When something goes wrong

- An error in a panel stops only that panel: it shows the error and **Open code**. An error in a command or an event stops only that function. The mod goes on running, with the error on the page. Saving the file starts all of it again.
- A function that does not come back in `mods.patience` is interrupted. The mod goes to `failed` with the line where it was, and its commands and panels leave until the file is saved again. The editor interrupts even a loop that catches every exception: the interrupt is `TookTooLong`, which is no `Exception`, and it comes again in each line from the second one on.
- A wait inside of Windows, such as the network, cannot be interrupted. It belongs in a thread.
- Between two calls no thread has the interpreter, so threads of a mod run. They can print, and every other function of `editor` raises `Error`: "Only the thread of the window".
- `SystemExit` and wrong values (a color that is not one, `nan`, a path out of the folder) are errors of the mod, not of the editor.

## Agents

The tool `mods` of MCP, and `mods()` of a connection of the module `nexteditor` in Python, give each mod with `name`, `path`, `state` (`waiting`, `off`, `running` or `failed`), `commands`, `panels`, `error` and `runsVersionOfBefore`. It reads the folders again first, so an agent asks for it right after writing a mod.

## Examples

A panel that counts, and a command, in `.nexteditor/mods/count.py`:

```python
import editor
from editor import ui

editor.state.setdefault("clicks", 0)


def draw():
    ui.value("Clicks", editor.state["clicks"])
    if ui.button("Add"):
        editor.state["clicks"] += 1


def upper():
    document = editor.document()
    if document and document.selection:
        document.selection = document.selection.upper()


editor.panel("Count", draw)
editor.command("count.upper", "Count: Selection to Upper Case", upper)
```

A line over the window and other colors, which go back when the mod is turned off:

```python
import editor
from editor import ui

editor.theme["panel"] = "#191a1b"


def frame():
    x, y, width, height = ui.area()
    ui.rect(x, y, width, 2, "blue")


editor.on("frame", frame)
editor.on("save", lambda path: print("saved", path))
```

## Not yet

- Shortcuts for the commands of a mod.
- Panels of mods that come back in their place after a restart.
