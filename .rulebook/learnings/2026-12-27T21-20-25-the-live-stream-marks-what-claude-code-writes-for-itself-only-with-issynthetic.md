# The live stream marks what Claude Code writes for itself only with isSynthetic
**Source**: manual
**Date**: 2026-12-27
**Technique**: native-editor
**Check**: tests/test_agent.py CompactionTest and test_what_claude_code_writes_for_itself_is_not_of_the_person
**Proven**: yes
Cause: the summary of a compaction showed as a message of the person, only live. The file of the conversation says isMeta or isCompactSummary, but the stream of claude.exe 2.1.358 sends the same message with string content and only isSynthetic:true; hook feedback, sources of images and texts of skills come the same way. The fake Claude sent isMeta on the stream, which the real program never does, so the tests agreed with us. Fix: timeline.cpp takes the three flags as one (IsOfClaudeCode), also inside of agents, and fake_claude.py sends the live form. Before a new kind of message, print the lines of a short real conversation and copy their form into fake_claude.py.