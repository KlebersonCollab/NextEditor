# A document pushed before the code describes only what is in HEAD
**Source**: manual
**Date**: 2026-12-27
**Technique**: delivery
**Check**: Before a push of documents alone: check each feature with git grep HEAD, and run scripts/lint.py on the shared tree before the push.
Cause: README and changelog were asked for while about 116 files were uncommitted; the first brief let them describe features that exist only in the working tree, and the push hook checks the whole shared tree, also the half-made work of other agents. Fix: describe what is in HEAD, leave the fragments of unpublished work for the commit of their code, and bring the other agents to a stable point before the push.