The owner wants the code to begin beside 1.0 (2026-12-31). It holds nothing back of 1.0: `team.enabled` is off until it is proven. Numbers are those of the steps in docs/specs/team-network.md.

## 1. Implementation
- [x] 1.1 Chain and link (link/chain/tests: 26 tests; link/tests/test_nextlink.py: 15 tests): Two processes with a chain talk, a third key is refused before its first line is read. Tests of the chain: wrong signer, missing number, shorter chain, takes over
- [ ] 1.2 Server (after 1): A real server lets two PCs in different houses talk, with direct ways refused too. A key that was taken out is refused by the relay. Memory and traffic are written down — open: the code is proven on one PC (link/tests/test_nextdoor.py, 25 tests, with the true relay) and builds for Linux with zig cc; missing a true server and two houses
- [x] 1.3 Network in the host (after 1, 2): Code, knock, yes, no, second owner, takes over, and every line of the table "Taking somebody out", with 4 hosts. `nextlink` is killed and comes back. Done: `tests/test_team_net.py` with the true programs (`test_from_nothing_to_connected`, `test_no_and_another_pc_of_somebody`, `test_the_answer_comes_later`, `test_second_owner_answers`, `test_a_code_stopped_while_its_owner_was_off`, `test_take_over`, `test_taken_out_while_on`, `test_taken_out_while_off`, `test_another_was_off`, `test_comes_back_with_a_new_key`, `test_the_door_is_off`, `test_nextlink_is_killed`, `test_the_host_is_killed`) and `tests/test_team.py` with a stand-in. Not held: the page does not say who took this PC out
- [ ] 1.4 Page (after 3): The owner makes a network and lets in a second PC with the mouse alone. An agent and a mod can press nothing
- [x] 1.5 Pieces (after 1): 3 PCs get 2 GB from one, and it sends less than 1.6 times the size. Killed in the middle: only what is missing comes. One wrong byte is found. Memory stays under 200 MB. Done: `link/tests/test_pieces.py` (`test_three_get_a_file_from_one`, `test_a_giver_is_killed`, `test_who_gets_is_killed_and_goes_on`, `test_a_wrong_piece`, `test_a_stranger_gets_nothing`, `test_taken_out_in_the_middle` and 8 more), and the 2 GB once by hand: 1.09 times the size, 35 MB of memory
- [ ] 1.6 State (after 3): 5 states that get random changes in random order end equal, 10 thousand times. 100 thousand records meet in under 2 s
- [ ] 1.7 Files of the project (after 5, 6): Each line of the tables "Putting it in its place" and "Only the current version", each refused path, a full disk, a kill at each step. **No file is replaced without a press, and no change made here is lost**
- [ ] 1.8 git and the view Assets (after 4, 7): A project with 1 GB leaves git, and a second PC clones it, sees what is not here and gets one file, one folder and all with a press. A change on one PC is marked on the other and no file moves. A change on both sides is answered with each of the 3 buttons. The pull that takes the assets out of git loses no file
- [ ] 1.9 Shared projects and the catalogue (after 8): A clone is known by its first commit. A folder without git is shared. Who has no right does not see the project
- [ ] 1.10 Lending (after 3): Limits of a day and a week hold with 2 PCs of a person at once and after a kill. No prompt and no key is in any file. With 50 requests waiting, a window keeps its frames
- [ ] 1.11 Borrowing (after 4, 10): `generate_image` of Bia gives the file by the key of Rui, falls to the next service at the limit, and nothing is made twice when the connection breaks
- [ ] 1.12 Hardware (after 11): A stand-in program makes a model for another PC, waits while the person is there, and one that hangs is let go

## 2. Tail (docs + tests — check or waive with tailWaiver)
- [ ] 2.1 Update or create documentation covering the implementation (user-visible change: a `rulebook changelog add` fragment, never CHANGELOG.md edits)
- [ ] 2.2 Write tests covering the new behavior
- [ ] 2.3 Run tests and confirm they pass
