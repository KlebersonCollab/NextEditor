# Proposal: phase5_surviving-processes

## Why
After phase 2 the text of a terminal comes back, but the program that was running in it does not, nor an agent answer in progress.

## What Changes
Each AI program and each shell gets a keeper, `nexthost.exe --keep`, a small process that holds its input and output, and the editor connects to it. The host of the user does not own them, so a mistake in the assistant or in a service never ends an agent: docs/decisions/0007-one-host-for-the-user.md, the section Keepers of docs/specs/nexthost.md, and phase 2 of docs/specs/update-and-reopen.md. It needs the first commit of phase4_host-base and nothing of the assistant or of the services. Owns src/nexthost/keep/, src/platform/kept_process.*, tests/test_keep.py, and alone changes src/agent/claude_link.*, src/terminal/, src/git/ssh_vault.* and python/nexteditor.py.

## Impact
- Affected specs: none
- Affected code: none
- Breaking change: NO
- User benefit: none
