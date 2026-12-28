# Changelog

What changed in NextEditor, for the people who use it. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).
There is no release yet, so all of it is under Unreleased and is in the source on `main`.

## [Unreleased]

### Added

- **Conversations in tabs:** a chat is a tab like a file, so several of them and a file can be side by side.
- **Work of the agents:** their steps, their faces and their tokens in and out, beside the chat.
- **Messages between windows:** Claude in one project can ask Claude in another one to go on.
- **Import Settings from VS Code:** a command, and a button on the Settings screen, that read the settings of VS Code of this user and give their equivalents here: zoom, text size and line height of the code, indent, minimap, suggestions, text size, lines and program of the terminal. Its colour theme becomes the mod `vscode_theme`, which Plugins turns off.
- **Rulebook in every folder:** the editor installs the rulebook where it is missing (setting `rulebook.install`), without losing text that is already there.
- **Learning page:** lessons, techniques and memory of the project, those that came back most first.
- **Any AI:** directives and the lessons that fit a request, for AIs that do not run hooks.
- Mods in Python inside the editor: a `.py` file in the mods folder of the user, or in `.nexteditor/mods` of the folder after the person allows it, adds commands, panels drawn each frame, events and colors, and runs again in the next frame when it is saved. A version with an error leaves the one before running and says file and line; a mod that does not come back in 2 s is stopped. CPython 3.13 ships with the editor. See docs/specs/mods.md.
- **Restart to update:** `nextupdate.exe` puts a new build in place and opens the editor where it was, with tabs, unsaved text, terminals and conversations.
- **The command `next`:** `next .` opens a folder from a terminal, and a folder that is already open comes to the front.
- **Checks:** lint, clang-tidy, tests, search for secrets and CodeQL, here and on GitHub.
- **SSH keys:** the passphrase is typed once and opens the key for git push, pull and fetch for 24 hours, in the Source Control, the terminal and the agents. It stays only in the memory of the editor, and the padlock in the status bar shows and locks it.

### Fixed

- **One account for each project:** a restart brings every window back with its account and the same conversation, also with several windows open.
