"""Stands for the host where a test looks at the page Team: it gives the board that the test wrote, and notes what the page asks.

The editor believes who has the pipe of the host if the program is called nexthost.exe, so test_team_page.py starts this with a copy of
python.exe of that name. In its folder are:
  board.json    the board to give. A new one counts as soon as its `version` is another one.
  answers.json  for an operation: {"result": {...}, "problem": "...", "board": {what changes in the board},
                "assets": [what team.assets gives from then on], "isListLate": team.projects is not answered any more}. All of it may be left out.
  projects.json what team.projects answers, and assets.json all that team.assets gives in pages. None of these is noted in asked.jsonl.
  lending.json  what team.lending answers, and uses.json what team.lend-uses answers, by the id of the PC, "" for this one.
  asked.jsonl   written here: {"method", "fields", "good"} for each `team.*` but the board: if the number of the press was good when the
                host asked the window for it, and when it asked once more. Empty without a number.
"""
import _winapi
import ctypes
import json
import os
from pathlib import Path
import sys
import threading
import time

BOTH_WAYS, NO_OTHER_COMPUTER, PLACES, SIZE = 3, 8, 255, 1 << 16
MOMENT = 0.02


class Host:
    def __init__(self, pipe, folder):
        self.pipe, self.folder = pipe, Path(folder)
        self.writing = threading.Lock()
        self.list, self.assets = 0, []

    def read(self, name):
        while True:
            try:
                return json.loads((self.folder / name).read_text(encoding="utf-8"))
            except (OSError, ValueError):  # the test is writing it
                time.sleep(MOMENT)

    def write(self, name, what):
        fresh = self.folder / f"{name}.new"
        fresh.write_text(json.dumps(what), encoding="utf-8")
        while True:
            try:
                return os.replace(fresh, self.folder / name)
            except PermissionError:  # somebody reads it
                time.sleep(MOMENT)

    def board(self, after=0, seconds=0, **_):
        end = time.monotonic() + seconds
        while (board := self.read("board.json"))["version"] == after and time.monotonic() < end:
            time.sleep(MOMENT)
        return board

    def page(self, list=None, **fields):
        """500 assets of the list, which has to be the last one that somebody began."""
        with self.writing:
            if list is None:
                place = fields.get("in", "")
                self.list, self.assets = self.list + 1, [each for each in self.read("assets.json") if each["path"] == place or not place or (place.endswith("/") and each["path"].startswith(place))]
            elif (self.folder / "another-window").exists():  # a test wrote it: another window begins a list now
                (self.folder / "another-window").unlink()
                self.list += 1
            if list not in (None, self.list):
                raise RuntimeError("This list is not there any more. Ask for it from its start")
            start = fields.get("from", 0)
            return {"list": self.list, "count": len(self.assets), "assets": self.assets[start:start + 500]}

    @staticmethod
    def reach(window):
        for _ in range(200):
            try:
                return open(rf"\\.\pipe\NextEditor-{window}", "r+b", buffering=0)
            except OSError:  # its next place is not ready yet
                time.sleep(MOMENT)
        raise RuntimeError("The window gives no place")

    def is_good(self, window, press):
        """Asks the window if the person made this press, as the host does."""
        with self.reach(window) as pipe:
            pipe.write(json.dumps({"method": "service_press", "client": "Test", "parameters": {"press": press}}).encode() + b"\n")
            said = b""
            while not said.endswith(b"\n"):
                said += pipe.read(SIZE)
        return json.loads(said)["result"]["isPressed"]

    def order(self, method, fields, window):
        press = fields.get("press", "")
        good = [self.is_good(window, press) for _ in range(2)] if press else []
        answer = self.read("answers.json").get(method, {})
        with self.writing:
            with open(self.folder / "asked.jsonl", "a", encoding="utf-8") as asked:
                asked.write(json.dumps({"method": method, "fields": fields, "good": good}) + "\n")
            if "board" in answer:
                board = self.read("board.json")
                self.write("board.json", {**board, **answer["board"], "version": board["version"] + 1})
            if "assets" in answer:
                self.write("assets.json", answer["assets"])
            if answer.get("isListLate"):
                (self.folder / "list-is-late").touch()
        if "problem" in answer:
            raise RuntimeError(answer["problem"])
        return answer.get("result", {})

    def answer(self, method, fields, window):
        if method == "hello":
            return {"protocol": fields.get("protocol"), "build": fields.get("build"), "isOlder": False}
        if method == "team.board":
            return self.board(**fields)
        if method == "team.projects":  # the window asks by itself, so it is no order of the person
            while (self.folder / "list-is-late").exists():
                time.sleep(MOMENT)
            return self.read("projects.json") if (self.folder / "projects.json").exists() else {"projects": [], "problem": ""}
        if method == "team.lending":
            return self.read("lending.json") if (self.folder / "lending.json").exists() else {"mine": {"hasScript": False}, "others": [], "asked": []}
        if method == "team.lend-uses":
            return self.read("uses.json")[fields.get("pc", "")]
        if method == "team.assets":
            return self.page(**fields)
        return self.order(method, fields, window) if method.startswith("team.") else {}

    def serve(self, pipe):
        """One window, or one of its questions. It ends when the other side goes."""
        window = ctypes.c_ulong()
        ctypes.windll.kernel32.GetNamedPipeClientProcessId(ctypes.c_void_p(pipe), ctypes.byref(window))
        text = b""
        try:
            while True:
                while b"\n" not in text:
                    text += _winapi.ReadFile(pipe, SIZE)[0]
                line, text = text.split(b"\n", 1)
                asked = json.loads(line)
                try:
                    said = {"result": self.answer(asked["method"], asked.get("parameters", {}), window.value)}
                except RuntimeError as problem:
                    said = {"error": str(problem)}
                _winapi.WriteFile(pipe, json.dumps(said).encode() + b"\n")
        except OSError:
            _winapi.CloseHandle(pipe)

    def run(self):
        while True:
            pipe = _winapi.CreateNamedPipe(self.pipe, BOTH_WAYS, NO_OTHER_COMPUTER, PLACES, SIZE, SIZE, 0, 0)
            try:
                _winapi.ConnectNamedPipe(pipe)
            except OSError:  # it came before this waited, or went already
                pass
            threading.Thread(target=self.serve, args=(pipe,), daemon=True).start()


if __name__ == "__main__":
    Host(*sys.argv[1:]).run()
