# What several windows remember belongs to a project, and a conversation goes on where it is
**Source**: manual
**Date**: 2026-12-27
**Technique**: native-editor
**Check**: tests/test_agent.py ProjectAccountTest: two hidden editors with one store, different accounts, both restarted; account and session have to be the same
**Proven**: yes
assistant.json had one account for all the folders, so the last window that chose won at the next start, and Conversation::Start took that account and not the one written with the conversation, which made a fork (--fork-session): a new session whose stopped agents could not be resumed. Fix: projects.<folder>.account for the window, Conversation::GoesOnWith for each conversation, and FileTurn (assistant.json.lock) around reading and writing the file, where each window changes only its part.