# Tests wait for what they press, not for a number of frames
**Source**: manual
**Date**: 2026-12-27
**Technique**: native-editor
**Check**: In a new test, each press of something that appears later has a 'see' before it; grep for 'wait' followed by a press in tests/
**Proven**: yes
Cause: steps such as 'wait 20' before a press passed on a free machine and failed in the pre-push gate, when other builds used the cores: the button was not on the window yet. Fix: 'see <name>' (waits until the name is on the window) or wait_until in place of frames and sleeps; and never a test run while git push runs the gate in its hook.