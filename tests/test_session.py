"""Checks that everything is as it was when the editor opens again.

Build first (zig build), then: python -m unittest test_session.py
"""
import json
import os
import signal
import unittest

from editor import FolderTest, wait_until

CODE = "".join(f"line {number}\n" for number in range(1, 301))


class SessionTest(FolderTest):
    def setUp(self):
        super().setUp()
        self.write("src/one.txt", CODE)
        self.write("two.txt", "two\n")

    def test_tabs_and_their_order_come_back(self):
        self.play_remembering("open src/one.txt", "open two.txt", "open src/one.txt")
        state = self.play_remembering("state")[0]
        self.assertEqual((state["documents"], state["document"]), (["src/one.txt", "two.txt"], "src/one.txt"))

    def test_place_in_the_file_comes_back(self):
        before = self.play_remembering("open src/one.txt", "wait 5", "key ctrl+end", "key uparrow", "key rightarrow", "wait 5", "state")[0]
        after = self.play_remembering("wait 5", "state")[0]
        self.assertGreater(before["line"], 290)
        self.assertEqual([(state["line"], state["column"]) for state in (after,)], [(before["line"], before["column"])])

    def test_text_that_was_not_saved_comes_back(self):
        self.play_remembering("open two.txt", "wait 5", "type new ", "wait 5")
        self.assertEqual((self.folder / "two.txt").read_text(), "two\n")
        state = self.play_remembering("wait 5", "state", "run file.save", "wait 5")[0]
        self.assertEqual((state["lineText"], state["unsaved"]), ("new two", ["two.txt"]))
        self.assertEqual((self.folder / "two.txt").read_text(), "new two\n")

    def test_text_that_was_not_saved_comes_back_behind_another_tab(self):
        self.play_remembering("open two.txt", "wait 5", "type new ", "wait 5", "open src/one.txt", "wait 5")
        for _ in range(2):  # also when nobody looked at it in between
            state = self.play_remembering("wait 5", "state")[0]
            self.assertEqual((state["document"], state["unsaved"]), ("src/one.txt", ["two.txt"]))

    def test_text_that_was_not_saved_never_replaces_a_newer_file_without_a_warning(self):
        self.play_remembering("open two.txt", "wait 5", "type new ", "wait 5")
        (self.folder / "two.txt").write_text("from another program\n")
        first, second = self.play_remembering("wait 5", "run file.save", "wait 5", "state", "run file.save", "wait 5", "state")
        self.assertIn("another program changed it", first["log"])
        self.assertEqual((first["unsaved"], second["unsaved"]), (["two.txt"], []))

    def test_text_of_a_file_that_is_gone_comes_back(self):
        self.play_remembering("open two.txt", "wait 5", "type new ", "wait 5")
        (self.folder / "two.txt").unlink()
        state = self.play_remembering("wait 5", "state")[0]
        self.assertEqual((state["documents"], state["lineText"]), (["two.txt"], "new two"))

    def test_saved_file_that_is_gone_does_not_come_back(self):
        self.play_remembering("open two.txt", "open src/one.txt")
        (self.folder / "two.txt").unlink()
        self.assertEqual(self.play_remembering("state")[0]["documents"], ["src/one.txt"])

    def test_blocks_come_back(self):
        self.play_remembering("run side.search", "run panel.problems")
        state = self.play_remembering("state")[0]
        self.assertEqual((state["side"], state["bottom"]), ("search", "problems"))

    def test_terminals_come_back_with_their_lines(self):
        before = self.play_remembering("run panel.terminal", "wait 60", "type echo first-shell", "key enter", r"until \nfirst-shell", "wait 5", "state")[0]
        self.assertEqual(before["shells"], 1)
        # The lines of before, and a new shell that works.
        after = self.play_remembering("wait 60", "run panel.terminal", "run panel.terminal", "wait 5", "type echo second-shell", "key enter", r"until \nsecond-shell", "wait 5", "state")[0]
        self.assertEqual(after["shells"], 1)
        self.assertLess(after["shell"].index("\nfirst-shell"), after["shell"].index("\nsecond-shell"))

    def test_a_broken_session_opens_an_editor_without_tabs(self):
        self.play_remembering("open two.txt")
        session = next((self.store / "sessions").glob("*.json"))
        session.write_text('{"window": 3, "tabs": [', encoding="utf-8")
        self.assertEqual(self.play_remembering("state")[0]["documents"], [])

    def test_a_check_without_a_store_remembers_nothing(self):
        self.play("open two.txt")
        self.assertFalse(self.store.exists())
        self.assertEqual(self.play("state")[0]["documents"], [])

    def test_an_editor_that_is_killed_loses_at_most_a_second(self):
        editor = self.start()
        editor.change_code(path="two.txt", changes=[{"old": "two", "new": "not saved"}], show=True)
        session = wait_until(lambda: next((self.store / "sessions").glob("*.json"), None))

        def is_written():
            try:
                return "not saved" in session.read_text(encoding="utf-8")
            except PermissionError:
                return False  # the editor puts the new file in its place at this moment

        wait_until(is_written, seconds=3, problem="the session was not written in time")
        os.kill(editor.process, signal.SIGTERM)  # on Windows this ends the process at once
        self.assertEqual(self.play_remembering("wait 5", "state")[0]["lineText"], "not saved")

    def test_the_folder_goes_to_the_list_of_recent_ones(self):
        self.play_remembering()
        self.assertEqual(json.loads((self.store / "recent.json").read_text(encoding="utf-8")), [self.folder.as_posix()])


if __name__ == "__main__":
    unittest.main()
