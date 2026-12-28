# NextEditor

<img src="assets/icon.png" alt="NextEditor icon" width="128" align="right">

[![License](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](LICENSE)
[![C++23](https://img.shields.io/badge/C%2B%2B-23-blue.svg)](src/)
[![Zig](https://img.shields.io/badge/Zig-0.15.2-orange.svg)](https://ziglang.org/download/0.15.2/release-notes.html)
[![Platform](https://img.shields.io/badge/Platform-Windows_10%2F11-0078D6.svg)](#project-status)
[![Status](https://img.shields.io/badge/Status-early_development-yellow.svg)](#project-status)

A native code editor that looks and works like VS Code, built around AI agents. **No Electron, no TypeScript, no browser: one C++ program drawn on the GPU.**

VS Code is a great editor, but it runs on a browser engine, and it slows down when several AI agent tabs are open at once. NextEditor keeps the layout, colours and shortcuts you already know and rebuilds the part that hurts in C++23: the editor, the terminal, git and the agent panel are native code in one process. It is not a full VS Code clone. It covers the basics well and grows as real needs appear.

![NextEditor on an example project: the explorer with git colors, a TypeScript file, a conversation with Claude, six agents at work with their faces, current step and tokens, and the account with its usage in the status bar](docs/images/editor.png)

## Contents

- [Key Features](#key-features)
- [Changelog](CHANGELOG.md)
- [Project Status](#project-status)
- [AI Agents and Accounts](#ai-agents-and-accounts)
- [Update and Reopen](#update-and-reopen)
- [Mods, Plugins, Python and MCP](#mods-plugins-python-and-mcp)
- [Repository Layout](#repository-layout)
- [Getting Started](#getting-started)
- [Architecture](#architecture)
- [AI-Driven Development](#ai-driven-development)
- [Quality](#quality)
- [Thirdparty Dependencies](#thirdparty-dependencies)
- [Documentation](#documentation)
- [Contributing](#contributing)
- [License](#license)

## Key Features

What works today:

- **The VS Code look**: activity bar, side bar, bottom panel, status bar and command palette, with a dark theme and familiar shortcuts
- **Files and chats side by side**: a conversation is a tab like a file, and editor groups split the window right or down
- **See the agents work**: a column beside the chat lists each agent with its own face, its steps and its tokens in and out, and stops one with a click
- **Accounts and limits**: each project keeps its Claude account, and the status bar shows the plan and how much of the limit is used
- **Claude across windows**: a conversation in one project can ask the one in another window to go on
- **Code, terminal and git**: syntax colors, find, minimap, terminals, git marks in the explorer, stage and commit
- **SSH keys**: type the passphrase once, and git push, pull and fetch work for 24 hours. It is kept only in memory
- **Mods in Python**: a `.py` file adds commands, panels and colors, and runs again when you save it, without a restart
- **Feels like home**: import your settings from VS Code, and restart into a new build with everything where it was
- **MCP**: the editor is itself an MCP server that an agent can drive

Coming next: limits for what agents use of the computer, panels of mods as tabs, and other AI providers. What changed so far is in the [changelog](CHANGELOG.md).

## Project Status

NextEditor is in **early development**. There is no release yet: for now you [build it from the source](#getting-started). A ready zip and an installer (MSI) are planned. Formats and settings can change at any time.

| Platform | Status |
|----------|--------|
| **Windows 10/11 x64** | Primary target (Direct3D 11) |
| **Linux / macOS** | Not started |

| Area | Status |
|------|--------|
| Window, theme, fonts, icons | Works |
| Workbench (activity bar, side bar, tabs, editor groups, panels) | Works |
| Text editor | Basic version works; Monaco-class features planned |
| Terminal (ConPTY, WSL) | Works |
| Claude agent, accounts and the work of its agents | Works |
| SSH key vault, settings import from VS Code | Works |
| Update and reopen (`nextupdate.exe`) | Works with local builds; releases planned |
| Explorer and search in files | Basic version works |
| Git | Changes, stage and commit work; diff view and history planned |
| Mods in Python, the editor as an MCP server | Works |
| Plugins in separate processes | Being adapted |
| Other AI providers, choice of model by task, assistant | Planned |

**Active work:** building the editor from inside itself. Phases and order: [`docs/roadmap.md`](docs/roadmap.md).

## AI Agents and Accounts

NextEditor starts the official command-line program of each provider and talks to it over its own protocol. Each program does its own login: **the editor never reads or stores your credentials.**

| Provider | Program | Protocol | Status |
|----------|---------|----------|--------|
| **Claude** | `claude` | stream-json | Works |
| **Gemini** | `gemini --acp` | [Agent Client Protocol](https://agentclientprotocol.com/) | Planned |
| **OpenAI Codex** | `codex app-server` | JSON-RPC | Planned |
| **Kimi** | `kimi acp` | Agent Client Protocol | Planned |
| **opencode** | `opencode acp` | Agent Client Protocol | Planned |

Any other agent that speaks the Agent Client Protocol will be added with a few lines of configuration, not with code.

- **Accounts** — each account has its own folder, so logins never mix
- **One account for each project** — the account chosen in a window belongs to the folder of that window. It comes back with it, and no other window changes. A folder without a choice starts with the last account that was chosen
- **Changing account** — the same conversation goes on under the other account of that provider
- **Changing provider** (planned): the conversation is kept by the editor in a neutral form and handed to the next AI, with the files that were touched and the open task

## Update and Reopen

NextEditor is meant to be used to build NextEditor, so restarting it has to cost nothing. A second program, `nextupdate.exe`, does the swap:

1. The editor saves its state: folder, tabs, cursors, scroll, unsaved text, panels, terminals and agent conversations.
2. `nextupdate.exe` waits for the editor to close, keeps the current build as a fallback and puts the new one in place.
3. It opens the editor again, which restores the saved state and resumes the conversations.
4. If the new build does not start, the previous one comes back by itself.

The design, and what survives a restart in each phase, is in [`docs/specs/update-and-reopen.md`](docs/specs/update-and-reopen.md).

## Mods, Plugins, Python and MCP

- **Mods** are single Python files that run inside the editor. Start from [`python/mods/example_mod.py`](python/mods/example_mod.py); all they can do is in [`docs/specs/mods.md`](docs/specs/mods.md).
- **Plugins** are folders with a manifest and a `main.py`. They add commands, panels and widgets, and ask for each permission they need.
- **Python** is a first-class tool: the `nexteditor` module controls a running editor from any script.
- **MCP servers** of your Claude Code are listed in the chat, where each one is turned off or connected again.
- **The editor as an MCP server** — [`python/nexteditor_mcp.py`](python/nexteditor_mcp.py) lets an agent open files, run commands and look at the screen.

A starting point for a plugin is in [`plugin_template/`](plugin_template/).

## Repository Layout

| Folder | Description |
|--------|-------------|
| [`src/`](src/) | The editor (C++23) |
| [`python/`](python/) | The `nexteditor` module, the plugin runtime and the MCP server |
| [`plugin_template/`](plugin_template/) | A minimal plugin to copy |
| [`settings/`](settings/) | Default settings, with every option described |
| [`assets/`](assets/) | Program icon and interface icons |
| [`tests/`](tests/) | Tests that drive the real editor from Python |
| [`scripts/`](scripts/) | Lint, tests and the other checks |
| [`bin/`](bin/) | The command `next` for terminals |
| [`docs/`](docs/) | Vision, architecture, decisions, specs and roadmap |
| [`thirdparty/`](thirdparty/) | Vendored libraries |

Inside `src/`:

```
src/
├── app/        Program start, documents, commands
├── ui/         Workbench, theme, widgets, command palette
├── code/       Text buffer, text view, syntax highlighting
├── agent/      AI agents: link, accounts, conversations, timeline
├── mods/       Python inside the editor
├── terminal/   Terminal emulator over ConPTY
├── plugins/    Plugin host, manifest, permissions
├── git/        Changes, stage, commit, SSH key vault
├── rulebook/   Rulebook of the folder, lessons and memory
├── update/     nextupdate.exe and the search for a new build
├── remote/     Control channel used by Python, MCP and the tests
├── settings/   Settings files, the settings page, import from VS Code
└── platform/   Window, files, processes, clipboard, crash reports
```

## Getting Started

### Prerequisites

- Windows 10/11 x64
- [Zig 0.15.2](https://ziglang.org/download/0.15.2/release-notes.html), which is also the C++ compiler
- [Git](https://git-scm.com/)
- [Python 3.11+](https://www.python.org/), for the editor tools of the agents, plugins and the tests
- The command-line program of each AI you want to use, already logged in

### Build

```bash
git clone https://github.com/andrehrferreira/nexteditor.git
cd nexteditor
zig build
```

The first build needs the internet: Zig downloads what it needs, such as the Python that runs the mods.

### Run

```bash
zig-out/bin/nextupdate.exe
```

This copies the build to `app/current/` and opens it. The editor in use never runs from the folder of the builds, so after the next `zig build` it shows **Restart to update** in the status bar.

To open a folder from a terminal, as with `code .`, run this once and open a new terminal:

```bash
app/current/nexteditor.exe --register
next .
```

`--register` also puts "Open with NextEditor" in the menu of the Explorer, and `--unregister` takes both back.

## Architecture

```
Workbench     activity bar · side bar · tabs · panels · status bar · palette
Features      code · agent · terminal · git · plugins · settings
Control       remote (Python, MCP, tests)
Foundation    platform (window, files, processes) · Dear ImGui · Direct3D 11
```

- **One process for the interface** — text, agents, terminal and git are drawn by the same native code, with no web view and no message passing between them
- **Separate processes for what can fail** — AI programs, plugins, shells and language servers never run inside the editor
- **Plain files** — settings, sessions and plugin manifests are JSON that you can read, edit and keep in git

More: [`docs/architecture.md`](docs/architecture.md). Decisions and their reasons: [`docs/decisions/`](docs/decisions/).

## AI-Driven Development

The repository is set up so AI agents can work on it end to end:

- **Rulebook** — tasks, decisions and learnings through the `rulebook` MCP server, registered in [`.mcp.json`](.mcp.json). Rules live in [`AGENTS.md`](AGENTS.md) and [`CLAUDE.md`](CLAUDE.md); tasks in `.rulebook/tasks/`.
- **A scriptable editor** — an agent can start the editor, drive it and take a picture of the result, so a change is checked on the real program.

## Quality

- **Zero warnings** — `-Wall -Wextra -Werror` in all of our own code, and `clang-tidy` for mistakes
- **One command for every check** — `python scripts/setup.py` prepares the tools and the git hooks, and `python scripts/gate.py` runs the build, the lint and the tests
- **Continuous integration** — build, tests and lint on each push; a search for secrets, known flaws in the packages, and CodeQL
- **Tests on the real program** — the suites in [`tests/`](tests/) open the editor and use it through the control channel
- **Looks are checked by picture** — a change to the interface is verified on a screenshot, not only by a test

## Thirdparty Dependencies

| Library | Use | License |
|---------|-----|---------|
| [Dear ImGui](https://github.com/ocornut/imgui) (docking) | Interface | MIT |
| [nlohmann/json](https://github.com/nlohmann/json) | JSON | MIT |
| [stb](https://github.com/nothings/stb) | Images and fonts | MIT / public domain |
| [Lucide](https://lucide.dev/) | Icons | ISC |

Much of the base (agent client, terminal, window, theme) started in the editor of UzEngine, by the same author, also under Apache 2.0.

## Documentation

| Where | What |
|-------|------|
| [Vision](docs/vision.md) | The problem, the goals and what is left out |
| [Architecture](docs/architecture.md) | Modules, processes and data flow |
| [Decisions](docs/decisions/) | Architecture decision records |
| [Specs](docs/specs/) | Design of each feature |
| [Roadmap](docs/roadmap.md) | Phases and tasks |

## Contributing

NextEditor starts as a personal tool, so the author's daily use decides the priorities. Issues and pull requests are welcome. For anything beyond a small fix, open an issue first. Commits follow Conventional Commits (`feat`, `fix`, `docs`, `refactor`, `perf`, `test`, `build`, `ci`, `chore`).

NextEditor is an independent project. It is not affiliated with Microsoft, Anthropic, OpenAI, Google or any other company named here.

## License

[Apache License 2.0](LICENSE) — Copyright 2026 Andre Ferreira
