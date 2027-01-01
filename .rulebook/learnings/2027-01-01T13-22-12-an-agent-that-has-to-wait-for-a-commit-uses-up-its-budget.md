# An agent that has to wait for a commit uses up its budget
**Source**: manual
**Date**: 2027-01-01
**Technique**: coordination
**Check**: Before Agent for work in src: git status is clean and no snap.sh runs
Cause: to save minutes the agent was started while the tests and the commit still ran, with the order not to touch src; the commit came 20 minutes later and the agent wrote whole files blind in zig-out and handed over uncompiled. Fix: start who writes only when git log shows the commit. Reading ahead is worth it only for a commit that is surely there within 5 minutes.