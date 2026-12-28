# Nothing on the owner's computer is tied to one processor
**Source**: manual
**Date**: 2026-12-27
**Technique**: native-editor
**Check**: Guardrails of the editor: the job of the agents fixes the affinity, so that no program of them can choose its processors; a review refuses SetProcessAffinityMask, start /affinity and taskset in scripts and tests.
Cause (strong evidence, mechanism not proven): zig-out/gate/slow.py tied the test editors to processor 0 to imitate the runner of the CI. It was in use at both hangs of 2026-12-27 (18:42, reboot; 19:27, every command of the agents in three windows stood still for 5 minutes, an ls included, and went on in the second in which the window that ran it closed). The coordinator first blamed the total load, and the 40% ceiling did not prevent the second hang. Fix: the script is blocked; a slow computer is proven on the CI.