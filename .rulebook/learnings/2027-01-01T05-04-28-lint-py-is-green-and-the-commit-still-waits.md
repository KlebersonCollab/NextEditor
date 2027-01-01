# lint.py is green and the commit still waits
**Source**: manual
**Date**: 2027-01-01
**Technique**: agent-briefs
**Check**: python tests/test_look.py after each change in src/, before an agent hands back.
**Proven**: yes
Cause: the hook of the commit also runs tests/test_look.py (rules of the look, such as PushText), which lint.py does not. An agent left ImGui::PushFont in the panel Work and two commits waited 50 minutes. Fix: the line, and brief-common.md names the test.