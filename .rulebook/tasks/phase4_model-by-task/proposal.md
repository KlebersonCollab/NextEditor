# Proposal: phase4_model-by-task

## Why
Sessions spend their tokens too fast: 96% of the last 7 days went to Opus, and 63% to requests with more than 200 thousand tokens of context.

## What Changes
Shorter conversations, the model of each agent by a table, the step up after a poor result and the measure, as in docs/specs/model-by-task.md. Begins with what is measured, and needs phase4_host-base only for the store of the measures. Changes src/agent/claude_link.* only by agreement with phase5_surviving-processes, and src/agent/conversation.* with phase4_assistant. New files in src/nexthost/services/work_*.cpp and src/spending_page/.

## Impact
- Affected specs: none
- Affected code: none
- Breaking change: NO
- User benefit: none
