## 1. Implementation
- [x] 1.1 Steps of a project (steps.json), their state with hashes, free checks
- [x] 1.2 Supervisor: question, pictures, account of the plan, form of the answer, at most 40 a day
- [x] 1.3 Tool hand_in and the lock of the next step in a conversation of a smaller model
- [x] 1.4 After the second again the larger model does the step in a tab of its own
- [x] 1.5 Line on the Board, settings, numbers in steps.jsonl
- [ ] 1.6 Try with the Llama of Assets3D, with its list of steps — waits for the owner: it needs the folder of Assets3D, a list .nexteditor/steps.json there that the owner accepts on the Board, and the paid key of the smaller model (docs/specs/supervisor.md, "What the llama run shows")
- [x] 1.7 Lessons go into the directive by themselves, recorded and undoable
- [x] 1.8 Page Steps, fewer checks for steps that go well
- [x] 1.9 Kimi and Grok as workers: hand_in, and the lock in the answers to their questions
- [x] 1.10 Try 1.9 with the true Kimi and Grok: how long they wait for hand_in, and what they run without a question — Kimi 2.12.0 is seen (2026-12-31, true program with a pretend model, docs/specs/supervisor.md): it waits 60 s, a later verdict comes as a message, and the list of what it runs is there. Grok 1.0.122 is seen in the same way: it waits the 45 s of the editor, a later verdict comes as a message in Auto without a question, and the list is there. Its longest wait was not measured, its manual says 6,000 s (test_supervisor.GrokTest.test_it_hands_in_after_a_question, test_a_late_answer_does_not_let_it_wait_long)
- [x] 1.11 Stuck: one question after 3 failures of a command or 3 times the usual time, at most 2 for a step

## 2. Tail (docs + tests — check or waive with tailWaiver)
- [ ] 2.1 Update or create documentation covering the implementation (user-visible change: a `rulebook changelog add` fragment, never CHANGELOG.md edits)
- [ ] 2.2 Write tests covering the new behavior
- [ ] 2.3 Run tests and confirm they pass
