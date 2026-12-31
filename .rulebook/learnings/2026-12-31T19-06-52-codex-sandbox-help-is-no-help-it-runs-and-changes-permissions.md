# codex sandbox --help is no help: it runs and changes permissions
**Source**: manual
**Date**: 2026-12-31
**Technique**: coordination
**Check**: grep the brief of an agent for codex sandbox; Get-Acl of the profile shows no new CodexSandboxUsers
'codex sandbox windows --help' took --help as the command, and before it the sandbox gave the group CodexSandboxUsers read access to six folders of the profile. Fix: read the docs or 'codex --help' only; never 'codex sandbox' in a try.