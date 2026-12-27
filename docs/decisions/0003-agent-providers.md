# 0003. One link per protocol, one timeline for all AIs

**Status:** accepted, 2026-12-27

## Context

The editor must work with the best AIs, with several accounts of each, and change between them without losing the context. Each company ships its own command-line program.

## Decision

- The editor talks to those programs, not to the web APIs. Each program does its own login, and the editor never reads credentials.
- There is one link per **protocol**, not per AI:
  - Claude: stream-json of `claude`.
  - Agent Client Protocol: `gemini --acp`, `kimi acp`, `opencode acp`, and any other agent that speaks it.
  - Codex: JSON-RPC of `codex app-server`.
- Every link gives the same events to the same timeline. The screens do not know which AI is behind them.
- **Changing account** of the same provider resumes the same conversation from its file.
- **Changing provider** starts a conversation there with a handoff made from the timeline: the goal, the decisions, the files touched, the open task and the last messages.

## Checked

The options above appear in the help of the versions installed on 2026-12-27: Gemini CLI 0.38.1 (`--acp`), Codex CLI 0.180.0 (`app-server`, marked experimental), Kimi Code (`acp`) and opencode (`acp`). No conversation has been run through them yet.

## Cost

- What an AI cannot do through its protocol is not available in the editor. Each link says what it supports, and the screen hides the rest.
- A handoff between providers is a summary plus recent messages. It is not the hidden state of the other model, so very long conversations lose detail. The old conversation stays open to read.
