# Changing text must not be part of the id of a button
**Source**: manual
**Date**: 2026-12-31
**Technique**: native-editor
**Check**: test_plugins.PluginStatusTest.test_a_click_arrives_while_the_text_changes; grep for a changing text before ## in ImGui names
Cause: ImGui::Button(text + ##id) hashes the text too, so a text that changes between press and release is another button and the click is lost; tests of the menu were red 1 in 40. Fix: ### before the id.