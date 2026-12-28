# 0007. One host process for the user, and a keeper for each program that must survive

**Status:** accepted, 2026-12-27. The base is being built.

## Context

- Each window of the editor is a process that owns its AI programs and shells. When it restarts, changes account or crashes, they end with it.
- The author wants one assistant for all the windows, alive with every window closed, and one place for the keys and the credit of every AI service.
- [0005](0005-separate-updater.md) already plans a process that survives a restart, `nexthost.exe`.

The obvious plan is to put all of it in that one process. It does not hold: the process that must never fall would have the most code in it, with the network, a dozen services and a language model.

## Decision

`nexthost.exe` is one small program without a window, with two roles, which are separate processes:

| Process | How many | Owns | When it falls |
|---------|----------|------|---------------|
| **Host** `nexthost.exe` | One for the user | State of the windows, events, the assistant, the services, the keys, the jobs | A window starts it again. No agent and no shell stops |
| **Keeper** `nexthost.exe --keep` | One for each AI program or shell | Only the pipes of that program and what it said | Only that program ends |
| **Bar** `nexteditor.exe --bar` | One | The floating bar and the icon beside the clock | The host starts it again |
| **Voice** `nextvoice.exe` | One, while the microphone is in use | Microphone, name, speech to text, text to speech | The host starts it again. The bar still takes text |
| **Window** `nexteditor.exe` | One for each folder | What it owns today | See below |

- The host and the windows speak as the windows already do among themselves: a named pipe, one line of JSON each way, and `src/remote/channel`.
- The host and the keepers run from a copy in `host/<build>/` of the user profile, never from the folder of the editor. An update swaps the editor without ending them.
- The first version is the host with the state of the windows, the events, the assistant by text and the services. The keepers come after it, as a part of their own, and need nothing from the assistant or the services.

The messages are in [nexthost](../specs/nexthost.md), the features in [assistant](../specs/assistant.md) and [ai-services](../specs/ai-services.md).

## What survives when a window crashes

| | Today | With the host | With the keepers |
|---|---|---|---|
| Tabs, unsaved text, conversations | yes, up to 1 s before | yes | yes |
| The other windows and their agents | yes | yes | yes |
| Image, 3D or speech that was being made | no | yes | yes |
| The assistant, and what it was told | — | yes | yes |
| An answer in progress and its subagents | no, a new message goes on | no, a new message goes on | **yes** |
| A command that was running in a terminal | no | no | **yes** |
| Passphrase of an SSH key | yes, from [its file](../specs/ssh-keys.md) | yes | yes |

A crash of the window that draws can still lose at most one second of typing. A restart of Windows ends everything, as today.

## Reasons

- One process for the user makes one assistant and one owner of the keys by construction, without a vote between windows.
- A keeper copies bytes and does nothing else, so it almost never changes and has little that can fail. The same reasoning as `nextupdate.exe`.
- A driver of the video card or a mod can break a process that draws, so the host does not draw.
- The engines of speech are large libraries of other people, so they are not in the process that has the keys.

## Rejected

| Option | Why not |
|--------|---------|
| Everything in one host, also the agents | A mistake in the assistant or in a service would end every agent of every window, and each new build of a service would need all of them to stop |
| The assistant in the window that opened first | It ends with that window, and passing it on to another one is where two of them appear |
| A service of Windows | It needs the administrator, runs outside of the desktop and does not see the login of the AI programs |
| The host in Python | Quick to write, but the keys would be in an interpreter, and the project already has the pipe, the processes and the JSON in C++ |
| Keys given to each program as environment variables | An agent can print them. See [ai-services](../specs/ai-services.md) |

## Cost

- Up to four kinds of process more, and a protocol between builds of different days. It only grows: a field is added, never changed.
- A program of the same user that sets out to deceive the host can do it, as with the pipe of the windows. What this protects from is a model that takes a wrong path, other users and other computers.
- With the assistant on, the host starts when the person signs in to Windows. The person can turn that off, and then the assistant exists from the first window opened after the login.
