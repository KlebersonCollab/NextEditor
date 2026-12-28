# An agent that was resumed keeps the identity of the agent, not of the tool that resumed it
**Source**: manual
**Date**: 2026-12-27
**Technique**: native-editor
**Check**: A test resumes an agent by SendMessage and compares the face and the name of the list with those of the timeline (agentFaces).
Cause: the list of Work named each run after the tool that started it. After a restart every agent is resumed by SendMessage, so all had one name and one face, while the chips and the timeline used the first agent. The tests only had agents that were started once. Fix: one place says which agent a run belongs to, and the list, the chips, the timeline and the filter use it.