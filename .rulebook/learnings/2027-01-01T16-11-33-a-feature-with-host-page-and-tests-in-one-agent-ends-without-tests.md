# A feature with host, page and tests in one agent ends without tests
**Source**: manual
**Date**: 2027-01-01
**Technique**: agent-briefing
**Check**: Before the start: does the brief name more than one folder of code plus pictures plus tests? Then split it. The first test of the new rule must exist before the page is begun.
Cause: ceiling-services got the counting, the page, the guard and all tests in one brief; at 150k tokens the code compiled and no test of the limit existed. Fix: one agent writes the code of one part with its first test, a second one gets the rest of the tests and the pictures from the state file.