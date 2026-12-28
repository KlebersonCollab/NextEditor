# Agents share one PC: a ceiling of CPU for all of them, not advice in the brief
**Source**: manual
**Date**: 2026-12-27
**Technique**: native-editor
**Check**: zig-out/gate/burn.py under the ceiling: 16 busy processes stay near it. In the editor: a test of the job of the agents
Cause: five agents each ran a build of zig on all 16 cores and up to 8 hidden editors at once in the same folder; on 2026-12-27 at 18:45 the PC of the owner stopped answering and had to be restarted, while a build and three runs of tests were going on. That it was the load is likely, not proven: Windows wrote no error of memory, video or disk. Fix: the claude program and all that it starts are in a job of Windows with a hard ceiling of CPU and a priority below normal; at most two agents that build or test at the same time.