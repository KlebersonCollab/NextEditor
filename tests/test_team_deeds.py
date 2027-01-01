"""What a person does to an asset with a button of its line: delete, keep, rename, and the choice when two changed it. Two true hosts, each with
fake_nextlink.py. No file goes to the true Recycle Bin. See docs/specs/team-network.md, "Two persons at the same file" and "Delete and rename".
"""
import time
import unittest

from editor import wait_until
import nexteditor
import test_team_get
from test_team_projects_host import PROJECT, assets, content


class DeedsTest(test_team_get.Many):
    test_all_of_them_four_at_once = test_stopped = test_no_room = None

    def pc(self, name="one", *extra, **options):
        return super().pc(name, "--team-bin", str(self.place / "bin"), *extra, **options)

    def binned(self):
        """What is in the bin of the check, by its name."""
        return {file.name: file.read_text(encoding="utf-8") for file in (self.place / "bin").glob("*")}

    def files(self, pc, *paths, take=None):
        """What the lines of these show now, as the page gives it back."""
        lines = assets(pc)
        files = [{"path": path, "here": lines[path]["here"], "versions": [each["id"] for each in lines[path]["versions"]], "from": lines[path]["from"]} for path in paths]
        return [{**file, "take": content(take)} if take else file for file in files]

    def does(self, pc, deed, files):
        return self.press(pc, f"team.{deed}", id=PROJECT, files=files)["changed"]

    def differ(self, rui, bia, **files):
        """Both changed these without knowing of each other: his is called rui-, hers bia-."""
        self.part(rui, bia)
        for pc in (rui, bia):
            self.write(pc, **{path: f"{pc.name}-{name}" for path, name in files.items()})
        self.sees_all(rui, bia)
        self.connect(rui, bia)
        paths = {path.replace("__", "/") + ".png": "both" for path in files}
        for pc in (rui, bia):
            self.until(pc, paths)

    def deleted(self, rui, bia, path="b.png"):
        """He deleted it, and she has it."""
        (self.game(rui) / path).unlink()
        self.until(rui, {path: "not-here"})
        self.assertEqual(self.does(rui, "delete", self.files(rui, path)), [])
        self.until(rui, {})
        self.until(bia, {path: "deleted"})


class WithoutAFile(DeedsTest):
    def test_mine_counts(self):
        rui, bia = self.both()
        self.differ(rui, bia, a="2")
        before = assets(bia)["a.png"]["versions"]
        with open(self.game(bia) / "a.png", "rb"):  # no program that has it open stops what touches no file
            self.assertEqual(self.does(bia, "mine-counts", self.files(bia, "a.png")), [])
            self.ends(bia, 3, done=1, failed=0)
        self.until(bia, {})
        self.until(rui, {"a.png": "behind"})
        mine = next(each for each in before if each["by"] == "Bia")
        self.assertEqual(assets(rui)["a.png"]["versions"], [mine])
        self.assertEqual((self.text(rui, "a.png"), self.text(bia, "a.png")), ("rui-2", "bia-2"))
        self.has(rui, "a.png", 1)
        self.get(rui, "a.png")
        self.ends(rui, done=1)
        self.assertEqual((self.text(rui, "a.png"), self.binned()), ("bia-2", {"a (mine).png": "rui-2"}))

    def test_deleted_and_kept(self):
        rui, bia = self.both()
        self.deleted(rui, bia)
        self.assertEqual(assets(bia)["b.png"]["versions"][0]["by"], "Rui")
        self.assertEqual(self.does(bia, "keep", self.files(bia, "b.png")), [])
        self.until(bia, {})
        self.until(rui, {"b.png": "not-here"})
        version = assets(rui)["b.png"]["versions"][0]
        self.assertEqual((version["by"], version["id"], version["size"]), ("Bia", content("b1"), 2))
        self.assertAlmostEqual(version["time"], time.time(), delta=60)
        self.sees_all(rui, bia)
        self.until(bia, {})
        self.assertEqual(self.text(bia, "b.png"), "b1")

    def test_a_deletion_that_is_behind(self):
        """She deletes the version that she saw, and not only the one that she had."""
        rui, bia = self.both()
        self.write(rui, a="a2")
        self.until(bia, {"a.png": "behind"})
        (self.game(bia) / "a.png").unlink()
        self.until(bia, {"a.png": "not-here"})
        self.assertEqual(self.does(bia, "delete", self.files(bia, "a.png")), [])
        self.until(bia, {})
        self.until(rui, {"a.png": "deleted"})

    def test_changed_since_it_was_shown(self):
        rui, bia = self.both()
        self.differ(rui, bia, a="2", b="2", c="2")
        files = self.files(bia, "a.png", "b.png", "c.png")
        self.write(rui, a="rui-3")
        self.write(bia, b="bia-3")
        for pc in (rui, bia):
            wait_until(lambda pc=pc: assets(pc)["a.png"]["versions"][0]["id"] == content("rui-3") and content("bia-3") in [each["id"] for each in assets(pc)["b.png"]["versions"]], 10, "the changes were not told")
        unknown = {**files[0], "path": "never.png"}
        self.assertEqual(self.does(bia, "mine-counts", [*files, unknown]), [{"path": path, "why": why} for path, why in (("a.png", "it changed meanwhile"), ("b.png", "it changed meanwhile"), ("never.png", "nobody knows it"))])
        self.ends(bia, done=1, failed=0)
        self.until(bia, {"a.png": "both", "b.png": "both"})
        self.assertEqual([each["why"] for each in self.does(bia, "keep", self.files(bia, "a.png"))], ["it changed meanwhile"])  # it is not deleted
        with self.assertRaises(nexteditor.EditorError):
            self.does(bia, "keep", [{"path": "a.png"}])


if __name__ == "__main__":
    unittest.main()
