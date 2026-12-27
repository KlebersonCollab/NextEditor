# 0006. Mods in Python inside the editor

**Status:** accepted, 2026-12-27

## Context

The author wants to change the editor while it runs: change a file, save it, and see the window change at once, without a restart. [0004](0004-python-plugins.md) puts plugins in processes of their own, so they cannot draw in every frame.

## Decision

CPython runs inside `nexteditor.exe`, on the thread of the window. It is the embeddable package of python.org, pinned by version and hash in `build.zig.zon` and installed in `python/runtime` beside the program. The editor finds its functions with `GetProcAddress` when the first mod runs, so nothing is linked with it and an editor without mods never starts Python.

A mod is a `.py` file, or a folder with `__init__.py`, in the folder of the user or in `.nexteditor/mods` of the open folder. It adds commands and panels, draws in every frame, reacts to events and calls the operations of the editor. Saving one of its files puts the new version in the place of the old one. The [spec](../specs/mods.md) has the whole API.

Plugins stay as they are, for packages of other people.

## Reasons

- Only code in the same process can draw in every frame and answer in the same frame.
- The embeddable package needs no headers and no import library, and Zig can fetch it. The NuGet package is a `.nupkg`, which Zig does not know.
- Python is already the language of the plugins and of the control channel, so there is one language for all three.

## Cost

- A mod can stop the window. The editor waits for it at most `mods.patience` (2 s) and then interrupts it, but a wait inside of Windows, such as the network, cannot be interrupted: it belongs in a thread.
- A mod can crash the editor. After a crash the mods wait until the person turns them on.
- A mod of the open folder runs code of whoever wrote the folder, so it runs only after the person allows it on this computer.
- The flags that isolate the interpreter (`Py_IsolatedFlag` and others) are gone in Python 3.14. Moving there means `PyInitConfig` and a new name of the library in `src/mods/interpreter.cpp`.
