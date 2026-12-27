# A window opened from inside of an editor ends with that editor
**Source**: manual
**Date**: 2026-12-27
**Technique**: native-editor
**Check**: tests/test_update.py WorkingWindowsTest
**Proven**: yes
Cause: every child of the editor is in a job with KILL_ON_JOB_CLOSE, so a window opened by an agent or a terminal was killed when that editor restarted, and nothing brought it back. Fix: a visible window starts again as a child of the desktop (StartApart in src/platform/process.cpp). Do not use BREAKAWAY_OK on the job: Git Bash would take the children of an agent out of it. Also: a process that is ending has no program name any more but still runs, so wait for the process and not for the list (src/update/update_main.cpp).