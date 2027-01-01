# A test folder can refuse to go for a moment after the editor ended
**Source**: manual
**Date**: 2027-01-01
**Technique**: testing
**Check**: Tests clean with remove of tests/editor.py and never with a bare shutil.rmtree.
Cause: on the runner of GitHub a file came into the folder while the test cleaned it, and the removal failed with WinError 145 (folder not empty), so a good test was red. Fix: remove in tests/editor.py tries again for a short time (commit 823447f).