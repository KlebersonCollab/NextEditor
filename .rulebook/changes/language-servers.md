---
type: added
---
- **Errors of language servers:** for C++, C and Python the editor starts the language server that is on your computer, such as clangd or pyright. Errors and warnings are under the exact letters, in the Problems tab and in the status bar, and the mouse over them shows the whole message. It runs only in folders that you trust, and the Problems tab says when it does not run and why. Settings, Code editor has the switch and the program of each language, and the command **Language Servers: Restart** starts them again. No agent can choose the program. It costs no tokens by itself: an agent that reads a file gets at most 20 of its errors.
- **Completion, hover, signature and Go to Definition of language servers:** while you type, the list has the words of the server first, and the function that you call is over the line with the parameter of now. The mouse over a word shows what it is, and F12 or Ctrl and a click opens where it is from. It costs no tokens.
