# ImGui frees the id stack of a window that was not drawn for a minute
**Source**: manual
**Date**: 2026-12-27
**Technique**: native-editor
**Check**: tests/test_agent.py WorkStaysStillTest test_the_steps_come_back_after_a_page_was_open_for_longer_than_a_minute, with the step 'later 61' of the driver; grep src for FindWindowBy and for GetID or GetWindowScrollbarID on a window that is not GetCurrentWindow()
**Proven**: yes
Cause: DrawWork asked for the id of the scroll bar of ##work before its BeginChild, through FindWindowByID. ImGui clears IDStack of a window that was not drawn for io.ConfigMemoryCompactTimer (60 s, GcCompactTransientWindowBuffers), so GetID read back() of an empty vector at 0xFFFFFFFFFFFFFFFC when the person came back from the page of the accounts, or from anything else that hid the column for a minute. Fix: ask for ids only of the window that is current, and keep the id for the next frame (Place::workBar in src/agent/assistant_view.cpp). Of a window that is not current read only its place, scroll, parents and flags.