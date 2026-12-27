# 0004. Plugins in Python, each in its own process

**Status:** accepted, 2026-12-27

## Decision

Plugins are written in Python and each one runs in its own process. It talks to the editor over standard input and output, and declares in its manifest the permissions it needs. The person accepts them when adding the plugin.

## Reasons

- Python support is a requirement of the project.
- A plugin that hangs or crashes does not stop the editor.
- Lua, which the base had, would be a second way to do the same thing.

## Cost

A call to a plugin crosses processes, so plugins do not draw every frame. They describe widgets, and the editor draws them.
