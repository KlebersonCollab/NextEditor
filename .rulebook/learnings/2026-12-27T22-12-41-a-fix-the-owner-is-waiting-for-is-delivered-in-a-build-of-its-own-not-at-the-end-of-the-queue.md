# A fix the owner is waiting for is delivered in a build of its own, not at the end of the queue
**Source**: manual
**Date**: 2026-12-27
**Technique**: delivery
**Check**: On every hand-back that closes a complaint: compare the time of the program in use (path of the process) with the time of the fix; if the program is older, the next step is the question about the restart, before any new work.
Cause: the internal text of Claude Code in the chat was fixed and built at 18:24, but the coordinator held the installation until other agents ended and the whole tree passed the gate, so the owner met the same bug again and had to complain a second time. The window also ran from zig-out/bin, where the editor offers no update. Fix: when a fix that the owner complained about has a build that passed its tests, ask at once for the restart with that build; the other work goes on after it, from the disk.