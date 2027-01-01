"""The network of a team as two people use it: two editors, each with its own settings and host, the true nextlink, nextdoor and iroh-relay,
and only the mouse and the keys. No operation of a host is called here. Skipped without those programs; TEAM_NET=1 makes that an error.

With NEXTEDITOR_PICTURES=folder each step of the story leaves a picture of both windows there. All names here are invented.

    NEXTLINK=<nextlink.exe> NEXTDOOR=<nextdoor.exe> IROH_RELAY=<iroh-relay.exe> python scripts/test.py team_mouse
"""
import hashlib
import json
import os
from pathlib import Path
import signal
import subprocess
import threading
import time
import unittest

from editor import HIDDEN, LOST, PROGRAM, wait_until
from host import HostTest, is_open
from team import Door, Relay, programs
from test_team_assets_view import ANSWERED
from test_team_net import setUpModule  # noqa: F401 (skips this module too)
from test_team_page import ANSWERED as PAGE_ANSWERED
from test_team_page import OPEN

RUI, BIA = "Rui Inventado", "Bia Inventada"
IGNORED = "# NextEditor assets: shared by the network of the team\n*.png\n*.wav\n# NextEditor assets end\n"
# What was just drawn may be pressed after 0.7 s: this moves the clock of the window.
SETTLED = ("wait 10", OPEN, "wait 10")
ASSETS = "click 26 234"  # the button at the left, whose only name is its icon
TEAM = ('click "Tools"', *SETTLED, 'click "Team"')


class Person:
    """Somebody at a PC of their own: one window at a time, whose hands this test moves."""

    def __init__(self, test, name):
        self.test, self.name = test, name
        self.room = test.place / name
        self.store, self.game, self.bin = self.room / "store", self.room / "game", self.room / "bin"
        self.store.mkdir(parents=True)
        (self.store / "settings.json").write_text(json.dumps({"host.enabled": True, "team.enabled": True}), encoding="utf-8")
        self.window, self.count = None, 0
        test.addCleanup(self.end_host)

    def open(self, folder=None):
        """The editor, as they start it. The one of before closes, and the host goes on."""
        self.close()
        self.count += 1
        self.steps, self.printed = self.room / f"steps-{self.count}.txt", []
        self.steps.write_bytes(b"")
        host = f"--hidden --owner {os.getpid()} --idle 60 --nextlink {programs()['NEXTLINK']} --team-relay {self.test.relay.url} --team-rest 0.5 --team-bin {self.bin}"
        line = [str(PROGRAM), str(folder) if folder else "--empty", *HIDDEN, "--size", "1280x900", "--settings", str(self.store), "--accounts", str(self.room / "person"),
                "--host", host, "--step", f"follow {self.steps}"]
        self.window = subprocess.Popen(line, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, encoding="utf-8")
        self.reader = threading.Thread(target=self.read, args=(self.window.stdout, self.printed), daemon=True)
        self.reader.start()
        self.test.addCleanup(self.close)

    @staticmethod
    def read(said, printed):
        for line in said:
            if line.startswith("{"):
                printed.append(json.loads(line))

    def close(self):
        if self.window:
            with open(self.steps, "ab") as file:
                file.write(b"follow\n")
            try:
                self.window.wait(20)
            except subprocess.TimeoutExpired:
                self.window.kill()
                self.window.wait()
            self.reader.join()
            self.window.stdout.close()
            self.window = None

    def end_host(self):
        try:
            process = json.loads((self.store / "host/running.json").read_text(encoding="utf-8"))["process"]
        except (OSError, ValueError):
            return
        if is_open(self.store):
            os.kill(process, signal.SIGTERM)
            wait_until(lambda: not is_open(self.store), 10, "the host did not end")

    def do(self, *steps, seconds=90):
        """Plays these steps now, and gives the state after them."""
        before, states = len(self.printed), 1 + steps.count("state")
        with open(self.steps, "ab") as file:
            file.write("".join(f"{step}\n" for step in (*steps, "state")).encode())

        def new():
            return list(self.printed[before:])
        wait_until(lambda: sum("folder" in each for each in new()) == states or self.window.poll() is not None, seconds, lambda: f"{self.name} never did {steps}: {new()}")
        if lost := [each["error"] for each in new() if each.get("error", "").startswith(LOST)]:
            last = ([each for each in new() if "folder" in each] or [{}])[-1]
            self.test.fail(f"{self.name}: {lost}, at {last.get('team')}, {last.get('assets')}, {last.get('lines')}")
        self.test.assertIsNone(self.window.poll(), f"The window of {self.name} ended at {steps}")
        return new()[-1]

    def names(self):
        """The names on the window now."""
        self.do("names")
        return [name for _, name, *_ in next(each["names"] for each in reversed(self.printed) if "names" in each)]

    def until(self, place, done, seconds=40):
        """The state of the page Team or of the view Assets, when it is as the test wants it."""
        kept = {}

        def look():
            kept.update(now=self.do("wait 5")[place])
            return done(kept["now"])
        wait_until(look, seconds, lambda: f"{self.name} never came to that: {kept['now']}")
        return kept["now"]

    def groups(self, newer=0, missing=0, both=0, deleted=0):
        """Waits until the view Assets has so many lines of each kind, and nothing comes any more."""
        return self.until("assets", lambda assets: assets["groups"][:4] == [newer, missing, both, deleted], 60)

    def says(self, words):
        """A line of the view Assets begins with this."""
        return any(line.startswith(words) for line in self.do("wait 5")["assets"]["lines"])

    def in_bin(self):
        return [hashlib.sha256(file.read_bytes()).hexdigest() for file in sorted(self.bin.rglob("*")) if file.is_file()]

    def hashes(self):
        return {file.relative_to(self.game).as_posix(): hashlib.sha256(file.read_bytes()).hexdigest() for file in sorted(self.game.rglob("*")) if file.suffix in (".png", ".wav")}


class MouseTest(HostTest):
    def setUp(self):
        super().setUp()
        self.door = Door(self)
        self.relay = Relay(self, self.door)

    def picture(self, name, *people):
        """Both windows, as they are now."""
        if folder := os.environ.get("NEXTEDITOR_PICTURES"):
            for person in people:
                person.do("wait 5", f"shot {Path(folder).resolve() / f'{name}-{person.name}.png'}", "wait 10")

    def git(self, folder, *words):
        subprocess.run(["git", "-C", str(folder), "-c", "user.name=Rui", "-c", "user.email=rui@example.com", *words], check=True, capture_output=True)

    def test_two_people(self):
        rui, bia = Person(self, "rui"), Person(self, "bia")
        code = self.makes_the_network(rui)
        self.lets_her_in(rui, bia, code)
        self.share(rui, bia)
        self.downloads_all(rui, bia)
        self.gets_the_newer_one(rui, bia)
        self.gets_both(rui, bia)
        self.deletes_too(rui, bia)
        self.is_taken_out(rui, bia)

    def test_a_folder_without_git(self):
        """Rui shares a folder of models on the page, Bia picks an empty folder for it and brings one model."""
        rui, bia = Person(self, "rui"), Person(self, "bia")
        self.lets_her_in(rui, bia, self.makes_the_network(rui))
        his, hers = rui.room / "models", bia.room / "my models"
        for name in ("castle.fbx", "dragon.fbx"):
            (his / name).parent.mkdir(exist_ok=True)
            (his / name).write_bytes(os.urandom(100_000))
        hers.mkdir()
        rui.do("see Share another folder...", *SETTLED, 'click "Share another folder..."', "wait 20", *SETTLED, f"place {his}", 'click "Pick a folder..."', "wait 20", 'until "isBusy":false', *SETTLED,
               'click "What"', "wait 5", 'click "All of the folder"', *SETTLED)
        self.assertIn("1 person gets it.", rui.do("wait 5")["team"]["lines"])
        self.picture("8a-form", rui)
        rui.do('click "Share"', *PAGE_ANSWERED)
        bia.until("team", lambda team: f"{RUI} shares it: all of the folder. You can get it and change it." in team["lines"])
        self.picture("8b-shared", rui, bia)
        bia.do("see Pick a folder...", *SETTLED, f"place {hers}", 'click "Pick a folder..."', "wait 20", 'until "isBusy":false', *PAGE_ANSWERED)
        bia.until("team", lambda team: any(line.startswith("models is in ") for line in team["lines"]))
        self.picture("8c-has-a-folder", bia)
        bia.open(hers)
        bia.do("wait 20", ASSETS, "wait 20")
        bia.groups(missing=2)
        self.assertEqual(list(hers.iterdir()), [])
        bia.do('move "castle.fbx"', "see Download castle.fbx", *SETTLED, 'click "Download castle.fbx"', *ANSWERED)
        bia.groups(missing=1)
        self.assertEqual([file.name for file in hers.iterdir() if file.is_file()], ["castle.fbx"])
        self.assertEqual((hers / "castle.fbx").read_bytes(), (his / "castle.fbx").read_bytes())
        self.picture("8d-one-model", bia)

    def share(self, rui, bia):
        """A project that both have by git, whose assets only Rui has."""
        for name, count in (("art/hero.png", 3_000_000), ("art/sky.png", 200_000), ("art/old.png", 1000), ("sound/step.wav", 50_000)):
            file = rui.game / name
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_bytes(os.urandom(count))
        (rui.game / ".gitignore").write_text(IGNORED, encoding="utf-8")
        (rui.game / "readme.md").write_text("# An invented game\n", encoding="utf-8")
        self.git(rui.game, "init", "--initial-branch=main")
        self.git(rui.game, "add", ".")
        self.git(rui.game, "commit", "-m", "First")
        self.git(bia.room, "clone", str(rui.game), str(bia.game))
        self.assertEqual(bia.hashes(), {})
        for person in (rui, bia):
            person.open(person.game)
            first, last = ("Share this project...", "Share") if person is rui else ("Use this folder...", "Use it")
            person.do("wait 20", ASSETS, f"see {first}", *SETTLED, f'click "{first}"', "wait 20", *(['until "isBusy":false'] if person is rui else []), *SETTLED)
            self.picture("3a-question", person)
            person.do(f'click "{last}"', *ANSWERED, 'until "isRead":true')
        bia.groups(missing=4)
        rui.until("assets", lambda assets: "Nothing to do" in assets["lines"])
        self.picture("3b-not-on-this-pc", rui, bia)
        self.assertEqual(bia.hashes(), {})
        self.assertTrue(bia.says("Not on this PC: 4, "))

    def downloads_all(self, rui, bia):
        (button,) = [name for name in bia.names() if name.startswith("Download all: 4, ")]
        bia.do(*SETTLED, f'click "{button}"', *ANSWERED)
        self.assert_same(rui, bia)
        self.picture("4-downloaded", rui, bia)

    def assert_same(self, rui, bia):
        """Nothing is left to do for her, and her files are his."""
        bia.groups()
        self.assertEqual(bia.hashes(), rui.hashes())

    def gets_the_newer_one(self, rui, bia):
        before = bia.hashes()
        (rui.game / "art/hero.png").write_bytes(os.urandom(3_100_000))
        bia.groups(newer=1)
        self.assertTrue(bia.says("Newer in the team: 1, "))
        bia.do("wait 100")
        self.assertEqual(bia.hashes(), before)
        self.picture("5a-newer", rui, bia)
        bia.do('move "art/hero.png"', "see Download hero.png", *SETTLED, 'click "Download hero.png"', *ANSWERED)
        self.assert_same(rui, bia)
        self.assertEqual(bia.in_bin(), [])  # only what she made herself goes there
        self.picture("5b-newer-is-here", rui, bia)

    def gets_both(self, rui, bia):
        for person in (rui, bia):
            (person.game / "art/sky.png").write_bytes(os.urandom(210_000))
        his, hers = (person.hashes()["art/sky.png"] for person in (rui, bia))
        for person in (rui, bia):
            person.groups(both=1)
        bia.do("see Get both", *SETTLED)
        self.picture("6a-both-changed", rui, bia)
        bia.do('click "Get both"', *ANSWERED)
        wait_until(lambda: len(bia.hashes()) == 5, 30, lambda: f"his never came beside hers: {bia.hashes()}")
        bia.until("assets", lambda assets: not assets["groups"][2])
        now = bia.hashes()
        (beside,) = set(now) - set(rui.hashes())
        self.assertEqual((now["art/sky.png"], now[beside]), (hers, his))
        self.picture("6b-both-are-here", rui, bia)

    def deletes_too(self, rui, bia):
        old = rui.hashes()["art/old.png"]
        (rui.game / "art/old.png").unlink()  # another program did it, which is not a deletion for the team
        rui.groups(newer=1, missing=2)  # hers, his own beside it as she has it, and this one
        rui.do('right "art/old.png"', *SETTLED, 'click "Delete for all..."', *SETTLED, 'click "Delete for all"', *ANSWERED)
        bia.groups(deleted=1)
        self.assertEqual(bia.hashes()["art/old.png"], old)
        bia.do("see Delete here too", *SETTLED)
        self.picture("6c-deleted-in-the-team", rui, bia)
        bia.do('click "Delete here too"', *ANSWERED)
        wait_until(lambda: "art/old.png" not in bia.hashes(), 20, "it is still at her")
        self.assertIn(old, bia.in_bin())
        bia.until("assets", lambda assets: not assets["groups"][3])
        self.picture("6d-deleted-here-too", rui, bia)

    def is_taken_out(self, rui, bia):
        rui.do(*TEAM, "see Take out", *SETTLED, 'click "Take out"', *SETTLED)
        self.picture("7a-question", rui)
        rui.do('click "##teamQuestion/Take out"', *PAGE_ANSWERED)
        bia.do(*TEAM, "wait 10")
        bia.until("team", lambda team: team["board"]["state"] == "none")
        said = bia.do("wait 20")
        self.assertRegex(" ".join(said["team"]["lines"]), "out of the team. Your files are all still here")
        self.assertIn("This PC is in no network of a team, or the network does not run.", said["assets"]["lines"])
        before = bia.hashes()
        (rui.game / "art/hero.png").write_bytes(os.urandom(3_200_000))
        rui.until("team", lambda team: "1 of 1 PC on" in team["lines"])
        time.sleep(5)
        self.assertEqual(bia.hashes(), before)
        self.assertEqual(bia.do("wait 5")["assets"]["groups"], [])
        self.picture("7b-taken-out", rui, bia)

    def makes_the_network(self, rui):
        """Rui types his name, the server and its password, and copies the code to a note."""
        rui.open()
        rui.do(*TEAM, 'until "state":"none"', *SETTLED)
        self.picture("1a-nothing", rui)
        rui.do('click "Your name"', f"type {RUI}", "wait 5", 'click "Server"', f"type {self.door.address}", "wait 5", 'click "Make the network..."', *SETTLED, f"type {self.door.password}", "wait 5")
        self.picture("1b-password", rui)
        rui.do("key enter", 'until "state":"member"', "see Code for a new member", *SETTLED, 'click "Code for a new member"', "see Copy", *SETTLED, 'until "isWaiting":false', *SETTLED)
        self.picture("1c-code", rui)
        note = rui.room / "note.txt"
        note.write_bytes(b"")
        rui.do('click "Copy"', "wait 5", 'click "Close"', "wait 5", f"open {note}", "wait 20", "key ctrl+v", "wait 5", "key ctrl+s", 'until "unsaved":[]')
        code = note.read_text(encoding="utf-8").strip()
        self.assertEqual(code.split("/")[0], self.door.address)
        return code

    def lets_her_in(self, rui, bia, code):
        """Bia types the code. The number on her screen is at Rui too, and he lets her in."""
        bia.open()
        bia.do(*TEAM, 'until "state":"none"', *SETTLED, 'click "Your name"', f"type {BIA}", "wait 5", 'click "Type the code..."', *SETTLED, f"type {code}", "wait 5", 'click "Knock"', *PAGE_ANSWERED, 'until "state":"knocking"')
        rui.do(*TEAM, "see Let in", *SETTLED)
        self.picture("2a-number", rui, bia)
        (number,) = [line.removeprefix("Number of this PC: ") for line in bia.do("wait 5")["team"]["lines"] if line.startswith("Number of this PC: ")]
        self.assertRegex(number, r"^\d{3} \d{3}$")
        (knock,) = [line for line in rui.do("wait 5")["team"]["lines"] if line.startswith(BIA)]
        self.assertTrue(knock.endswith(f"Number on their screen: {number}"), knock)
        rui.do('click "Let in"', *PAGE_ANSWERED)
        for person in (rui, bia):
            person.until("team", lambda team: team["board"]["state"] == "member" and "2 of 2 PCs on" in team["lines"])
        self.picture("2b-both-in", rui, bia)


if __name__ == "__main__":
    unittest.main()
