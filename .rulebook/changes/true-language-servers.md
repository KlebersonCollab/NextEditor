---
type: fixed
---
- Rename Symbol waits while a language server such as clangd still reads the project, and says how far it is. Before, it could change only a part of the places and break the code. Find All References says when places can be missing. Without a `compile_commands.json`, where clangd knows only the open files, both say so.
- A language server that npm installed, such as pyright, starts now. When a server ends with a message in the letters of the Windows console, the editor shows it and no longer closes.
