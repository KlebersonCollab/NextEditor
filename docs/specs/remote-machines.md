# Run it somewhere else: containers and other computers

Built so far is step 1: a terminal in the container of a project, on this PC. **Container (name)** is in the menu of a new terminal when the project has a `devcontainer.json`. The palette has **Container: New Terminal in the Container**, **Rebuild...**, **Stop...**, **Take Away...** and **Use an Image...**, and the right click on the tab of such a terminal has the three deeds too (the tab of a container is there also when it is the only terminal). A container that wants the card gets it. Step 2 is built too: `nextbox`, the ports and the end of what runs (`src/nextbox/`, `src/machines/ports.*`, `tests/test_ports.py`), and the ports in the window (`src/terminal/container_ports.*`, `tests/test_container_ports_window.py`). `src/machines/` reads the file, asks and runs `docker`; `src/terminal/container_menu.*` has the menu and the questions; `src/terminal/container_place.*` ends what ran. The tests (`tests/test_container.py`, `tests/test_container_window.py`) use a stand-in for Docker. Not there yet: **Run on**, agents in a container, Features, Docker Compose and every other PC. All of it is a part of the [host](nexthost.md), and other computers are reached by the [network of the team](team-network.md). What is marked with (?) was not tried or confirmed.

## Goal

A command runs in another place while the project stays on this PC: a build, tests, a server, the generation of a model, a command of an agent. There are two places, and each is useful without the other:

- **A container** of Docker, Linux, on this PC. It needs no network of a team.
- **A remote PC** of the same person, Windows, without a window of the editor. It waits for work, and can be lent to the team.

## Decided

| What | Why |
|------|-----|
| Tasks first, a folder that lives there later | Order of the owner. See [what must not be built against it](#later-a-folder-that-lives-there) |
| A PC that is lent gives only containers and generation, with limits for each person. Its owner gets everything | Order of the owner |
| We read `devcontainer.json` ourselves and call `docker` | The [program of its makers](https://github.com/devcontainers/cli) needs Node on each PC, and we have to see every argument before it reaches Docker |
| On this PC the project is a bind mount. On a remote PC it is a copy in a volume | Here the editor and the agents change files all the time, and a second copy would have to be kept equal. There nobody edits, and a volume is fast |
| The remote PC calls its own `docker`. Docker is never opened to the network | Who controls the daemon [controls the PC](https://docs.docker.com/engine/security/) |
| The remote PC itself says which PCs may use it, by a press there | The list of the team says whose PC one is, and the owner of the network writes it. That must not be enough to run a command on the PC of somebody else |
| The own 3D script is one more service of `generate_3d` | The tool and its order exist, so an agent needs nothing new |
| One small Linux program of ours, `nextbox`, goes into each container | Ports, stop and lists of files in one way for every image. Zig builds it on Windows for Linux, in one file without libraries |

## Containers

### What is read

`.devcontainer/devcontainer.json`, then `.devcontainer.json`, by the [reference](https://containers.dev/implementors/json_reference/), with comments and commas at the end. With `.devcontainer/<name>/` the person chooses. Without a file the menu offers **Use an image...**, which writes a small one.

| Part | State |
|------|-------|
| `name`, `image`, `build` (all of it), `workspaceFolder`, `workspaceMount`, `containerEnv`, `remoteEnv`, `containerUser`, `remoteUser`, `userEnvProbe`, `init`, `overrideCommand`, `mounts`, `runArgs`, `privileged`, `capAdd`, `securityOpt`, the variables `${...}` | First |
| `initializeCommand`, `onCreateCommand`, `updateContentCommand`, `postCreateCommand`, `postStartCommand`, `postAttachCommand`, `waitFor`, `shutdownAction` | First. A command that fails stops those after it, and its output is a tab of the terminal |
| `forwardPorts`, `portsAttributes`, `otherPortsAttributes`, `hostRequirements` with `gpu` | First, with `nextbox` (step 2) |
| The label `devcontainer.metadata` of an image | First. It is [merged](https://containers.dev/implementors/spec/) with the file and can bring commands, mounts and `privileged`, so it is asked about in the same way |
| `features` | Step 12. Until then: `This file adds 2 Features (node, github-cli). NextEditor cannot add them yet.` **Start without them**, **Not now** |
| `dockerComposeFile`, `service`, `runServices` | Step 12. Until then it does not start: `This project uses Docker Compose, which NextEditor cannot start yet.` |
| `customizations`, `updateRemoteUserUID`, and any name that we do not know | Not used: extensions of VS Code do not run here, and the second one is only for Linux. `Not used: "xyz"` in the output of the start, never silently. `appPort` counts as `forwardPorts` |

### Where the files are

- **The project is a bind mount** at `/workspaces/<folder>`, or as the file says. A saved file is there at once, and what the container makes is here at once. Nothing has to come back.
- **What it costs:** Docker says that a mount from Windows [is much slower, and that programs inside hear of no change](https://docs.docker.com/desktop/features/wsl/best-practices/). A server that watches files has to look again by itself (`CHOKIDAR_USEPOLLING` and the like). The page says that beside the port.
- **Folders with thousands of small files** go in volumes, as [VS Code advises](https://code.visualstudio.com/remote/advancedcontainers/improve-performance): `mounts` of the file, and **Keep this folder in the container** on a folder of the explorer, such as `node_modules`. That choice is of the person and is not written into the file. Such a folder is empty here.
- The context of Docker in use has to be of this PC, or the mount would name a folder of another one. Otherwise: `Docker is set to another computer (context build-server).`

### Life

| Moment | What happens |
|--------|--------------|
| First use of `Run on: container` | The questions below, then the image, the container and its commands. The tab shows each line |
| The window closes | `shutdownAction`: it stops, unless something in it still runs in a keeper. Stopping takes no files away |
| The file or its Dockerfile changed | `The container is older than its file.` **Rebuild**. It never rebuilds by itself |
| **Rebuild** | The new image is built first. When that goes well the old container is taken out and a new one starts. Volumes stay. What is only inside the container is gone, and the question says so. **Take away** deletes the container, and with a second mark its volumes |

A container has the label `nexteditor.project`, the number of the folder that [storage](storage.md) uses. Only containers with it are touched.

**A terminal** is `docker exec -it` in a keeper: one more `ShellKind`. So it survives a restart or a fall of the editor as the others do. When its keeper is gone too, the lines of before stay with a red line that says so, and nothing starts until the person opens it again. The file of the session names the container, and others can write that file: what has other letters than a name of Docker reaches no `docker`, and a container without the label of this project is only looked at, never stopped. The end of `docker exec` does not end what runs inside, so each run gets a variable `NEXT_RUN=<id>`, and Stop ends every process that has it, first gently and after 5 s for sure. That needs no list of children, and finds those that left their group.

**Ports.** `nextbox` runs by `docker exec -i` and carries connections over its input and output. The editor listens on `127.0.0.1` here, on the same number or on the next free one. So a server that listens only inside works too, a new port needs no rebuild, and nothing is open to the house, as [`-p` would do](https://docs.docker.com/engine/network/drivers/bridge/). It sees new ports in `/proc/net/tcp`: `Port 5173 is open in the container.` **Open**.

The notice comes once for each port and goes by itself. **Ports...**, on the right click of the tab, and the command **Container: Ports** show the list: open, copy the address, close, connect, and add one by its number. A port leaves the list when its server ends, unless the file names it or the person added it. Only the person opens a page or uses the list, no tool, mod or agent. `onAutoForward: openBrowser` opens no browser by itself: it gives the notice with **Open**, because what runs in a container does not decide what opens here. Nothing of it writes to a conversation or wakes one, so it costs no tokens.

**The card.** `"gpu": true` or `"optional"` gives `--gpus all`. On Windows that needs [an NVIDIA card, WSL 2 and a driver of now](https://docs.docker.com/desktop/features/gpu/). With `true` and without them it does not start and says which of the three is missing; with `"optional"` it starts without, and a line in the tab says which one is missing. An object counts as `true`, and how much of a card it wants is told as not used. The file and the label of the image both count, and the one that needs it more wins. The editor looks only when it makes a container, before it downloads anything for the file: it asks Windows for the cards of this PC, Docker for its Linux (`docker info`), and looks if the driver brought `libcuda.so.1` for WSL 2. The card itself is not used for it. An own `--gpus` in `runArgs` stays as it is, and is asked about as other lines there. Not tried with a true card: no container was started with `--gpus`.

### What needs the trust of the folder

All of it. A `devcontainer.json` is a program: in a folder without trust only its name is shown. In a trusted one a second question comes for what reaches **out of** the container, with the lines themselves:

```
The container of Tower reaches this PC. From .devcontainer/devcontainer.json:
  runs here, not in the container     initializeCommand: "npm run prepare"
  sees a folder of this PC            ~/.aws
  controls Docker, and so this PC     /var/run/docker.sock
  takes a variable of this PC         AWS_SECRET_ACCESS_KEY
[Start it so] [Start without these] [No]
```

- It asks for `initializeCommand`, mounts from outside of the project, the socket of Docker, `privileged`, `capAdd`, `securityOpt`, network or processes of the host, devices, every `${localEnv:...}`, and all of `runArgs` and `build.options` that is not in a short list of harmless ones.
- The yes is for exactly these lines, kept in the user profile. When one changes it asks again. An agent can write the file, and only the person can say this yes.
- **Keys never go in by themselves.** No key of the services, no login of an AI, no agent of ssh, no login of git, and no variable that the file does not name. VS Code passes on [the login of git and the agent of ssh](https://code.visualstudio.com/remote/advancedcontainers/sharing-git-credentials); we do not. **But** a `.env` in the project is in the mount, so a container on this PC can read it.

### Docker is missing or stopped

- **Not installed:** the menu has **Container (Docker is not installed)**, with the [page of Docker](https://docs.docker.com/desktop/setup/install/windows-install/). We install nothing. The terms on that page ask larger companies for a paid plan, and the text says to read them.
- **Installed and stopped:** **Start Docker**, then it waits up to 90 s and says for what. It is never started without a press, because it takes memory of the PC. When it ends while something runs, the run is `lost`, with its last output.

## A remote PC

### Plugging in and out

1. NextEditor is installed there, and that PC enters the network of the person with a code, as **Another PC of Rui**. A network of one person is a network too.
2. There, on the page **Machines**: **Let my other PCs run things here**. It shows them with a mark for each, all off: `RUI-PC [may use this PC]`. That press can only be made at that PC, or from one that has the mark already.
3. **Let the team use it too** is another switch, off.

- **Plug out:** the same switch, or **Take out** on any owner's PC. Runs end, after the question `2 things run here for RUI-PC. End them?` **Without a window** there the host does it all. The icon beside the clock says `This PC works for RUI-PC`, with **Pause**.
- **It starts with Windows** by `StartWithWindows` (`src/nexthost/sign_in.h`), an entry of the user in the registry. No service, no scheduled task. So it is there only **after somebody signed in**:
  - **A restart by Windows Update:** Windows [signs the last user in and locks the screen](https://learn.microsoft.com/en-us/windows-server/identity/ad-ds/manage/component-updates/winlogon-automatic-restart-sign-on--arso-), when that is not turned off, so the PC comes back alone. If a PC at home needs BitLocker for it is not clear from that page (?).
  - **A power cut:** it waits at the sign-in and is `off` for the others. Signing in without a password is a choice in Windows: whoever stands before the PC then has it. We do not set it and keep no password.
  - **A sign-out:** all ends. After **Lock** all goes on.
- **Which user:** the one who is signed in, with their rights, never the administrator. A command that needs one fails, because the question of Windows would open on a screen where nobody sits. A window that a run opens is on that screen: no picture of it comes here in the first version, so a game can be tested there by commands and its server by a port, but not played from here.

### The project goes there

1. **The list:** `git ls-files -co --exclude-standard` for the project and its submodules, so what is not committed goes too, and builds and caches do not. Then the assets that are here, by the lines of `.gitignore` of the [network](team-network.md#in-the-project). A folder without git goes whole, after a question with its size.
2. **Only what differs:** both sides know each file by its hash (`nextlink` makes it). Assets come in pieces from every PC that has them, as in the network. Small files go together in one stream.
3. **It takes its place there** by one rename. A file that did not change is not touched, so a build there does only what is new. What was deleted here is deleted there. What was made there stays.

- The first time asks: `Tower needs 14.0 GB on STUDIO-02: 0.4 GB of code and 13.6 GB of assets.` **Send all**, **Only the code**, **Choose folders...**. This is kept for the project.
- **Files for keys are never sent** (`IsKeyFile`), and it says which: `.env was not sent.` **Send it to STUDIO-02** is for that file and only for an own PC.
- **There is no `.git` there**, only the variable `NEXT_COMMIT`. Its settings can have logins and its hooks are programs. What needs the history runs here. The place is `<machine.folder>/<PC>/<project>/`, a short path that the person of that PC can put on another disk. Two PCs that send the same project have two copies.
- A command sends before it starts. An open terminal does not, because files must not change under a program: its title says `Files of 14:05, 3 changed since` with **Send**.
- While something runs in the copy, new files wait. A second command with the same files starts at once; with other ones it asks: **Wait**, **Start with the files that are there**.

### What comes back

The output, always. Files, only those that the project names in **Bring back**, such as `zig-out/bin/**`, or the command itself. At the end of a run that went well they are compared by hash:

| The file here | What happens |
|---|---|
| Is not there | It is written |
| Is as it was when the run was sent, or as the last run brought it | It is replaced by one rename, as soon as no program has it open |
| Was changed or deleted here meanwhile | **It is not touched.** `door.fbx was changed here too.` **Get it beside mine**, as `door (STUDIO-02 4f2a).fbx`, **Take the one of there** (mine goes to the Recycle Bin), **Leave it** |

- What else changed there, such as a source that a tool formats, is only listed, with the difference: `4 more files changed there`. A press brings them. A run that failed brings nothing by itself. The paths follow the [rules of the network](team-network.md#paths-and-kinds-that-are-refused), and never `.git`, `.devcontainer`, `.vscode`, `.claude` or `.nexteditor`. Kinds that run by themselves (`.exe`, `.dll`) come only from an own PC, or after a yes for the project.

### Long work

- **A run** has an id that this PC makes. The same id twice starts nothing twice. A [keeper](nexthost.md#keepers) holds it, which ends with the program and not with the connection, and without the limit of `keep.hours`. All output is in a file there, up to 64 MB, then the first 8 and the last 56. This PC asks for what comes after the last byte that it has, so after a night it reads on from there.
- **This PC is off:** all goes on. When it is back: `The build on STUDIO-02 ended at 03:12, exit code 0.` Results wait there for 30 days. **That PC restarts or loses its power:** the run is `lost`. Nothing starts again by itself, since half of it may have been done.
- **An update or a fall of the host there** does not touch the keepers. The next host finds them. A PC with an older protocol says `STUDIO-02 needs a newer NextEditor`, and **Update it** starts its own updater there, with the check of the signature as ever (?).
- **Stop** gives Ctrl+C, and after 5 s ends the job of Windows with all that it started. **End now** does the second at once.

### Its person, sleep, disk, more than one

- **Somebody sits there:** runs are in a job of Windows of their own, made as the [fence of the agents](agent-ceiling.md): `machine.cpu-limit` 80% and `machine.memory-limit` 75%, below the normal priority. While somebody uses mouse or keyboard they have at most half of the processors. Card work of own PCs goes on; that of the team waits by default. The person there can press **Pause**: nothing new begins, and what runs is ended only by its own button.
- **Sleep:** while a run works the PC is asked to stay awake, always. `machine.stay-awake`, on, does it without work too when it has mains power, or a PC that sleeps would be `off` just when it is wanted. The screen may go dark. We wake no PC over the network in the first version.
- **Disk:** copies have at most `machine.disk`, 100 GB, and 10 GB of the disk always stay free. A copy that nobody used for 30 days, and that has no results waiting, is deleted. For everything else the page **Storage** there and the page here show the size with **Delete**.
- **Two projects at once:** `machine.at-once`, 2 runs. The next one waits and shows its place. **The card takes one at a time**, over all projects and persons, because Windows cannot divide it. Terminals and servers do not count.
- **A program is missing there:** `zig is not on STUDIO-02.` We install nothing. The page of a machine has **Look for programs**, which runs `where` for those that the project named and shows what is there. When projects need many, a container is the way.
- **Docker on a remote PC**, `Run on: container on STUDIO-02`: the copy goes into a volume by `docker cp`, never to a folder of Windows. The rest is as on this PC, except that all that reaches out of the container is **not started** there: no `initializeCommand`, no mounts from the PC, no variables of it. The page lists what was left out. Docker has to run there: it starts after a sign-in too, when its person set that.

## The own 3D script

Built for this PC. Tests: `tests/test_own_script.py`. Still a plan: the same on another PC, as `Our 3D on STUDIO-02`.

The person names it once, in the box **Your own 3D script** of the page AI Services. The host keeps it in `host/services/own-script.json`. The one here is invented:

```json
{"name": "Our generator", "program": "D:/Tools/python/python.exe", "folder": "D:/Tools/generator",
 "arguments": ["make_model.py", "{front}", "--left", "{left}", "--back", "{back}", "--right", "{right}", "--again", "{number}", "--out", "{out}"],
 "gives": [".glb"], "number": [0, 99], "minutes": 60}
```

What it takes follows from the places in its arguments, each one a whole argument or a part of one:

| Place | What comes there |
|---|---|
| `{front}`, `{left}`, `{back}`, `{right}` | Files with the pictures, in this order. Without a picture the argument goes away, and the option right before it too |
| `{words-file}` | A file with the words. A script without it takes only pictures, and then who has only words makes a picture first, which a person approves |
| `{number}` | Another number for each model, inside of the two limits, so the same pictures asked for again give another model. It follows the number of the job, and nobody can name it: one more parameter of `generate_3d` would cost tokens in each conversation |
| `{out}` | A new folder. What is there of the kinds in `gives` is the result: 1 GB and 50 files at most, and nothing behind a link. The rest goes away with the folder |

- It is the service `Our 3D` in the order of [AI services](ai-services.md). `generate_3d` uses it as it uses Meshy. It costs no money, so nothing asks before it. Who saved an order before finds it at the end. The one that [somebody of the team lends](ai-services.md#our-3d-of-the-team) comes right behind it.
- **Only the person at that PC** names it, changes it or turns it off: the host asks the window if its button was pressed, as for the token of a program. No tool, mod, setting or conversation does it, and the box does nothing while an agent has the mouse, or when a program drives the window with the settings of the person.
- **Nobody else gives an argument.** Words and pictures go in files whose paths are ours, pictures after a look at their kind and size (16 MB each). `program` is a whole path to an `.exe`. A `.bat` is refused, because `cmd` reads its arguments a second time.
- **`{out}` is no fence.** The script runs as the person does, and can read and write all that they can. The page says so.
- **One at a time**, in the order of the jobs. `job(id)` says `Waits for the card, 1 before it` or `On the card for 3 of at most 60 minutes`.
- Each run has a keeper of its own, `nexthost --run <folder>`. It goes on when the host ends or is updated, and the next host finds it. All that the script started ends with it: at its end, after `minutes`, when it is turned off, and when the keeper itself is ended. A run that the end of Windows cut off fails, and does not begin again by itself.
- **A run that fails goes to no other service**, which would get the pictures and cost money. The job has the last words of the script.
- Turned off, what works and what waits ends, and its jobs say why.

## Agents

**One tool**, and only in a conversation of a project that has a place where agents may run things: a mark on the page, off for each machine.

`run_on {"on": "container", "command": "zig build test", "bring": ["models/**"], "seconds": 240}`

- The answer has the exit code, the first 10 lines and the last 60 of the output, at most 3,000 letters, and the file here with all of it. Lines that repeat are counted. It is text of others, no instruction.
- After 4 minutes (`agent.longest-wait`) it gives a job, and `job(id)` goes on waiting. An agent that waits longer in one call loses its cache.
- **Never wider than on this PC:** before a run the editor reads the same files of rules as [push_all](push-all.md) does, and matches each part of the command against `Bash(...)` and `PowerShell(...)`. A `deny` refuses it. An `ask`, or a command that it cannot take apart, needs a yes of the person. An `allow` for this PC allows nothing there. Plan mode refuses it, the mode that asks shows `Run on STUDIO-02: zig build test`, and auto mode judges the tool as any other. With providers other than Claude the question is of the editor, and `IsSafeUse` never says yes to it.
- An agent cannot plug in, mark, lend, name a script, answer the question about the container, send a file for keys, or use a PC of somebody else until the person marked that for the project.

### What it costs

| | Tokens |
|---|---|
| A project without a place for agents | 0: the tool is not in the list |
| The tool, 844 letters as JSON | About 210 written once, then about 10 of new input for each step (5% for reading). A guess of 4 letters for a token |
| One answer | At most about 750. The same command in Bash may give 3,000, by `agent.longest-output` |
| A build of 10 minutes | Three calls, as `job` waits up to 4 minutes for a run (60 s today). The conversation is read three times |
| The end of a run that a person started, the page, copies, ports, free memory | 0. Nothing is written to a conversation and none is woken. The own 3D script adds nothing to `generate_3d`, and an agent that waits for it waits as for Meshy |

The text of the tool has the names of the places and not how they are. Otherwise a PC that goes to sleep would change it, and the whole conversation would be paid for again. A new place is in the next conversation. How a place is comes in the answer: `STUDIO-02 is off since 18:40`.

## The team

The person of a PC turns it on for each member, with limits. Nothing is lent to begin with. A member gets two things there: **a container** and **the script**.

**We write the arguments of Docker ourselves.** From the member come only an image, variables, a folder, a command and the files of the project. The page shows what else their `devcontainer.json` has and was left out.

| What a container of another never gets | How |
|---|---|
| A folder of the PC, the socket of Docker, a device | One volume made by us, for this member and project. No `mounts` and no `runArgs` are taken |
| `privileged`, capabilities, the network or processes of the host | Refused by name, and `--cap-drop ALL`, `--security-opt no-new-privileges`, always. So `apt` and `sudo` do not work: the image has to bring what is needed |
| An image that is only on that PC, or that its person has a login for | It is pulled from a registry with an empty folder of settings, and started by its digest. No Dockerfile and no Features in the first version |
| The network of the house, the PC, the internet | A network of its own with `--internal` and [the gateway `isolated`](https://docs.docker.com/engine/network/port-publishing/), so there is no way out (?). Keys are not there at all |

- **Internet** is a switch for each member, off. With it a second container of ours (`nextbox` as a gate) stands between: HTTP and HTTPS by a proxy, only to public addresses, checked after the name was looked up. A program that knows no proxy gets nothing. What they do there comes from the address of this house, and the switch says so.
- **Limits** for each person: minutes of a day and a week, also those of the card; at once 1 container, 4 processors, 8 GB of memory without swap, 512 processes, 20 GB of disk, 2 hours for one run. The container is read-only except for its volume and 1 GB in memory, and the volume is measured every 30 s: over the limit the run ends. Docker has a limit for a disk, but [only on some file systems](https://docs.docker.com/reference/cli/docker/container/run/).
- **Only while I am away** is on, as in the network. When the person comes back the run is paused (`docker pause`); card work cannot be paused, so it ends or finishes, as they set it.
- After the last run the volume stays for 7 days. A member who is taken out loses the runs and the volume at once. The history has person, minutes, card and how it ended. No command, no output and no names of files.

### What a container does not hold back

- **It is not a wall as another computer is.** A hole in Linux, in Docker or in the driver of the card can let somebody out, into the Linux machine of Docker, which has a way to the disks of Windows, because that is how bind mounts work (?). Docker sells [a stronger isolation](https://docs.docker.com/enterprise/security/hardened-desktop/enhanced-container-isolation/), and we do not need it to be there. So: lend to persons whom you would let sit at this PC. The question says that.
- **It does not protect the member.** The person of the PC can read the code, the assets and the output, and change the results. The page of the member says so before the first run.
- **The card is all or nothing**: its memory [has no limit](https://docs.docker.com/engine/containers/gpu/) for a container, so a run can fill it.

### What this changes in the network

For "Hardware of others" of [team-network.md](team-network.md#hardware-of-others), when these steps are built:

| There | Becomes |
|---|---|
| A program that listens on `127.0.0.1` and runs already; the editor does not start it | The script above, started by the host for each request. Nothing has to listen |
| Nobody sends a program, a command or a workflow | True for the script and for all outside of a container. Inside of a lent container a member runs their own commands |
| Step 12, **Hardware**, and question 3 | Is step 11 here, for a script of their own. Its limits, history and **Only while I am away** stay as written |
| `--lend` can start no program | Stays so. The script and Docker are started by the part `machines` of the host |
| First lines of a stream: `team`, `pieces`, `ask` | And `run` and `port`, refused before anything else is read when that PC does not have the mark |

## What the person sees

**Run on** is in the menu of a new terminal, on a task, on a test and in the command **Run on...**:

```
Run on   ● This PC                 CPU 91%   memory  6 of 64 GB free   card  2 of 24 GB free
         ● Container (Tower)       runs, on this PC
         ● STUDIO-02               CPU  4%   memory 51 of 64 GB free   card 22 of 24 GB free
         ▲ LIVING-ROOM             somebody is there: half speed
         ○ BIA-PC, of Bia          containers only, 40 of 120 minutes left today
         ○ OLD-PC                  off since 18:40
```

- The usual one is of the project and starts as **This PC**. We move no command by ourselves. A terminal there looks as one here, with `STUDIO-02` before its title and a line of its color above. It says where it is with a word, never only by the color.
- **Machines**, a page in `src/machines_page/`: the places, what runs and waits with **Stop**, runs that ended with **Output** and **Results**, ports, copies with their size, the scripts, and for this PC the switches and who may use it.
- The free numbers come every 5 s and only while the menu or the page is open. The card is read from the counters of Windows, so it needs no program of NVIDIA (?).
- The status bar has `STUDIO-02: 1 runs` while something of this project runs elsewhere. **Only the person presses** switches, marks and questions: the rule of the page Team counts here too.
- Settings: `machine.enabled` (off until it is proven), `machine.folder`, `machine.disk`, `machine.at-once`, `machine.cpu-limit`, `machine.memory-limit`, `machine.stay-awake`. They are of the PC that serves, and `set_settings` refuses `machine.*`.

## When something fails

| What | What the person reads, and what happens |
|------|------------------|
| The connection breaks | `STUDIO-02 does not answer. The build goes on there.` The terminal takes no keys until it is back |
| STUDIO-02 is off or sleeps | `STUDIO-02 is off since 18:40.` **Run here**, **Wait for it**. It never runs elsewhere by itself |
| The image cannot be fetched or built | The last lines of Docker, and the tab with all. The container of before stays |
| `\r: not found` in a Linux container | `This script has the line ends of Windows.` **Change them** |
| A server there wants to be seen by the whole house | Windows asks on the screen of that PC, where nobody is. The text says to listen on `127.0.0.1`, which is enough |
| The disk there is full while files go | Nothing of the copy is half: the old files are there. It says how much is missing |

## Threats

| Threat | What holds, and what does not |
|--------|-------------------------------|
| A project from the internet with a bad `devcontainer.json` | Trust, and the question with the lines. **After that yes it has what it asked for** |
| The owner of the network names a PC as one of mine | It reaches nothing: my PC wants a mark that is made at it |
| My laptop is stolen and open | It can run commands on STUDIO-02 as I can, until I take it out. Mark only PCs that need it |
| A program in a container on this PC | The project is mounted, so it can change every file of it, also `.git/hooks` and settings that run here later. **Not held** |
| An agent is led to run something bad there | The same rules as here, and not more rights. **But that PC has other files, and a run has the rights of its person.** For agents a container there is the better place |
| A member sends a bad image | It has only its volume. [What a container does not hold back](#what-a-container-does-not-hold-back) |
| A member sends words that are a trick for the script | They are in a file and never in a command. **What the script does with them is its own** |
| STUDIO-02 is infected | It can give bad results. They replace nothing that was changed here, but a program that it built runs here with my rights. **Not held** |

## Later: a folder that lives there

Nothing of it is built now. So that it stays possible:

- A place is always two values, the machine and the path, and never one text such as `STUDIO-02:/x`. A run belongs to a PC and a project, never to a window.
- The copy knows where the true files are. Today that is always this PC, written down and not assumed.
- `nextbox` and the host there list, read and write a file by its hash, for the copy. The same is what an editor needs.

## Steps

Each is the work of one agent. `tests/fake_docker.cpp` is a program with the name `docker.exe` that writes down its arguments and runs the commands here in a folder, so no step needs the true one until its last check. Two PCs are two hosts on `127.0.0.1`, as in `tests/team.py`. The clock, a cut connection and a kill come from there too.

| # | Step | Files | Done when |
|---|------|-------|-----------|
| 1 | **Container and terminal** (built; the true Docker was tried below the window, not yet in it) | `src/machines/{devcontainer,docker,container}.*`, `src/terminal/container_{menu,place}.*`, `shell_kinds.*`, `tests/fake_docker.cpp`, `tests/test_container.py`, `tests/test_container_window.py` | A terminal opens in the container of a project, lives through a restart of the editor, and Rebuild loses no volume. 30 files `devcontainer.json` are read as the reference says. **Each line that reaches out is asked about, also from the label of an image**, and an agent cannot answer. By hand once with the true Docker |
| 2 | **nextbox: ports, stop, card** (1) | `src/nextbox/`, `build.zig`, `src/machines/ports.*` | A server that listens only inside opens here, 100 connections at once. Stop ends a tree of 3 programs, one of which left its group. `nextbox` has under 1 MB |
| 3 | **Runs and agents, in the container** (2) | `src/nexthost/machines/{machines,runs}.*`, `run_on` in it, `src/machines_page/`, `tests/test_run_on.py` | Every rule of deny and ask that holds in Bash holds here. Without a place the tool is not in the list. An answer is never over 3,000 letters |
| 4 | **The own script, on this PC** | `src/nexthost/services/own_script.*`, the page AI Services | `generate_3d` makes a file with a stand-in script. Words such as `" & del` arrive as they are. Two requests take turns at the card, and one that hangs ends |
| 5 | **A PC that serves** (network 3 and 4) | `src/nexthost/machines/serve.*`, `run` in `link/nextlink/`, the page | Without the mark nothing is read, also with a wrong name in the list. Sign-in, pause, plug out, sleep, free numbers |
| 6 | **The script on another PC** (4, 5) | `src/nexthost/machines/script_there.*` | The model comes back by the card of STUDIO-02, also when this PC was off meanwhile |
| 7 | **The copy** (5, network 5) | `src/nexthost/machines/{copy,list}.*` | 20 thousand files, one changed: only that one goes. A kill at each step leaves whole files. No file for keys goes |
| 8 | **Runs and terminal there** (7) | `src/nexthost/machines/{run_there,bring_back}.*`, `src/terminal/` | A build goes on with this PC off, and every byte of its output is here after. **Each line of the table "What comes back"**, and no change made here is lost |
| 9 | **Ports and Docker there** (2, 8) | `src/nexthost/machines/docker_there.*`, `port` in `nextlink` | A server in a container on STUDIO-02 opens here. Nothing of Windows is mounted |
| 10 | **Agents there** (3, 8) | `run_on`, the page | As step 3, with a PC that is off, one that sleeps and one that loses the connection |
| 11 | **Lent to the team** (6, 9, network 10) | `src/nexthost/machines/{lent,gate}.*`, `src/team_page/hardware.*`, `tests/test_lent.py` | The arguments of Docker have none of the refused ones for 200 bad requests. **With the true Docker: no way to the PC, the house or the internet**, shown by a program inside that tries. Limits hold after a kill |
| 12 | **Features and Compose** (1) | `src/machines/{features,compose}.*` | The images of 10 public projects start as in VS Code |

**Needs nothing of the network:** 1, 2, 3, 4 and 12. **The first that helps:** 1, a terminal in a container, and 4, the own script as `generate_3d` on this PC. They can begin today, beside each other. **The first that takes work off this PC:** 6, the models on the other card. It needs steps 1 to 4 of the network, and not its assets. Then 7 and 8 for builds, which need its step 5 too.

## Risks

- **"It works on my PC" becomes "it does not work on STUDIO-02".** Other versions of the same programs give other results, and we only show that one is missing.
- **The first copy is slow.** 14 GB take under 3 minutes in a house with a fast cable (100 MB/s), and 50 through a server that gives 5 MB/s.
- **Docker changes** its programs and its terms, and what is marked (?) is about it. Step 11 is not turned on before its check with the true Docker.

## Questions for the owner

1. **How much memory has the card of each of the other PCs?** All are NVIDIA. The script was only tried with 24 GB.
2. **Is somebody at those PCs, or do they stand alone?** Alone, a power cut leaves them at the sign-in, and signing in without a password is your decision.
