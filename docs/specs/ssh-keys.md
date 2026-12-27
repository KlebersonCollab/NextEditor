# Passphrases of SSH keys

## Goal

Type the passphrase of an SSH key once, and git push, pull and fetch work for 24 hours: in the Source Control, in the terminal and in the Bash of the agents.

## What the person sees

| Where | What |
|-------|------|
| Box **SSH key** | Comes when ssh needs a passphrase, from any program that the editor started. The icon in the task bar flashes when the window is behind others |
| Padlock in the status bar | Closed: no passphrase is kept, and a click unlocks a key. Open, with **SSH** and a time: until when it is kept, and a click locks it |
| Commands | **Unlock SSH Key...** asks before a push needs it. **Lock SSH Key** forgets every passphrase now |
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
- What is kept is in the memory of the editor, encrypted with `CryptProtectMemory`, and is cleared when it is locked, when it expires and when the editor closes.
- The log says which key went to which program. It never has a passphrase.

## Who gets an answer

| Who asks | Answer |
|----------|--------|
| Another user, or a program without the token | The pipe does not open, or refuses |
| A program that is not nextaskpass.exe of this editor | Refused |
| nextaskpass started by something that is not the ssh of Git or of Windows, such as a script | Refused. The person is not asked either, because the script would get what is typed |
| `ssh`, "Enter passphrase for key" | What is kept, or the box |
| The same `ssh` asks again for the same key | The passphrase did not work: it is forgotten, and the box comes |
| `ssh`, any other question: unknown server, password of a server | The box, each time. The answer is not kept |
| `ssh-add`, `ssh-keygen` | The box, each time. One can give the key to an ssh-agent that keeps it for longer, the other can take its passphrase off |

Nobody answers for 10 minutes, or the program ends: the question goes away. With something typed the box stays, so that the rest of a passphrase does not go to the message or the file behind it. While it is open, `window_input` is refused to agents.

## Limits

- **A restart forgets it.** Closing the editor clears the memory, so the first push after a restart or an update asks again. When `nexthost.exe` exists (phase 2 of [update-and-reopen](update-and-reopen.md)), it can hold what is kept.
- **While a key is unlocked, everything that the editor started can use it**, also an agent that was not asked to push. What an agent may run is decided by its own permissions.
- **It does not protect from a program of the same user that reads the memory of others**, as no program without a service of its own does.
- git asks for the user and password of `https://` through the same variable. Those are refused, and git goes on to the terminal, as before.

## Checks

`tests/test_ssh.py` pushes with the real git and ssh to `tests/fake_ssh_server.py`, without a network. It needs the package `cryptography` of Python.
