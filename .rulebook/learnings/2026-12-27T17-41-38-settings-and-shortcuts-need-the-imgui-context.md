# Settings and shortcuts need the ImGui context
**Source**: manual
**Date**: 2026-12-27
**Technique**: native-editor
**Check**: Any test of tests/ that opens the editor
The first run crashed because ShortcutSettings asked ImGui for key names before the window existed. Fix: PrepareSettings runs after host.Open in src/app/main.cpp.