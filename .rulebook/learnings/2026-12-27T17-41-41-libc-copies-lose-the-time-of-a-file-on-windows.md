# libc++ copies lose the time of a file on Windows
**Source**: manual
**Date**: 2026-12-27
**Technique**: native-editor
**Check**: tests/test_update.py test_restart_without_a_new_build_only_opens_again
fs::copy gives the copy a new time, so the editor could not tell one build from another. Fix: CopyFileW in src/update/update_main.cpp.