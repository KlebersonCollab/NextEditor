# Two test classes that share a registry key are red only in the full run
**Source**: manual
**Date**: 2027-01-01
**Technique**: testing
**Check**: grep tests for fixed HKCU keys: each has os.getpid()
The suite runs classes side by side in processes; PathTest and OfferTest wrote the same key. Fix: put os.getpid() in the key, as test_assistant does.