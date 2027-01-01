"""Projects that one shares and the others hear of: who gets them, which parts of the folder, and a folder of their own for them. True hosts
with fake_nextlink.py and true files. See docs/specs/team-network.md, "Projects and the catalogue".
"""
import json
import time
import unittest

from editor import wait_until
from team import HIS
from test_team_get import GetTest
from test_team_look import REST
from test_team_projects_host import BIA, PROJECT, assets, content, project

PARTS = ["Beasts/**/Final/", "!*.blend", "!Old/"]


def offered(pc):
    return {each["name"]: each for each in pc.page.call("team.projects")["offered"]}


def here(pc):
    return [each["name"] for each in pc.page.call("team.projects")["projects"]]


class Catalogue(GetTest):
    def setUp(self):
        super().setUp()
        self.rui = self.owner()
        self.bia = self.member(self.rui)
        self.wire(self.rui, self.bia)
        self.connect(self.rui, self.bia)

    def shares(self, pc, **fields):
        self.game(pc).mkdir(parents=True, exist_ok=True)
        return self.press(pc, "team.share", **{"folder": str(self.game(pc)), "name": "Models", "id": PROJECT, "parts": PARTS} | fields)["id"]

    def has(self, pc, **fields):
        self.game(pc).mkdir(parents=True, exist_ok=True)
        return self.press(pc, "team.have", **{"id": PROJECT, "folder": str(self.game(pc))} | fields)

    def other(self):
        folder = self.place / "other"
        folder.mkdir(exist_ok=True)
        return str(folder)

    def hears(self, pc, *names):
        wait_until(lambda: sorted(offered(pc)) == sorted(names), 15, lambda: f"{pc.name} is offered {offered(pc)}")

    def test_only_the_parts(self):
        """The finished models of a large project, without what lies beside them and whatever .gitignore says."""
        self.write(self.rui, Beasts__Cow__Final__cow="c1", Beasts__Cow__Final__skins__red="r1", Beasts__Cow__Final__Old__cow="x", Beasts__Cow__Temp__cow="x", _tmp__Final__cow="x", cow="x")
        (self.game(self.rui) / "Beasts/Cow/Final/cow.blend").write_text("x", encoding="utf-8")
        (self.game(self.rui) / ".gitignore").write_text("*.png\nFinal/\n", encoding="utf-8")
        self.shares(self.rui)
        self.hears(self.bia, "Models")
        one = offered(self.bia)["Models"]
        self.assertEqual((one["by"], one["parts"], one["mayChange"], here(self.bia)), ("Rui", PARTS, False, []))
        self.has(self.bia)
        self.until(self.bia, {"Beasts/Cow/Final/cow.png": "not-here", "Beasts/Cow/Final/skins/red.png": "not-here"})
        self.sees_all(self.rui)
        self.assertEqual(set(assets(self.rui)), {"Beasts/Cow/Final/cow.png", "Beasts/Cow/Final/skins/red.png"})
        self.assertEqual(list(self.game(self.bia).rglob("*.png")), [])  # nothing comes without a press
        self.assertEqual(offered(self.bia), {})

    def test_a_folder_without_git(self):
        self.write(self.rui, door="d1", art__wall="w1")
        made = self.shares(self.rui, id="", parts=["*"])
        self.hears(self.bia, "Models")
        self.has(self.bia, id=made)
        wait_until(lambda: {path: each["what"] for path, each in assets(self.bia, made).items()} == {"door.png": "not-here", "art/wall.png": "not-here"}, 15, "she does not see all")
        self.write(self.bia, lamp="l1")  # all that is in it is an asset there too
        wait_until(lambda: assets(self.rui, made).get("lamp.png", {}).get("what") == "not-here", 15, "he does not see hers")

    def test_her_folder(self):
        self.shares(self.rui)
        self.hears(self.bia, "Models")
        self.write(self.bia, diary="x")
        self.refused("not empty", self.has, self.bia)
        self.refused("not there", self.has, self.bia, folder=str(self.place / "none"))
        self.refused("whole disk", self.has, self.bia, folder=self.place.anchor)
        self.refused("nobody shares", self.has, self.bia, id="ab" * 20)
        self.assertEqual(here(self.bia), [])
        self.has(self.bia, withFiles=True)
        self.assertEqual(here(self.bia), ["Models"])
        self.shares(self.rui, id="cd" * 20, name="Game", folder=self.other(), parts=[])
        self.hears(self.bia, "Game")
        self.refused("clone", self.press, self.bia, "team.have", id="cd" * 20, folder=str(self.place / "bia"), withFiles=True)

    def test_other_parts_than_she_looked_at(self):
        """Taken only with the parts that her page showed: the others may be all of her folder."""
        self.shares(self.rui)
        self.hears(self.bia, "Models")
        self.shares(self.rui, parts=["*"])
        wait_until(lambda: offered(self.bia)["Models"]["parts"] == ["*"], 15, "she does not hear of the other parts")
        self.refused("other parts of it are shared since you looked", self.has, self.bia, parts=PARTS)
        self.assertEqual((here(self.bia), list(offered(self.bia))), ([], ["Models"]))

    def test_who_has_no_right_does_not_see_it(self):
        self.shares(self.rui, all="none")
        self.shares(self.rui, id="cd" * 20, name="Open", folder=self.other())
        self.hears(self.bia, "Open")
        self.assertNotIn("Models", json.dumps([order["line"] for order in self.rui.got("send")]))
        self.shares(self.rui, all="none", people={BIA: "gets"})
        self.hears(self.bia, "Models", "Open")
        self.write(self.rui, Beasts__Final__a="a1")
        self.has(self.bia)
        self.until(self.bia, {"Beasts/Final/a.png": "not-here"})
        # who only gets changes nothing for the others
        self.write(self.bia, Beasts__Final__hers="h1")
        self.sees_all(self.bia)
        self.assertEqual(set(assets(self.rui)), {"Beasts/Final/a.png"})
        self.refused("only who shared it first", self.shares, self.bia)
        # taken away again: it goes from her PC, and her files stay
        self.shares(self.rui, all="none")
        wait_until(lambda: here(self.bia) == [], 15, "it is still there")
        self.assertEqual(list(offered(self.bia)), ["Open"])
        self.assertTrue((self.game(self.bia) / "Beasts/Final/hers.png").is_file())
        self.refused("nobody shares", self.has, self.bia, withFiles=True)

    def test_other_parts(self):
        self.write(self.rui, Beasts__Final__a="a1", Beasts__Draft__b="b1")
        self.shares(self.rui)
        self.hears(self.bia, "Models")
        self.has(self.bia)
        self.until(self.bia, {"Beasts/Final/a.png": "not-here"})
        self.write(self.bia, private="p1", Beasts__Draft__mine="m1")
        self.sees_all(self.rui, self.bia)
        self.shares(self.rui, parts=["Beasts/Draft/"])
        wait_until(lambda: project(self.bia)["newParts"] == ["Beasts/Draft/"], 15, "she does not hear of the other parts")
        self.assertEqual((project(self.bia)["parts"], project(self.bia)["changedBy"]), (PARTS, "Rui"))
        self.refused("other parts of it are shared since you looked", self.has, self.bia, withFiles=True, parts=PARTS)
        self.assertEqual((project(self.bia)["parts"], project(self.bia)["newParts"]), (PARTS, ["Beasts/Draft/"]))
        self.assertNotIn(content("m1"), self.offers(self.bia))  # nothing more of her folder goes out before her press
        self.has(self.bia, withFiles=True, parts=["Beasts/Draft/"])
        wait_until(lambda: project(self.bia)["parts"] == ["Beasts/Draft/"] and "Beasts/Draft/b.png" in assets(self.bia), 15, "she does not see the other part")
        self.assertEqual((project(self.bia)["newParts"], project(self.bia)["changedBy"]), (None, ""))
        wait_until(lambda: content("m1") in self.offers(self.bia), 15, "hers is not offered")
        self.assertNotIn(content("p1"), self.offers(self.bia))
        withdrawn = [order["file"] for order in self.rui.got("withdraw")]
        self.assertIn(content("a1"), withdrawn)
        self.assertIn("not in what the project shares", assets(self.bia)["Beasts/Final/a.png"]["refused"])

    def test_after_a_start_and_while_she_was_off(self):
        self.shares(self.rui)
        self.hears(self.bia, "Models")
        self.part(self.rui, self.bia)
        self.shares(self.rui, name="Creatures")
        self.connect(self.rui, self.bia)
        self.hears(self.bia, "Creatures")
        self.bia.process.kill()
        self.bia.process.wait()
        self.bia.start("--team-rest", str(REST))
        self.hears(self.bia, "Creatures")

    def given(self, path, *pcs):
        """His program may give this file to these PCs and nobody else."""
        def now():
            return next((order["to"] for order in reversed(self.rui.got("offer")) if order["path"] == path.as_posix()), None)
        wait_until(lambda: now() == sorted(pcs), 15, lambda: f"{path.name} is given to {now()}")

    def asks(self, name, number):
        """Her program asks his for this content, whatever her host thinks of that. Gives what came."""
        part = self.place / f"{number}.part"
        self.bia.tell(do="fetch", file=content(name), size=len(name), part=str(part), **{"from": [self.rui.id]})
        time.sleep(1)
        return part.read_text(encoding="utf-8") if part.exists() else None

    def test_who_lost_the_right_fetches_nothing(self):
        cow = self.game(self.rui) / "Beasts/Final/cow.png"
        self.write(self.rui, Beasts__Final__cow="c1")
        self.shares(self.rui)
        self.given(cow, self.bia.id)
        self.assertEqual(self.asks("c1", 1), "c1")
        self.shares(self.rui, all="none")
        self.given(cow)
        self.assertIsNone(self.asks("c1", 2))  # she knows the id still
        self.shares(self.rui, all="none", people={BIA: "gets"})
        self.given(cow, self.bia.id)
        self.assertEqual(self.asks("c1", 3), "c1")
        self.rui.tell(change={"change": "remove", "key": self.bia.id, "by": self.rui.id})
        self.given(cow)
        self.assertIsNone(self.asks("c1", 4))

    def test_the_same_in_two_projects(self):
        """One project is for Bia and the other one for Ivo. Who may have a file by one of them gets it."""
        ivo = "1f01f01f01f0"
        self.rui.tell(change={"change": "add", "key": HIS, "person": ivo, "name": "Ivo", "pc": "IVO", "by": self.rui.id})
        self.board(self.rui, lambda board: len(board["people"]) == 3)
        beasts = self.game(self.rui) / "Beasts"
        self.write(self.rui, Beasts__Final__cow="c1", Beasts__Final__hen="h1")
        (self.place / "other").mkdir()
        (self.place / "other/twin.png").write_text("h1", encoding="utf-8")
        self.shares(self.rui, all="none", people={BIA: "gets"})
        self.shares(self.rui, id="cd" * 20, name="Beasts", folder=str(beasts), parts=["*", "!hen.png"], all="none", people={ivo: "gets"})
        self.shares(self.rui, id="ef" * 20, name="Other", folder=self.other(), parts=["*"], all="none", people={ivo: "gets"})
        self.given(beasts / "Final/cow.png", self.bia.id, HIS)  # the same file is in both
        self.given(beasts / "Final/hen.png", self.bia.id)  # and this one is only beside the other project
        self.given(self.place / "other/twin.png", HIS)
        self.assertEqual((self.asks("c1", 1), self.asks("h1", 2)), ("c1", "h1"))
        self.shares(self.rui, all="none")
        self.given(beasts / "Final/cow.png", HIS)
        self.given(beasts / "Final/hen.png")
        self.assertEqual((self.asks("c1", 3), self.asks("h1", 4)), (None, None))
        self.shares(self.rui, all="none", people={BIA: "gets"})
        self.given(beasts / "Final/cow.png", self.bia.id, HIS)
        self.press(self.rui, "team.unshare", id="cd" * 20)
        self.given(beasts / "Final/cow.png", self.bia.id)

    def test_what_is_not_signed_by_who_may(self):
        self.shares(self.bia)
        self.hears(self.rui, "Models")
        said = next(order["line"]["project"] for order in self.bia.got("send") if order["line"]["say"] == "project")
        other = json.loads(said["text"])
        other["count"], other["project"]["name"] = 9, "Changed on the way"
        for wrong in (said | {"text": json.dumps(other)}, said | {"sign": ""}, said | {"by": 99}, {"text": "{}", "by": 1, "sign": ""}, 5, None):
            self.rui.says("came", id=self.bia.id, line={"say": "project", "project": wrong})
        time.sleep(1)
        self.assertEqual(list(offered(self.rui)), ["Models"])
        self.press(self.rui, "team.share", id=PROJECT, folder="", name="By the owner", all="gets")
        self.hears(self.rui, "By the owner")
        wait_until(lambda: here(self.bia) == ["By the owner"], 15, "an owner may change it")


if __name__ == "__main__":
    unittest.main()
