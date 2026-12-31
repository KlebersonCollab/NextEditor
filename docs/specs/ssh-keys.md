# Passphrases of SSH keys

## Goal

Type the passphrase of an SSH key once, and git push, pull and fetch work for 24 hours: in the Source Control, in the terminal and in the Bash of the agents, in every window of the editor, and also after a restart of the editor or of the computer.

## What the person sees

| Where | What |
|-------|------|
| Box **SSH key** | Comes when ssh needs a passphrase, from any program that the editor started. The icon in the task bar flashes when the window is behind others |
| Padlock in the status bar | Closed: no passphrase is kept, and a click unlocks a key. Open, with **SSH** and a time: until when it is kept, and a click locks it. All the windows show the same |
| Commands | **Unlock SSH Key...** asks before a push needs it. **Lock SSH Key** forgets every passphrase now, in all the windows |
| `ssh.unlock-hours` | 24 by default, which is also the most. Only in the settings of the user |

A typed passphrase is tried on the key with `ssh-keygen -y` first. A wrong one is not kept, and the box says so. The question of ssh about an unknown server comes in the same box, and only the person answers it.

## How it works

```
nexteditor.exe ── starts ──► shell, git or AI program ──► ssh ──► nextaskpass.exe
      ▲                                                    ▲             │
      │                                                    └── answer ───┤
      └───────────────── named pipe: token and question ────────────────►┘
```

- The editor gives `SSH_ASKPASS` (nextaskpass.exe, beside nexteditor.exe), `SSH_ASKPASS_REQUIRE=force`, `NEXTEDITOR_SSH_PIPE` and `NEXTEDITOR_SSH_TOKEN` to everything that it starts. None of them is the passphrase.
- A program that goes on after a restart gets another pipe and a token of its own, see [below](#a-program-that-goes-on-after-a-restart).
- What is kept is in one file for all the windows, `%LOCALAPPDATA%\NextEditor\ssh-keys.dat`, which does not go to other computers with the profile of the user. With `--settings` it is in that folder, and a check without a store has none. Windows encrypts it for this user (`CryptProtectData`). Each window has a copy in its memory, encrypted with `CryptProtectMemory`.
- Inside the encrypted part are the key, when the passphrase was typed, until when it is kept, and the passphrase. The time counts from the typing. No push, restart or other window makes it longer, and another `ssh.unlock-hours` counts from the next typing.
- A time that cannot be true, typed later than now or for more than 24 hours, counts as expired. A file that was changed from outside does not open, and git asks again.
- Each window looks at the file twice per second, and always before it answers ssh. So what one window unlocks opens in all of them, also for a question that waits there, and what one locks is locked in all.
- The file is deleted with **Lock SSH Key**, when the passphrase did not open the key, and at the end of the time: by any open window, or by the next one that opens. With more than one key, only what is over leaves it.
- A window writes a new file beside the old one and puts it in its place, while a lock file keeps the other windows from writing. When the file cannot be written or read, that window keeps the passphrase in its memory only, and the log says so.
- The log says which key went to which program. It never has a passphrase.

### A program that goes on after a restart

With `keep.programs`, a terminal or a Claude Code runs in a [keeper](nexthost.md#keepers) and lives longer than its window. So what it gets at its start names no window:

- `NEXTEDITOR_SSH_PIPE` is `\\.\pipe\nexteditor-ssh-keep-<id of the keeper>`, and `NEXTEDITOR_SSH_TOKEN` is a secret that the window makes up for this program alone. Only the keeper has it too, in its memory. It is in no file, log or command line.
- The window that has the program opens that pipe, within half a second. When it loses the program it closes the pipe, and the next window opens it.
- With each question the window asks the keeper two things: is this the secret of your program, and is the nextaskpass that asks in the job of your program? Without a yes to both there is no answer. So the pipe and the secret of a program are good for nothing outside of it, although they are valid for longer than those of a window. The checks of nextaskpass and of ssh are the same as for a window.
- nextaskpass waits up to 20 seconds for a window, and asks again when the window closed before the answer. So a question that was open during a restart, a crash or a change of build comes back in the box of the next window.

None of this says a word to an AI, so it costs no tokens.

## Who gets an answer

| Who asks | Answer |
|----------|--------|
| Another user, or a program without the token | The pipe does not open, or refuses |
| A program with the pipe and the token of a program that goes on after a restart, and which that one did not start | Refused, and the log says it |
| A program that is not nextaskpass.exe of this editor | Refused |
| nextaskpass started by something that is not the ssh of Git or of Windows, such as a script | Refused. The person is not asked either, because the script would get what is typed |
| `ssh`, "Enter passphrase for key" | What is kept, or the box |
| The same `ssh` asks again for the same key | The passphrase did not work: it is forgotten in all the windows, and the box comes |
| `ssh`, any other question: unknown server, password of a server | The box, each time. The answer is not kept |
| `ssh-add`, `ssh-keygen` | The box, each time. One can give the key to an ssh-agent that keeps it for longer, the other can take its passphrase off |

Nobody answers for 10 minutes, or the program ends: the question goes away. With something typed the box stays, so that the rest of a passphrase does not go to the message or the file behind it. While it is open, `window_input` is refused to agents.

## Limits

- **A program that runs as the same user can open the file while it is there**, also an agent with a shell: Windows decrypts it for any program of this user. What the editor refuses on its pipe does not stop that, and what such a program read or copied stays with it. The file is there until the end of the time or until **Lock SSH Key**, so a smaller `ssh.unlock-hours` or a lock makes that time shorter. Another user of the computer, or somebody with only the disk, cannot open it.
- **While all the windows are closed nobody deletes it.** It stays on the disk, encrypted, until the next window opens. That window does not use what expired.
- **The time follows the clock of Windows.** Somebody who sets the clock back while all the windows are closed, which only an administrator may do, makes it last longer. An open window also counts by itself, without the clock.
- **Without a window for more than 20 seconds, git in a program that went on fails** with "NextEditor does not answer". The next push works when there is a window again.
- **A program that an older editor started keeps the address of its window**, until that program ends.
- **Half a passphrase in a box keeps the box open** when another window gave the answer. The push goes on, and Cancel closes the box.
- **While a key is unlocked, everything that the editor started can use it**, also an agent that was not asked to push. What an agent may run is decided by its own permissions.
- **It does not protect from a program of the same user that reads the memory of others**, as no program without a service of its own does.
- git asks for the user and password of `https://` through the same variable. Those are refused, and git goes on to the terminal, as before.

## Checks

`tests/test_ssh.py` pushes with the real git and ssh to `tests/fake_ssh_server.py`, without a network. The classes `KeptTerminalSshTest`, `KeptChatSshTest` and `KeptRestartSshTest` do it in a terminal and a conversation that went on, and try what was stolen from them. It needs the package `cryptography` of Python.
