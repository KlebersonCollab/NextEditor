---
type: added
---
- **The editor keeps the work of each conversation going** (`agent.keep-going`, on by default): when a model ends its turn with something open in its list, a report that it read over or an agent that stands still, the editor tells it to go on, whichever model it is. After a limit it goes on by itself when the limit returns, also after a restart. It is silent when you stopped it, when it asks you something and when nothing is left, so a question and its answer cost nothing more. Each such message costs one turn of that model, about 120 new tokens and the conversation read again from the cache. After 3 that move nothing it ends with "Stopped with work left".
