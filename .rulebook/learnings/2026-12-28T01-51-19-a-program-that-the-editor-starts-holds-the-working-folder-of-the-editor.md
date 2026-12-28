# A program that the editor starts holds the working folder of the editor
**Source**: manual
**Date**: 2026-12-28
**Technique**: native-editor
**Check**: test_update: test_new_build_takes_the_place_of_an_editor_that_began_in_its_own_folder
**Proven**: yes
The Explorer starts a program in the folder of the program. The updater got that folder from the editor, and Windows does not move a folder that a program is in, so the swap of app/current failed. The installed editor now leaves app/current when it starts. A test has to start the editor with cwd=app/current, because the tests start in tests/ and never saw it.