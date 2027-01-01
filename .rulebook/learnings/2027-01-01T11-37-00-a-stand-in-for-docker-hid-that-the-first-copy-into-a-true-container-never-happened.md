# A stand-in for docker hid that the first copy into a true container never happened
**Source**: manual
**Date**: 2027-01-01
**Technique**: native-editor
**Check**: A feature that drives a foreign program has one run from end to end on the true program, with its log named in the state file
Cause: the true docker writes the error of exec on stdout, the fake wrote it on stderr, so the editor took it for an answer. Fix: read both, and run the whole story once on the true Docker before calling it done; afterwards compare the count of containers and volumes with the one before.