## 1. Implementation
- [x] 1.1 Client over standard input and output
- [x] 1.2 Errors in the text and in the Problems tab
- [x] 1.3 Completion, hover, signature, go to definition, references, rename, format
- [x] 1.4 Settings per language, tried with clangd and a Python server (true clangd 23.1.0 and pyright 1.1.414 in a hidden editor; what they showed is in `test_lsp`: `test_a_rename_waits_until_the_project_is_read`, `test_references_say_that_the_list_is_not_whole`, `test_a_server_that_read_no_project_says_so`, `test_a_batch_file_with_arguments_is_a_server`)
- [x] 1.5 Tests with a fake server

## 2. Tail (docs + tests — check or waive with tailWaiver)
- [x] 2.1 Update or create documentation covering the implementation (user-visible change: a `rulebook changelog add` fragment, never CHANGELOG.md edits): `docs/specs/language-servers.md`, `true-language-servers.md`
- [x] 2.2 Write tests covering the new behavior
- [x] 2.3 Run tests and confirm they pass: `test_lsp`, 64 passed
