# Notes to go on from

State of 2026-12-27, 14:58, with the documents of items 1.1 and 2.1 written later that day (r15).

## Decided

- **Only the embeddable package of python.org**, 3.13.17, pinned in `build.zig.zon`. Zig cannot fetch the NuGet package (it does not know `.nupkg`), and it is not needed: `src/mods/python_api.h` declares the functions by hand and `interpreter.cpp` finds them with GetProcAddress. So there are no headers, no import library, and nothing for `scripts/check.sh` and `scripts/tidy.py` to add. Nearly all is the stable API; the lines that are not say so.
- **Isolated** through `python313._pth` and the flags of 3.13 (`Py_IsolatedFlag` and others), which later versions remove. For 3.14 use `PyInitConfig`, and change the name of the DLL in `interpreter.cpp`.
- **Between two calls no thread has the interpreter**, so threads of a mod run. They can print, and every other function of `editor` refuses them. `PythonTurn` takes the interpreter.
- **The limit of time** (`mods.patience`, 2 s): a thread calls `PyErr_SetInterruptEx` and sets the event that `time.sleep` waits for; `_host._interrupt` raises `TookTooLong`, a BaseException. A mod that catches everything gets an exception in each line from the second interrupt on. What waits inside of Windows, such as the network, cannot be interrupted: it belongs in a thread.
- **`editor.call`** returns the answer at once. An operation of several frames gives it to `then=`. Without `then`, one that only reads raises an error that says so, and one that changes something goes on and returns None. There is no `yield`.
- **Lengths** are pixels at 100 percent scale, and places start at the corner of the window.
- **Loading and unloading happen only at the start of a frame** (`Mods::Update`), so a mod can never take itself out while it runs.
- `editor.state` is copied for the new version, so one that fails changes nothing in it. Turning a mod off forgets it.
- After a crash (`--after-crash`), and with `mods.start` off, the mods wait until the person turns them on. `PermissionTest.test_after_a_crash_they_wait` checks the path after a crash.
- Mods of the folder use the file of the plugins, `allowed-plugins.json`, and window_input refuses the page Plugins, so an agent cannot allow one.

## Files

- New: `src/mods/`, `python/mods/`, `tests/test_mods.py`, `build.zig.zon`, `thirdparty/cpython/LICENSE.txt`.
- Edited: `build.zig`, `src/app/app.*`, `src/app/commands.cpp`, `src/ui/workbench.cpp`, `src/ui/palette.cpp`, `src/ui/theme.*` (the colors are variables now), `src/plugins/editor_plugins.cpp`, `src/plugins/plugin_files.*` (`VersionOfCode`), `src/remote/editor_operations.cpp`, `src/code/editor_code.cpp`, `settings/editor-default.json`, `python/nexteditor_mcp.py`.

## Seen working

- `zig build` passed at 14:56 into `zig-out/tests/mods-build`, and `python scripts/test.py mods plugins` on that build: 42 tests passed in 56 s, 19 of them of the mods. The other tests were not run with these changes.
- Shortly before, builds stopped at errors in `src/agent` while somebody else was writing there. None was in `src/mods`.
- Pictures of a panel with every control, the drawing over the window, the changed colors and a panel that stopped.

## Missing

Nothing of the task. Not planned, and useful: shortcuts for the commands of a mod, and panels that keep their place after a restart (both in `docs/specs/mods.md`, under Not yet).

## Hand-over (session a58ba6b7, 2026-12-27 15:00)

The agent of session a58ba6b7 ended by itself, it was not interrupted: do not start it again. It reports 42 tests of mods and plugins passing on its build of 14:56. Nobody of that session works in this folder any more.

Left, besides what is above:
- Done (r15): `.github/workflows/release.yml` copies `thirdparty/cpython/LICENSE.txt` to `licenses/cpython.txt`.
- Recommended: panels of mods come back in their place after a restart, because the operator asked that everything comes back. Mod commands take shortcuts.

## Check (r15, 2026-12-27 15:40)

- Build of 15:23 in `zig-out/tests/mods-build`: `python scripts/test.py mods plugins`, 43 tests passed (20 of the mods, with the new test after a crash).
- The mod `vscode_theme.py` of the operator, copied into the store of a hidden editor, runs without error.
