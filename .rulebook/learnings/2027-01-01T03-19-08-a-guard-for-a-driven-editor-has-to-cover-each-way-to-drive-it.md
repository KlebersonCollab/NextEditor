# A guard for a driven editor has to cover each way to drive it
**Source**: manual
**Date**: 2027-01-01
**Technique**: security-guards
**Check**: For each guard, one test per way in: own settings, settings of the person, --step; it must fail on the old build (tests/test_storage_page.py).
**Proven**: yes
Cause: the refusal of answers that only the person may give looked at one way of starting, so an editor driven with --step and the settings of the person passed it. Fix: src/app/main.cpp refuses also when only the settings are of the person (commit f0bb195).