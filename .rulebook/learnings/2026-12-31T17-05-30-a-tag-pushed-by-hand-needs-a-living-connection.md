# A tag pushed by hand needs a living connection
**Source**: manual
**Date**: 2026-12-31
**Technique**: release
**Check**: git ls-remote --tags origin shows the tag after the push
git push opens the SSH connection before the pre-push hook, which takes 12 minutes and more, and GitHub closes an idle one: exit 141, nothing sent. push_all sets ServerAliveInterval, a tag goes by hand. Fix: GIT_SSH_COMMAND='ssh -o ServerAliveInterval=30' git push origin refs/tags/vX.Y.Z