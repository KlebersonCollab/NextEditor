"""The shared projects that this PC knows, with their folder, their rights and a state each: src/nexthost/team/projects.cpp, without a network."""

from concurrent.futures import ThreadPoolExecutor
import json
import os
import subprocess
import sys
import unittest

from editor import FOLDERS, ROOT, remove

sys.path.insert(0, str(ROOT / "scripts"))
from tools import find_zig

TEAM = "src/nexthost/team"
SOURCES = ["tests/team_projects_probe.cpp", f"{TEAM}/projects.cpp", f"{TEAM}/state.cpp", f"{TEAM}/records.cpp", f"{TEAM}/rules.cpp", f"{TEAM}/members.cpp", "src/platform/files.cpp", "src/platform/key_files.cpp"]
FLAGS = ["-target", "x86_64-windows-gnu", "-std=c++23", "-O1", "-DUNICODE", "-D_UNICODE", "-DNOMINMAX", "-DWIN32_LEAN_AND_MEAN", "-Isrc", "-isystem", "thirdparty/nlohmann"]
LIBRARIES = ["-luser32", "-lshell32", "-lole32", "-ladvapi32", "-lbcrypt"]
BUILT = FOLDERS / f"team-projects-{os.getpid()}"
GAME, MODELS = "a1" * 20, "b2" * 32
NONE, GETS, CHANGES = range(3)
SAME, BOTH, NOT_HERE, ONLY_HERE = 0, 2, 3, 6  # State::What


def zig(*arguments):
    made = subprocess.run([find_zig(), "c++", *map(str, arguments)], cwd=ROOT, capture_output=True, encoding="utf-8", errors="replace")
    if made.returncode:
        raise RuntimeError("the program of this test was not built:\n" + made.stderr[:3000])


def setUpModule():
    BUILT.mkdir(parents=True, exist_ok=True)
    objects = [BUILT / (source.replace("/", "-") + ".o") for source in SOURCES]
    with ThreadPoolExecutor(4) as pool:
        list(pool.map(lambda each: zig("-c", each[0], *FLAGS, "-o", each[1]), zip(SOURCES, objects, strict=True)))
    zig(*objects, *FLAGS[:2], *LIBRARIES, "-o", BUILT / "probe.exe")


def tearDownModule():
    remove(BUILT)


def shared(project=GAME, **more):
    return {"id": project, "name": "Game", "git": "https://github.com/owner/game.git", "all": "gets", "people": {"ana": "changes", "bia": "changes"}} | more


class Projects(unittest.TestCase):
    def setUp(self):
        self.place = BUILT / self._testMethodName
        self.folders = [self.place / name for name in ("game", "other")]
        for folder in self.folders:
            folder.mkdir(parents=True)
        self.list = self.place / "projects.json"

    def ask(self, *steps):
        """What each step says, after the files were read."""
        file = self.place / "steps.json"
        file.write_text(json.dumps([["open", str(self.place)], *steps]), encoding="utf-8")
        said = subprocess.run([BUILT / "probe.exe", file], capture_output=True, encoding="utf-8", timeout=60)
        self.assertEqual(said.returncode, 0, said.stderr)
        return json.loads(said.stdout)

    def test_kept_and_read_again(self):
        folder = str(self.folders[0])
        said = self.ask(["share", shared()], ["share", shared(MODELS, name="Models", git="")], ["folder", GAME, folder], ["allow", GAME, ".py", True], ["changed", GAME, "a.png", "1"], ["save", GAME], ["all"])
        self.assertEqual(said[:-1], ["", "", "", "", "", "told", ""])
        again = self.ask(["all"], ["changed", GAME, "a.png", "1"], ["lines", GAME])
        self.assertEqual(again, ["", said[-1], "", {"a.png": [SAME, ""]}])
        self.assertEqual(again[1][GAME], {"shared": shared(), "folder": self.folders[0].as_posix(), "kinds": [".py"], "whole": True, "count": 1})
        self.assertTrue((self.place / GAME / "state.lines").is_file())
        # a new name and other rights leave the folder, the kinds and the state
        other = shared(name="New name", all="none")
        self.assertEqual(self.ask(["share", other], ["all"])[2][GAME], again[1][GAME] | {"shared": other})

    def test_rights(self):
        rights = [["right", GAME, person] for person in ("ana", "caio", "")]
        self.assertEqual(self.ask(["share", shared()], *rights, ["right", MODELS, "ana"])[2:], [CHANGES, GETS, NONE, NONE])
        refused = "a.png: it is not signed by somebody who may change the project"
        said = self.ask(["records of", GAME, 2, "a.png", "1"], ["records of", GAME, 3, "a.png", "2"], ["people", {"1": "ana", "3": "caio"}], ["records of", GAME, 2, "a.png", "3"])
        self.assertEqual(said[1:], ["1", refused, "", refused])
        # this person only gets: the change stays a difference of this copy, and with the right again it is told
        said = self.ask(["share", shared(people={})], ["changed", GAME, "a.png", "1"], ["lines", GAME], ["share", shared()], ["changed", GAME, "a.png", "1"])
        self.assertEqual(said[1:], ["", "", {"a.png": [ONLY_HERE, ""]}, "", "told"])

    def test_who_lost_the_right_is_signed_again(self):
        said = self.ask(["share", shared()], ["records of", GAME, 2, "a.png", "1"], ["share", shared(people={"ana": "changes"})], ["sign again", GAME, [2]], ["lines", GAME], ["sign again", GAME, [2]])
        self.assertEqual(said[2:], ["1", "", 1, {"a.png": [NOT_HERE, ""]}, 0])

    def test_folder(self):
        one, other = map(str, self.folders)
        said = self.ask(["share", shared()], ["share", shared(MODELS, name="Models")], ["folder", GAME, one], ["folder", MODELS, one.upper()], ["folder", MODELS, "game"], ["folder", MODELS, one + "-none"], ["folder", "c3" * 20, one])
        self.assertEqual(said[3:], ["", "the folder is the one of the project Game", "the folder is not there", "the folder is not there", "this project is not shared"])
        # an older file in another clone is not told as the newest one, also after a start
        said = self.ask(["changed", GAME, "a.png", "1"], ["changed", GAME, "a.png", "2"], ["folder", GAME, one], ["lines", GAME], ["folder", GAME, other], ["lines", GAME])
        self.assertEqual(said[1:], ["told", "told", "", {"a.png": [SAME, ""]}, "", {"a.png": [NOT_HERE, ""]}])
        said = self.ask(["changed", GAME, "a.png", "1"], ["lines", GAME], ["folder", GAME, ""], ["all"])
        self.assertEqual((said[1:4], said[4][GAME]["folder"]), (["told", {"a.png": [BOTH, ""]}, ""], ""))

    def test_kinds(self):
        said = self.ask(["share", shared()], ["folder", GAME, str(self.folders[0])], ["changed", GAME, "a.py", "1"], ["lines", GAME], ["allow", GAME, ".py", True], ["lines", GAME], ["allow", GAME, ".py", False], ["lines", GAME], ["allow", GAME, ".png", True])
        no = {"a.py": [SAME, ".py runs by itself and is not allowed here"]}
        self.assertEqual(said[4:], [no, "", {"a.py": [SAME, ""]}, "", no, "this kind does not run by itself"])

    def test_removed(self):
        (self.folders[0] / "a.png").write_bytes(b"a")
        said = self.ask(["share", shared()], ["folder", GAME, str(self.folders[0])], ["changed", GAME, "a.png", "1"], ["save", GAME], ["remove", GAME], ["remove", GAME], ["all"], ["save", GAME])
        self.assertEqual(said[5:], ["", "", {}, "this project is not shared"])
        self.assertFalse((self.place / GAME).exists())
        self.assertTrue((self.folders[0] / "a.png").is_file())
        self.assertEqual(self.ask(["all"]), ["", {}])

    def test_a_list_that_cannot_be_read_stays(self):
        self.ask(["share", shared()])
        good = self.list.read_text(encoding="utf-8")
        for wrong in (good[:-9], "[]", "{}", good.replace('"gets"', '"all"'), good.replace(GAME, "../" + GAME[3:]), good.replace('"folder"', '"place"')):
            self.list.write_text(wrong, encoding="utf-8")
            said = self.ask(["share", shared(MODELS)], ["all"])
            self.assertIn("broken", said[0], wrong)
            self.assertEqual(said[1:], ["the list of the shared projects is not read yet", {}])
            self.assertEqual(self.list.read_text(encoding="utf-8"), wrong)

    def test_a_file_that_another_program_holds(self):
        import msvcrt

        self.ask(["share", shared()], ["changed", GAME, "a.png", "1"], ["save", GAME])
        for file, words in ((self.list, "holds the list"), (self.place / GAME / "state.lines", "holds the state")):
            with file.open("r+b") as held:
                msvcrt.locking(held.fileno(), msvcrt.LK_NBLCK, 1)
                said = self.ask(["share", shared(MODELS)])
                held.seek(0)
                msvcrt.locking(held.fileno(), msvcrt.LK_UNLCK, 1)
            self.assertIn(words, said[0])
        self.assertEqual(self.ask(["all"])[1][GAME]["count"], 1)

    def test_a_state_that_is_broken(self):
        self.ask(["share", shared()], ["changed", GAME, "a.png", "1"], ["save", GAME])
        file = self.place / GAME / "state.lines"
        file.write_bytes(file.read_bytes()[:-15])
        self.assertFalse(self.ask(["all"])[1][GAME]["whole"])
        file.unlink()
        said = self.ask(["all"], ["changed", GAME, "a.png", "1"])
        self.assertEqual((said[1][GAME]["count"], said[2]), (0, "told"))

    def test_what_is_refused(self):
        wrong = [5, {}, {"id": "../" + GAME[3:]}, {"id": GAME.upper()}, {"id": "a1"}, {"name": ""}, {"name": 5}, {"all": "owner"}, {"people": []}, {"people": {"ana": "all"}}, {"people": {"": "gets"}}]
        wrong += [{"parts": parts} for parts in ("*", [5], [""], ["/"], ["!"], ["!*.tmp"], ["../other/"], ["C:/x/"], ["a\nb"], ["# all"], ["x"] * 51, ["x" * 241])]
        wrong += [{"git": git} for git in ("http://a.b/c", "file:///c:/x", "--upload-pack=x", "https://token@host/a/b", "https://a:b@host/a/b", "ssh://u:p@host/x", "ssh://-oProxyCommand=x/y", "git@-oProxyCommand=x:a/b", "https://a/b c", "ext::sh -c x", "C:/x")]
        wrong = [each if each == 5 or each == {} else shared() | each for each in wrong]
        said = self.ask(*(["share", each] for each in wrong), ["all"])
        for each, why in zip(wrong, said[1:-1], strict=True):
            self.assertTrue(why, each)
        self.assertEqual(said[-1], {})
        good = ["ssh://git@host.com:22/a/b.git", "git@github.com:owner/game.git", "https://host/a", ""]
        self.assertEqual(self.ask(*(["share", shared(git=each)] for each in good)), [""] * 5)


if __name__ == "__main__":
    unittest.main()
