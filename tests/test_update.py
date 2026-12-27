"""Checks nextupdate.exe: the new build takes the place of the one in use, and everything that was open comes back.

Build first (zig build), then: python -m unittest test_update.py
"""
import json
import os
import shutil
import signal
import subprocess
import sys
import time
import unittest

from editor import HIDDEN, PROGRAM, FolderTest, connect, nexteditor, wait_until
from fake_claude import GO_ON
from test_agent import SEND, AgentTest, agent

# Without --size, which would choose the size and leave the place to Windows.
UNSIZED = [each for i, each in enumerate(HIDDEN) if each != "--size" and (i == 0 or HIDDEN[i - 1] != "--size")]
NOT_COPIED = shutil.ignore_patterns("*.pdb", "reports-of-checks")


def end(process):
    try:
        os.kill(process, signal.SIGTERM)
    except OSError:
        pass  # it closed by itself


class InstalledTest(FolderTest):
    """An editor in app/current, and the folder of the builds as `zig build` leaves it."""

    def setUp(self):
        super().setUp()
        self.current, self.build = self.place / "app/current", self.place / "zig-out/bin"
        self.write("notes.txt", "one\ntwo\n")
        self.put(self.current, hours_ago=2)

    def put(self, folder, hours_ago):
        shutil.copytree(PROGRAM.parent, folder, ignore=NOT_COPIED)
        self.date(folder / "nexteditor.exe", hours_ago)

    def date(self, file, hours_ago):
        then = time.time() - hours_ago * 3600
        os.utime(file, (then, then))

    def open(self, folder=None, extra=()):
        line = [str(self.current / "nexteditor.exe"), str(folder or self.folder), *HIDDEN, "--settings", str(self.store), *extra]
        process = subprocess.Popen(line, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.addCleanup(process.wait)
        self.addCleanup(process.kill)
        return connect(process.pid, self)

    def updater_ended(self):
        """An editor that closes before the updater heard from it looks like a broken build, and then the updater opens one more."""
        file = self.place / "app/nextupdate.exe"
        try:
            file.open("r+b").close()  # Windows does not let anybody write to a program that runs
        except PermissionError:
            return False
        return True

    def opened_again(self, before, folder=None):
        """The editor that has the folder open now, which is not the one of before."""
        def look():
            for process in set(nexteditor.processes()) - {each.process for each in before}:
                editor = None
                try:
                    editor = nexteditor.connect(process=process, client="Test")
                    if nexteditor.is_same(editor.status()["folder"], folder or self.folder):
                        return editor
                except nexteditor.EditorError:
                    pass  # it is closing
                if editor:
                    editor.disconnect()
            return None
        editor = wait_until(look, 50, "the editor did not open again")
        self.addCleanup(self.close, editor)
        wait_until(self.updater_ended, 50, "the updater did not end")
        return editor

    def close(self, editor):
        editor.disconnect()
        end(editor.process)
        wait_until(lambda: editor.process not in nexteditor.processes(), 10)
        time.sleep(0.2)  # Windows still holds its files for a moment

    def newer_build(self):
        self.put(self.build, hours_ago=1)

    def leave_unsaved(self, editor):
        editor.change_code(path="notes.txt", changes=[{"old": "two", "new": "not saved"}], show=True)


class UpdateTest(InstalledTest):
    def test_new_build_takes_the_place_and_the_work_comes_back(self):
        self.newer_build()
        editor = self.open()
        self.leave_unsaved(editor)
        wait_until(lambda: "newBuild" in editor.status(), 10, "the new build was not seen")
        editor.command("app.restart")
        again = self.opened_again([editor])
        self.assertEqual(again.read("notes.txt"), "one\nnot saved\n\n")
        self.assertEqual((self.folder / "notes.txt").read_text(), "one\ntwo\n")
        self.assertNotIn("newBuild", again.status())
        self.assertEqual((self.current / "nexteditor.exe").stat().st_mtime, (self.build / "nexteditor.exe").stat().st_mtime)

    def test_build_that_does_not_open_is_taken_out(self):
        self.newer_build()
        shutil.copy(PROGRAM.parent / "nextupdate.exe", self.build / "nexteditor.exe")  # a program that ends at once
        self.date(self.build / "nexteditor.exe", 1)
        before = (self.current / "nexteditor.exe").stat().st_mtime
        editor = self.open()
        self.leave_unsaved(editor)
        wait_until(lambda: "newBuild" in editor.status(), 10)
        editor.command("app.restart")
        again = self.opened_again([editor])
        self.assertEqual((self.current / "nexteditor.exe").stat().st_mtime, before)
        self.assertIn("not saved", again.read("notes.txt"))
        self.assertTrue(any("The new build was taken out" in line for line in again.log()["messages"]), again.log())

    def test_restart_without_a_new_build_only_opens_again(self):
        editor = self.open()
        self.leave_unsaved(editor)
        editor.command("app.restart")
        self.assertIn("not saved", self.opened_again([editor]).read("notes.txt"))
        self.assertFalse((self.place / "app/previous").exists())

    def session_file(self):
        """The file of the session of the folder, with the name that the editor gives it."""
        path = self.folder.resolve().as_posix().lower()
        number = 14695981039346656037
        for letter in path.encode("utf-8"):
            number = ((number ^ letter) * 1099511628211) % 2**64
        return self.store / "sessions" / f"{self.folder.name}-{number:016x}.json"

    def test_window_comes_back_in_the_same_place_with_its_tabs(self):
        """The file is as the builds from before the
        groups of tabs wrote it, with the chat as a panel and the front tab by its place, so the first restart after an update reads it."""
        self.write("other.txt", "three\n")
        file = self.session_file()
        file.parent.mkdir(parents=True)
        panels = {"side": True, "bottom": False, "agent": True, "view": 0, "tab": 2, "sideWidth": 280, "bottomHeight": 260, "agentWidth": 480}
        tabs = [{"name": "other.txt", "cursor": [0, 0], "scroll": 0}, {"name": "notes.txt", "cursor": [0, 0], "scroll": 0}]
        old = {"window": {"place": [210, 170, 1530, 1010], "maximized": False}, "panels": panels, "openFolders": [], "active": 1, "tabs": tabs}
        file.write_text(json.dumps(old), encoding="utf-8")
        line = [str(self.current / "nexteditor.exe"), str(self.folder), *UNSIZED, "--settings", str(self.store)]
        process = subprocess.Popen(line, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.addCleanup(process.wait)
        self.addCleanup(process.kill)
        editor = connect(process.pid, self)
        first = editor.window()
        editor.command("app.restart")
        again = self.opened_again([editor])
        second = again.window()
        self.assertEqual((first["place"], first["maximized"], first["document"]), ([210, 170, 1530, 1010], False, "notes.txt"))
        self.assertEqual((second["place"], second["maximized"], second["document"]), (first["place"], False, "notes.txt"))

    def test_every_window_comes_back(self):
        self.newer_build()
        other = self.place / "other folder"
        other.mkdir()
        editors = [self.open(), self.open(other)]
        wait_until(lambda: "newBuild" in editors[0].status(), 10)
        editors[0].command("app.restart")
        self.opened_again(editors)
        self.opened_again(editors, other)


class WorkingWindowsTest(InstalledTest, AgentTest):
    """Two windows, each with Claude in the middle of its work. The first one opens the second, as an agent or a person in a
    terminal does, so Windows puts the second with the programs that end together with the first."""
    WORK = agent("castle", seconds=300) + "|say begun|pause 300"

    def setUp(self):
        super().setUp()
        self.other = self.place / "other folder"
        self.other.mkdir()
        for folder in (self.folder, self.other):
            (folder / "t").write_text(self.WORK, encoding="utf-8")
            (folder / "notes.txt").write_text("one\ntwo\n", encoding="utf-8", newline="\n")

    def line(self, folder, *steps, extra=()):
        line = [str(self.current / "nexteditor.exe"), str(folder), *UNSIZED, *self.options(*extra)]
        for step in ("wait 20", *steps, "open notes.txt", "run agent.focus", "wait 5", "type do t", SEND, "until the test ends it"):
            line += ["--step", step]
        return line

    def open_both(self):
        """The second goes on when the first ends, because it is opened apart, as every window that a person can see."""
        (self.folder / "other.py").write_text(f"import subprocess\nsubprocess.Popen({self.line(self.other, extra=['--apart'])!r})\n", encoding="utf-8")
        (self.folder / "other.cmd").write_text(f'@"{sys.executable}" other.py\n', encoding="utf-8")
        process = subprocess.Popen(self.line(self.folder, "run panel.terminal", "wait 60", "type .\\other.cmd", "key enter"), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.addCleanup(process.wait)
        self.addCleanup(process.kill)
        editors = [connect(process.pid, self), self.opened_first(self.other)]
        for folder in (self.folder, self.other):
            wait_until(lambda folder=folder: self.kept(folder).get("lost") == ["castle"], 30, "Claude did not begin")
        return editors

    def opened_first(self, folder):
        editor = wait_until(lambda: self.having(folder), 50, "the second editor did not open")
        self.addCleanup(self.close, editor)
        return editor

    def having(self, folder):
        try:
            return nexteditor.connect(folder=folder, client="Test")
        except nexteditor.EditorError:
            return None

    def kept(self, folder):
        """The conversation of a folder, as the editor remembers it."""
        try:
            projects = self.stored()["projects"]
        except (FileNotFoundError, PermissionError, KeyError):
            return {}
        return next((project["open"][0] for name, project in projects.items() if project["open"] and name.lower() == folder.resolve().as_posix().lower()), {})

    def went_on(self, folder, session):
        """What the editor said to Claude for the person, in the same conversation."""
        def look():
            texts = self.texts(session)
            return any(text.startswith(GO_ON) for text in texts) and texts
        texts = wait_until(look, 30, f"the work in {folder.name} did not go on")
        self.assertTrue(any("ended before their work was done" in text and "castle" in text for text in texts), texts)

    def test_restart_without_a_new_build_leaves_the_other_window_alone(self):
        first, second = self.open_both()
        session = self.kept(self.folder)["session"]
        first.command("app.restart")
        self.opened_again([first, second])
        self.went_on(self.folder, session)
        self.assertEqual(second.status()["process"], second.process)
        self.assertEqual(self.kept(self.other)["working"], True)

    def test_new_build_brings_both_back_and_both_go_on(self):
        self.newer_build()
        editors = self.open_both()
        sessions = [self.kept(folder)["session"] for folder in (self.folder, self.other)]
        editors[1].change_code(path="notes.txt", changes=[{"old": "two", "new": "not saved"}], show=True)
        before = editors[1].window()
        wait_until(lambda: "newBuild" in editors[0].status(), 10)
        editors[0].command("app.restart")
        self.opened_again(editors)
        second = self.opened_again(editors, self.other)
        for folder, session in zip((self.folder, self.other), sessions, strict=True):
            self.went_on(folder, session)
        after = second.window()
        self.assertEqual((after["place"], after["maximized"], after["document"]), (before["place"], before["maximized"], before["document"]))
        self.assertEqual(second.read("notes.txt"), "one\nnot saved\n\n")

    def test_window_that_was_ended_goes_on_when_it_is_opened_by_hand(self):
        _, second = self.open_both()
        session = self.kept(self.other)["session"]
        self.close(second)  # as Windows ends it, without a word to the editor
        again = self.open(self.other, extra=self.options()[:4])
        self.went_on(self.other, session)
        self.assertEqual([entry.name for entry in (self.store / "windows").iterdir() if entry.name == str(second.process)], [], again.status())


if __name__ == "__main__":
    unittest.main()
