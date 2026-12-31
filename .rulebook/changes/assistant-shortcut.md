---
type: added
---
- Ctrl+Alt+J opens the bar of the assistant from any program, and hides it again. An icon beside the clock does too, with the number of things that wait for you. Keys that another program has already are refused, and the bar says so. `assistant.shortcut` has the keys.
- "How is it going" on the bar is answered from what the windows reported, without a model and without tokens. With no window open it names the projects that were open before.
- The assistant tells what happened in fixed sentences, which cost no tokens: a long answer ended, a window fell, an account is at its limit. After a push to GitHub it asks your `gh` once a minute how the runs go, and says when they failed. Each kind can be off, only a number on the icon, or bring the bar.
