# run_tests.py after an agent's work tests the old program
**Source**: manual
**Date**: 2027-01-01
**Technique**: testing
**Check**: Before looking at a result: the program is younger than the newest file in src
run_tests.py takes zig-out/gate/bin as it is; an agent can have built into a folder of its own, so the run was red on a program without the page (and could be green on one without the fault). Fix: build_test.py, which builds the tree and tests it in one turn. And read the result of the tests in one call before the commit is started in the next.