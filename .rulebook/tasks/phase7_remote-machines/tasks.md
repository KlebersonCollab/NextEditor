Steps 1 to 4 and 12 need nothing of the network of the team. "network N" is step N of docs/specs/team-network.md. `machine.enabled` is off until it is proven. Step 4 waits for the command line of the script of the owner.

## 1. Implementation
- [x] 1.1 Container and terminal: A terminal opens in the container of a project, lives through a restart of the editor, and Rebuild loses no volume. 30 files `devcontainer.json` are read as the reference says. Each line that reaches out is asked about, also from the label of an image, and an agent cannot answer. By hand once with the true Docker. Proof: `test_container` (32), `test_container_window` (32), both with the stand-in; the true Docker: agent container-proof, zig-out/container-proof/state.md, for the layer below the window. The window itself was not tried with the true Docker
- [x] 1.2 nextbox: ports, stop, card (after 1): A server that listens only inside opens here, 100 connections at once. Stop ends a tree of 3 programs, one of which left its group. `nextbox` has under 1 MB. Proof: test_ports CarryTest.test_a_server_that_listens_only_inside_opens_here_with_its_number, test_a_hundred_connections_at_once, TrueDockerTest (3 programs, the size); `test_container_ports_window` (16) with the stand-in; by hand in the window with the true Docker and node:24-alpine, zig-out/nextbox/true.py. Not proven: aarch64, and a container started with --gpus
- [ ] 1.3 Runs and agents, in the container (after 2): Every rule of deny and ask that holds in Bash holds here. Without a place the tool is not in the list. An answer is never over 3,000 letters
- [x] 1.4 The own script, on this PC: `generate_3d` makes a file with a stand-in script. Words such as `" & del` arrive as they are. Two requests take turns at the card, and one that hangs ends. Proof, test_own_script: RunTest.test_a_model_comes, test_the_words_go_in_a_file_as_they_are, test_two_take_turns, test_its_time_ends_it_with_its_children, test_a_child_does_not_stay_after_its_end, KeeperTest.test_an_end_of_the_keeper_ends_the_script
- [ ] 1.5 A PC that serves (after network 3 and 4): Without the mark nothing is read, also with a wrong name in the list. Sign-in, pause, plug out, sleep, free numbers
- [ ] 1.6 The script on another PC (after 4, 5): The model comes back by the card of STUDIO-02, also when this PC was off meanwhile
- [ ] 1.7 The copy (after 5, network 5): 20 thousand files, one changed: only that one goes. A kill at each step leaves whole files. No file for keys goes
- [ ] 1.8 Runs and terminal there (after 7): A build goes on with this PC off, and every byte of its output is here after. Each line of the table "What comes back", and no change made here is lost
- [ ] 1.9 Ports and Docker there (after 2, 8): A server in a container on STUDIO-02 opens here. Nothing of Windows is mounted
- [ ] 1.10 Agents there (after 3, 8): As step 3, with a PC that is off, one that sleeps and one that loses the connection
- [ ] 1.11 Lent to the team (after 6, 9, network 10): The arguments of Docker have none of the refused ones for 200 bad requests. With the true Docker: no way to the PC, the house or the internet, shown by a program inside that tries. Limits hold after a kill
- [ ] 1.12 Features and Compose (after 1): The images of 10 public projects start as in VS Code

## 2. Tail (docs + tests — check or waive with tailWaiver)
- [ ] 2.1 Update or create documentation covering the implementation (user-visible change: a `rulebook changelog add` fragment, never CHANGELOG.md edits)
- [ ] 2.2 Write tests covering the new behavior
- [ ] 2.3 Run tests and confirm they pass
