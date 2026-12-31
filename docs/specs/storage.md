# Storage: where projects keep temporary files and caches

## Goal

Every project leaves folders of temporary files, caches and builds on the disk that it is on. The person chooses where those go, and each project has a folder of its own there. A page that shows what is there, moves it and cleans it is decided and not built yet.

## What the person sees

| Where | What |
|-------|------|
| `storage.temp-folder` | Folder for temporary files, such as `L:/NextCache`. Empty by default: as without this feature |
| `storage.build-folder` | Folder for the caches of builds, such as `W:/NextCache`. A fast disk is better: a build reads thousands of small files |

Both count only from the settings of the user, and for what starts from then on. Nothing that is there already is moved.

## The folder of a project

```
L:/NextCache/Game-fb29390b5fb3034e/temp/                     what programs write in TEMP
W:/NextCache/Game-fb29390b5fb3034e/python/                   compiled files of Python of this project
W:/NextCache/shared/zig, pip, npm                            what is downloaded or the same for all projects
```

The name is the one of the folder and a number of its whole path, the same that the session has, so two projects with one name are apart. Both settings can name the same place.

## What programs get

All that the editor starts gets these variables: terminals, agents of all makers with their MCP servers, plugins, commands and git. One list is made in `src/storage/places.cpp`, and `OwnVariables` in `src/platform/process.cpp` puts it with those of the editor. The editor itself, nexthost and other windows keep their own.

| Variable | Folder | How it was proven |
|----------|--------|-------------------|
| `TEMP`, `TMP`, `TMPDIR` | `temp` | Windows takes the first two, and the programs of Git Bash the third one |
| `ZIG_GLOBAL_CACHE_DIR` | `shared/zig` | `zig env` says it. Only packages and compiled parts of Zig are there |
| `PYTHONPYCACHEPREFIX` | `python` | `sys.pycache_prefix`, in the documentation of Python |
| `PIP_CACHE_DIR` | `shared/pip` | `pip cache dir` says it |
| `npm_config_cache` | `shared/npm` | `npm config get cache` says it |

Left out, because a script could look for its result in the old place, or because it is not proven:

| Variable | Why |
|----------|-----|
| `ZIG_LOCAL_CACHE_DIR` | Scripts look into `.zig-cache`: `scripts/tools.py` of this project does, and without its notes a build could take an old object and say that it went well. **Move** on `.zig-cache` saves the same space and changes nothing for them |
| `CARGO_TARGET_DIR` | The programs that were built would be in another place |
| `CARGO_HOME`, `GRADLE_USER_HOME`, `NUGET_PACKAGES`, `YARN_CACHE_FOLDER` | They hold more than a cache: programs, settings, or packages that the project names by their path |
| `UV_CACHE_DIR` | uv links its packages from there, and on another disk it copies them |

- **A variable that the person set wins.** `TEMP` always has a value: the one of Windows is not a choice, any other is, and one of the three that is a choice leaves all three as they are. The variable `NEXTEDITOR_STORAGE` names what the editor gave, so that an editor started from a terminal of another one does not take it for a choice.
- **The disk is missing, or cannot be written:** programs start as without the setting, and the log has one line. A disk that sleeps is asked on another thread, and a program that starts meanwhile waits at most 3 seconds for it.
- **Each start looks if the folders are there.** One that was deleted is made again. A disk that went away while the editor is open gives nothing any more, and one that comes back counts after a change of a setting or in a new window.
- What runs already keeps what it has. That is so for the programs of nexthost too, until they start again.
- The first build after the setting downloads its packages again, once for all projects, because the shared caches start empty.

## Limits

- The mods run inside of the editor, so they have the temporary folder of the editor.
- A cache that is set in a file, such as `pip.ini` or `.npmrc`, loses to the variable. Set the variable instead, or leave `storage.build-folder` empty.

## Checks

`tests/test_storage.py`, only with folders inside of `zig-out/tests`: a terminal, agents, a command and git get the variables, both settings empty change nothing, a choice of the person wins, a missing disk and one that goes away, and an editor that starts inside of another one.

## Not built yet

The rest is decided with the owner on 2026-12-31. None of it is in the editor.

| Where | What |
|-------|------|
| `storage.folders` | More folders of a project that the page shows, from the folder of the project, with a comma between them: `renders, tools/old` |
| Settings, section **Storage** | Under these settings, the folders of the open project or of a recent one: size, date of the newest file, where it really is, and the buttons **Move** and **Clean** |

Nothing is moved or deleted without a click of the person. Sizes are counted when the page is open, on another thread. What the person moves goes to `<project>/moved/tools+out/out/` for `tools/out`: it goes to the first one when it is named `tmp`, `temp`, `.tmp` or `.temp`, and to the second one otherwise. `shared` is an entry of its own, with **Clean** only.

### The page

Known names are looked for down to three folders below the project: `.zig-cache`, `zig-out`, `build`, `out`, `dist`, `target`, `obj`, `tmp`, `temp`, `node_modules`, `__pycache__`, `.cache`, `DerivedDataCache`, `Intermediate` and some more (`kKnown` in `src/storage/folders.cpp`), and those of `storage.folders`. It does not look inside of what it found, of `.git` or of links. The caches of the project in the two folders are in the list too, with **Clean** only.

#### Which folders have buttons

Only one for which all of this is true. It is looked at again right before the work. The others are shown with the reason.

1. It is inside of the project, and no part of its path is a link. Or it is in the folder of this project under the two settings.
2. git ignores it, and no file of it is in git. Without git nothing has buttons.
3. No other repository or worktree is inside: its work could be nowhere else.
4. It is not a link that something else made.

#### Move

Copy, compare the number of files, their size and the newest date, put the old folder aside, make a junction in its place, compare once more, and only then delete the old one. While it is aside it is in `.next-move-<name>`, which git ignores. A fault or **Stop** before that last step puts all back and deletes the copy. In the last step the folder is already moved, so **Stop** only leaves the rest of the old one there, and the page shows it.

Refused, with the reason: a program uses the folder, there are links inside, the disk has no room, the disk is one of the network, or a setting is empty.

#### Clean

Asks first, with the path and the size, and says when a file is younger than a day. It deletes what is inside, and the folder stays, empty. A link inside is taken away and what it leads to is not touched. On a folder that was moved, it cleans where it really is. **Stop** keeps what was not deleted yet. A folder that a program uses is refused.

### Who can press

Only the person. No tool, command or mod does it. `window_input` is refused in Settings and in the question, and the buttons are off while an agent uses the mouse.

### Limits of the page

- The editor closes during a move: the copy stops, and is deleted when there is time. When there is not, the page shows the rest of it, which **Clean** deletes.
- Files with several names (hard links) count once for each name.
- When git does not ignore the junction, because the pattern ends with `/`, **Move** adds the path to `.git/info/exclude`, never to a file that is in git.
