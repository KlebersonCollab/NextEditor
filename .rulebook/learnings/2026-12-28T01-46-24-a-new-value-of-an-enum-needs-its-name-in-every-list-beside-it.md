# A new value of an enum needs its name in every list beside it
**Source**: manual
**Date**: 2026-12-28
**Related Task**: phase5_pull-requests
**Technique**: native-editor
**Check**: A test opens the new view and plays the step state
**Proven**: yes
SideView::Pulls was added and the list of names in driver.cpp was not, so the step state read past its end and the editor closed with 0xC0000005. The crash report in <store>/reports/crashes named the line. Search for the value before the new one in src/ and look at each list.