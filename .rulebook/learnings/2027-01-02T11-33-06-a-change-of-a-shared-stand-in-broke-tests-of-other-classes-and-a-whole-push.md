# A change of a shared stand-in broke tests of other classes and a whole push
**Source**: manual
**Date**: 2027-01-02
**Technique**: testing
**Check**: grep -l the name of the stand-in in tests/*.py and run all of those with scripts/test.py before the commit
Cause: fake_box.py got a new line in calls.jsonl and only EndTest was run before the commit; CarryTest and RunTest compare that list. Also two processes that append to one file on Windows overwrite each other. Fix: run every test file that imports the stand-in, and write under a lock.