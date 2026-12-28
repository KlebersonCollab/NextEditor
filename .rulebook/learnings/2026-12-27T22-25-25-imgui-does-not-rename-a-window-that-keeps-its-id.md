# ImGui does not rename a window that keeps its id
**Source**: manual
**Date**: 2026-12-27
**Technique**: native-editor
**Check**: tests/test_mods.py PanelTest test_column_before_the_file_leaves_the_keyboard_in_it
**Proven**: yes
Cause: the block of a group was named by its order (##center2), so a column put before it gave the text another ImGui window, which lost the keyboard and the scroll. With ##center2###group5 the id stays, but window->Name keeps the first name, so names of items on the window went stale. Fix: one constant name per group (##group5), and the name that a person or a test uses is kept apart by window id (NameBlock in src/ui/item_names.cpp).