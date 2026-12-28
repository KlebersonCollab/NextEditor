## 1. Implementation
- [ ] 1.1 First try in a real Chrome with the person: the command Browser: Connect Chrome, its two boxes, the entry that lets Chrome start the bridge, and the text Not connected (only read in the code so far)
- [ ] 1.2 Point 5: a frame that its page draws scaled is judged at the wrong point: place() gives the scale, and meet() refuses the frame when it is not 1
- [ ] 1.3 Point 6: the question can name the wrapper ("Saved items") and not what is pressed ("Buy"): riskOf() judges what is at the point first and the wrapper last
- [ ] 1.4 Point 7: a download that a frame of another site begins after the call ended is not asked about: count as at work until 5 s after the last call. A download that a tab of the agents began is asked about since f3098ce, so look first at what is left
- [ ] 1.5 Point 8: a page that does not load says "went to another site ... closed": do nothing when frame.unreachableUrl is there
- [ ] 1.6 Point 9: watch() does not look at isStopped, so a tab that opened just before Stop gets the debugger after it. A test of f3098ce looks at a part of it (test_stop_while_the_debugger_is_on_its_way), so look first at what is left
- [ ] 1.7 A tab that goes to a closed site between check() and the debugger in Page.open() gets the debugger for one step. Look first at what f3098ce did about it
- [ ] 1.8 Fewer questions without need: "Clear filters", notices about cookies, short links with post, book or call, and arrows without a name
- [ ] 1.9 What a page shows only more than 150 ms after the mouse came is not judged (HOVER in extension/tools.js)

## 2. Tail (docs + tests — check or waive with tailWaiver)
- [ ] 2.1 Update or create documentation covering the implementation (user-visible change: a `rulebook changelog add` fragment, never CHANGELOG.md edits)
- [ ] 2.2 Write tests covering the new behavior
- [ ] 2.3 Run tests and confirm they pass
