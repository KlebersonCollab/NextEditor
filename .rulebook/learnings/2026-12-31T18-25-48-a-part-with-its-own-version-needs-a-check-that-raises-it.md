# A part with its own version needs a check that raises it
**Source**: manual
**Date**: 2026-12-31
**Technique**: release
**Check**: python scripts/lint.py; test_tools.ExtensionVersionTest
The Chrome extension changed four times and stayed 1.0.0, because nothing compared its files with its version. Fix: scripts/extension.sum keeps the version with the sum of the files, scripts/lint.py refuses another sum, scripts/extension_version.py raises the number.