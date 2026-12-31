## 1. Implementation
- [x] 1.1 The bar drawn from a state in a file, with zoom, contrast and Esc (first thing to see)
- [x] 1.2 The talk: claude with only the tools of the assistant, the line of the windows, a fresh start, notes and account, tried with tests/fake_claude.py
- [x] 1.3 Sentences of the person kept by number, and tell that passes them word for word
- [x] 1.4 take_order in the window, with the mark by Jarvis, and the text with and without a confirmation (OrderTest in tests/test_assistant.py; the text without a confirmation is written and gets its test with 1.6, which is the first to send one)
- [ ] 1.5 Global shortcut, icon beside the clock, and the answer about the open windows from their reports
- [x] 1.6 Confirmation: list of words, project on the bar, click, Enter, and the order without a risky word that goes after 2 seconds (test_what_waits_for_the_person_and_what_goes_by_itself, test_a_sentence_for_two_projects_waits_in_both, BarTest and OrderTest in tests/test_assistant.py)
- [x] 1.7 Questions and permissions of the windows on the bar, answered by their id (QuestionTest, test_questions_wait_on_the_bar_and_a_number_answers_without_a_model, and the press and the order out of sight in BarTest, tests/test_assistant.py)
- [ ] 1.8 News with fixed sentences, by kind, and CI after a push
- [x] 1.9 Test that a model that claims an approval never gets one through (test_a_model_that_claims_an_approval_reaches_no_conversation, test_an_order_without_a_confirmation_goes_by_itself_and_never_reads_as_confirmed)
- [ ] 1.10 nextvoice.exe: microphone, name and mute, with the dot on the bar and the icon; false calls and CPU measured for a day — moved to 1.1 by the owner on 2026-12-31
- [ ] 1.11 Text from speech, confirma with the project, and the voices of Windows; time and errors measured and written in the spec — moved to 1.1 by the owner on 2026-12-31
- [ ] 1.12 The rest of the first commit of the host: the settings assistant.* and those of the voice — open: they come with their parts; all else is built, also keep.* (settings/editor-default.json) (was 1.1 of phase4_host-leftovers)
- [x] 1.13 HostLink in the editor, off the thread of the window: starts the host from its copy outside of the job, and the status bar shows that it runs (first thing to see) (was 1.2 of phase4_host-leftovers)
- [x] 1.14 nexteditor.exe --bar in main.cpp, and the host opens the bar again when it falls (BarLifeTest in tests/test_assistant.py). The voice comes back in the same way with 1.10, which makes it (was 1.3 of phase4_host-leftovers)
- [x] 1.15 Life: two starts at once, end when nothing needs it, 3 falls in 5 minutes, start with Windows by setting (was 1.4 of phase4_host-leftovers)

## 2. Tail (docs + tests — check or waive with tailWaiver)
- [ ] 2.1 Update or create documentation covering the implementation (user-visible change: a `rulebook changelog add` fragment, never CHANGELOG.md edits)
- [ ] 2.2 Write tests covering the new behavior
- [ ] 2.3 Run tests and confirm they pass
