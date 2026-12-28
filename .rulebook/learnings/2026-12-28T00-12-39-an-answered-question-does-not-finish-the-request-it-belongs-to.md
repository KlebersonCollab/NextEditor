# An answered question does not finish the request it belongs to
**Source**: manual
**Date**: 2026-12-28
**Technique**: coordination
**Check**: Before done:[rN], name the file, commit or build that delivers it; with none, use add:[rN: after what].
Cause: r21 (one place for all AI services) was closed with a done entry when only its question had been answered; the code did not exist, and the request left the list. Fix: reopened as r51. An answer goes in as news (add with what comes next); done is only for a result that the operator can use or has seen.