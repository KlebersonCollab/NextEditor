# Tests must not hold the build that zig writes
**Source**: manual
**Date**: 2026-12-27
**Technique**: native-editor
**Check**: python scripts/gate.py while an editor is open
Editors that tests start from zig-out/bin lock nexteditor.exe, and zig build then ends with AccessDenied. Fix: give the tests another build with --prefix and NEXTEDITOR_PROGRAM, as scripts/gate.py does.