# A test that polls for a short state misses it on a slow machine
**Source**: manual
**Date**: 2027-01-02
**Technique**: testing
**Check**: Force it: zig-out/gate/ci/missed_moment.py makes the moment pass unseen; the old test must be red and the new one green
Cause: test_ports dies_again_and_again polled the screen for a state that lasts a moment; on the slow PC of GitHub it came and went between two looks. Fix: the stand-in (tests/fake_box.py) records each look, and the test waits for the count or for the end state, never for the moment itself.