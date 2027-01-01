# A task across three parts of the host is read and not written
**Source**: manual
**Date**: 2027-01-01
**Technique**: agent-briefs
**Check**: The brief names at most one part (folder) to change and a stand-in for the rest
Cause: borrower had to touch team, services and nextlink at once; reading them took 160k tokens and no line was written (37 calls, 4 minutes). Fix: cut along the interface between the parts, give each agent one side with a stand-in for the other, and name the functions. A design made by the first agent is enough for both.