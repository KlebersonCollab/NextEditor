---
type: fixed
---
- **A push with long checks arrives**: Push All connected to the server first and then ran the checks of the project. When those took many minutes, the server closed the quiet connection and nothing was sent, although all checks had passed. The connection now stays awake.
