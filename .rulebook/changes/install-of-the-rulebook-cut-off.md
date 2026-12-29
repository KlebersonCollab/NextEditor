---
type: security
---
- **An install of the rulebook that is cut off leaves no permission:** when the editor closed or crashed while it installed the rulebook, the folder could keep permissions for the agents that nobody gave, and counted as installed. The next start of the editor, in any folder, takes them back before an agent starts, keeps what you changed there in the meantime, says so, and the folder counts as not installed.
