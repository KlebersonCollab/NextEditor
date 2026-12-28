# Proposal: phase4_assistant

## Why
The operator wants one assistant, Jarvis, by voice and text, that says how the work of every window goes and passes orders on, also with every window closed.

## What Changes
The bar, the talk with a small model, the rule for the words of the person, the news and the voice, as in docs/specs/assistant.md. Owns src/nexthost/assistant/, src/bar/, src/nextvoice/, src/remote/order_operations.cpp, tests/test_assistant.py, and alone changes src/agent/conversation.* and src/agent/timeline.* for the message by Jarvis. Items 1 and 2 need nothing of phase4_host-base; from item 3 on they need its first commit, and item 5 its reports.

## Impact
- Affected specs: none
- Affected code: none
- Breaking change: NO
- User benefit: none
