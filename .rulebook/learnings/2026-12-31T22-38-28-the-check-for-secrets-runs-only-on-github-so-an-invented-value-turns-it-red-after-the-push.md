# The check for secrets runs only on GitHub, so an invented value turns it red after the push
**Source**: manual
**Date**: 2026-12-31
**Technique**: release
**Check**: Before a push: gitleaks git --redact=100 --no-banner . says 'no leaks found'
**Proven**: yes
Cause: a test had a long invented value beside the word secret, and gitleaks takes a long value beside the word secret for a key. The gate before the push does not run gitleaks. Fix: the fingerprint of that place is in .gitleaksignore, because the commit is in the history already. Better before: do not put a long invented value on one line with the words secret, key or token.