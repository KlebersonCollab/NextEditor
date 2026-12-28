# A hidden editor of a test shares the clipboard of the person
**Source**: manual
**Date**: 2026-12-28
**Technique**: native-editor
**Check**: GetClipboardSequenceNumber is the same before and after the tests that copy
**Proven**: yes
ImGui on Windows copies to the real clipboard, also from a hidden window, so a test with Ctrl+C replaced what the person had copied. Host::Start gives a hidden editor a clipboard in memory.