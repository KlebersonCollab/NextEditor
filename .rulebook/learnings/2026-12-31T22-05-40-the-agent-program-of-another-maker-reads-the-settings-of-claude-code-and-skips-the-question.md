# The agent program of another maker reads the settings of Claude Code and skips the question
**Source**: manual
**Date**: 2026-12-31
**Technique**: native-editor
**Check**: For each maker, before the mode Default is called ready: one true short prompt that writes a file, on a computer whose Claude Code allows everything, must bring the question
**Proven**: yes
Cause: Grok reads ~/.claude/settings.json (default mode auto, allow rules) and its own rules, so in Default it changed files and ran commands without a question, and the lock of the steps did not stop it. The mode that the editor shows is not what the program does. Fix: the editor gives its own process of Grok a plugin (python/grok_asks, --plugin-dir) whose hook asks the editor; the settings of the person stay as they are. A fake program did not show it: only the true one reads those files.