# Fence around the programs of the agents

## Goal

Nothing that an agent starts takes the computer from the person: a build, a test run, or a program that starts itself without end.

## Settings

Only the person changes them, and a change counts at once for all the windows. 0 is no limit.

| Setting | Default | The most that all the agents of all the windows have together, with all that they start |
|---------|---------|--------------|
| `agent.cpu-limit` | 40 | Percent of the processors of the computer |
| `agent.memory-limit` | 75 | Percent of the memory of the computer, up to 90, so that something always stays for the person |
| `agent.program-limit` | 800 | Programs open at the same time |

## What a program gets

| Limit | What happens at it |
|-------|--------------------|
| Processor | It runs slower |
| Memory | Windows gives it no more, as on a computer whose memory is full: an exception in C++ and Python, an error of the compiler. The log says it once |
| Programs | The next one does not start, with the error 1816 of Windows. A conversation that needs Claude Code for itself says why it did not start |
| Processors that it may use | They are the same for all, and a program cannot choose its own: `SetProcessAffinityMask` answers yes and changes nothing |

They also run below the normal priority, with or without a limit.

## Processors for the person

The two first of the fastest cores are never of the agents, with both processors of each core: two programs on one core slow each other down, and Windows does the work of the devices on the first ones. It is never more than a half of the computer.

| Computer | Free for the person | Why |
|----------|---------------------|-----|
| 16 cores, 32 processors | 4 processors | |
| 3 cores, 6 processors | 2 processors | Two cores would be more than a half |
| 3 or 4 processors | 1 processor | Two would make every build take twice as long |
| 1 or 2 processors | none | The priority is what helps there |
| More than 64 processors | none | Windows counts them in groups, and this limit takes only one group |

`platform/processors.h` has the rule, checked for each computer of the table when the editor is built.

## How it works

- `platform/agent_ceiling.cpp` keeps a job of Windows with a name, `Local\NextEditor-agents-<folder of the settings>`, which all the windows open. Inside of it each window has a job of its own, which ends its programs when the window ends.
- The conversations and the meters of the accounts are under it. The login is not, because it opens the browser of the person. The editor, its terminals, the plugins and the tools in Python are not.
- The first window gives the job its limits. One that opens later leaves them as they are, and after that the last change wins for all. A job without the processors, from an editor of before, gets what it did not have, and so does one from which a program took them away, in 2 seconds.
- When Windows refuses the shared job, the window has the same limits for itself, and the log says so.
- An editor that an agent opens is under the fence of that agent too. A limit inside of another counts from the one outside: 10% inside of 40% is 4% of the computer.
- The status bar shows what they use every 2 seconds, such as "CPU 23%" or "CPU 40% (limit)", and nothing while no program of them runs.
- A program that starts agents for the windows, as [nexthost](nexthost.md) will, has to open the same fence first.

## Limits

- A program can still put its own threads on one of the processors that it may use, or start others in a job of its own with fewer processors. It can never take those of the person, or have more than the fence gives.
- A program that knows the name of the job, which runs as the same user of Windows, can change its limits. Only one that wants to do that will, and it is not what the fence is for.
- What a service of Windows starts for a program is not under it, such as a scheduled task or a process made through WMI.
- It does not hold the disk or the video card.

From the documentation of Microsoft, and measured by `tests/test_ceiling.py`: [Nested Jobs](https://learn.microsoft.com/windows/win32/procthread/nested-jobs), [JOBOBJECT_BASIC_LIMIT_INFORMATION](https://learn.microsoft.com/windows/win32/api/winnt/ns-winnt-jobobject_basic_limit_information), [Job Objects](https://learn.microsoft.com/windows/win32/procthread/job-objects). In one thing Windows 11 does not do what they say: a program for which the job has no room is not ended, so the editor ends it.
