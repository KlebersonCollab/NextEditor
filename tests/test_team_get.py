"""An asset of another PC comes into the folder of the project. Two true hosts, each with fake_nextlink.py, which carries the files too.
See docs/specs/team-network.md, "Downloading" and "Putting it in its place".
"""
import json
import shutil
import time
import unittest

from editor import wait_until
from team import HIS
from test_team_look import REST, RULES, LookTest
from test_team_projects_host import PROJECT, assets, content, project


class GetTest(LookTest):
    def orders_of(self, pc):
        """All that its program was asked for, in that order."""
        orders = [json.loads(line) for line in (pc.room / "got.jsonl").read_text(encoding="utf-8").splitlines()]
        return [order for order in orders if "do" in order]

    def offers(self, pc):
        return [order["file"] for order in pc.got("offer")]

    def has(self, pc, path, pcs, only=None):
        """So many others have it, or the one that is off has."""
        def now():
            line = assets(pc)[path]
            return line["pcs"], line.get("only", {}).get("pc")
        wait_until(lambda: now() == (pcs, only), 10, f"{path} of {pc.name} is not at {pcs} PCs, only {only}")


class WhoHas(GetTest):
    def test_offered_before_it_is_told(self):
        rui, bia = self.both()
        self.write(rui, a="a2")
        self.until(bia, {"a.png": "behind"})
        self.has(bia, "a.png", 1)
        orders = self.orders_of(rui)
        offer = next(i for i, order in enumerate(orders) if order.get("file") == content("a2"))
        told = next(i for i, order in enumerate(orders) if any(each["id"] == content("a2") for each in order.get("line", {}).get("records", ())))
        has = [i for i, order in enumerate(orders) if "have" in order.get("line", {})][-1]
        self.assertLess(offer, told)
        self.assertLess(told, has)
        self.assertEqual(orders[offer], {"do": "offer", "file": content("a2"), "path": (self.game(rui) / "a.png").as_posix(), "to": [bia.id]})

    def test_who_has_it(self):
        rui, bia = self.both()
        for pc in (rui, bia):
            self.has(pc, "a.png", 1)
        self.write(rui, a="a2")
        self.until(bia, {"a.png": "behind"})
        self.has(bia, "a.png", 1)
        self.has(rui, "a.png", 0)  # she has the one before
        (self.game(rui) / "a.png").unlink()
        self.has(bia, "a.png", 0)  # he made it and is there, and has it no more
        self.write(rui, a="a2")
        self.has(bia, "a.png", 1)
        before = int(time.time())
        self.part(rui, bia)
        self.has(bia, "a.png", 0, "ATELIER")
        self.assertAlmostEqual(assets(bia)["a.png"]["only"]["since"], before, delta=10)
        self.has(bia, "b.png", 0, "ATELIER")

    def test_changed_while_they_were_apart(self):
        rui, bia = self.both()
        self.part(rui, bia)
        self.write(rui, a="a2", c="c1", d="d1")
        self.write(bia, e="e1", f="f1")
        self.sees_all(rui, bia)
        self.connect(rui, bia)
        self.until(bia, {"a.png": "behind", "c.png": "not-here", "d.png": "not-here"})
        self.until(rui, {"e.png": "not-here", "f.png": "not-here"})
        for path in ("a.png", "b.png", "c.png", "d.png"):
            self.has(bia, path, 1)
        for path in ("b.png", "e.png", "f.png"):
            self.has(rui, path, 1)
        self.has(rui, "c.png", 0)

    def test_shared_later_by_one(self):
        """What he told while she did not share the project yet was lost, so it is told again."""
        rui = self.owner()
        bia = self.member(rui)
        self.wire(rui, bia)
        self.connect(rui, bia)
        self.shared(rui)
        self.write(rui, a="a1", b="b1")
        self.sees_all(rui)
        for shares in (self.shared, self.share):  # also after she left it
            shares(bia)
            self.until(bia, {"a.png": "not-here", "b.png": "not-here"})
            self.rests(rui, bia)
            for path in ("a.png", "b.png"):
                self.has(bia, path, 1)
            self.press(bia, "team.unshare", id=PROJECT)

    def test_offered_again_by_a_new_program(self):
        rui, bia = self.both()
        self.assertEqual(sorted(self.offers(rui)), sorted([content("a1"), content("b1")]))
        rui.tell(fall=True)
        self.orders(rui, "open", 2)
        self.orders(rui, "offer", 4)
        self.assertEqual(sorted(self.offers(rui)[2:]), sorted([content("a1"), content("b1")]))
        self.press(rui, "team.unshare", id=PROJECT)
        self.orders(rui, "withdraw", 2)
        self.assertEqual(sorted(order["file"] for order in rui.got("withdraw")), sorted([content("a1"), content("b1")]))


class Comes(GetTest):
    def get(self, pc, *paths):
        self.press(pc, "team.get", id=PROJECT, paths=list(paths))

    def about(self, pc):
        return project(pc)["get"]

    def ends(self, pc, seconds=15, **wanted):
        """Nothing is left, and these numbers are so."""
        def is_over():
            now = self.about(pc)
            return not now["left"] and not now["isBusy"] and all(now[name] == value for name, value in wanted.items())
        wait_until(is_over, seconds, f"{pc.name} never ended with {wanted}")

    def text(self, pc, path):
        return (self.game(pc) / path).read_text(encoding="utf-8")

    def parts(self, pc):
        return [file.name for file in (self.game(pc) / ".next-team").glob("*.part")]

    def test_one_that_is_not_here(self):
        rui, bia = self.both()
        self.write(rui, art__c="c1", d="d1")
        self.until(bia, {"art/c.png": "not-here", "d.png": "not-here"})
        self.has(bia, "art/c.png", 1)
        self.get(bia, "art/c.png")
        self.ends(bia, done=1)
        self.assertEqual(self.text(bia, "art/c.png"), "c1")
        self.until(bia, {"d.png": "not-here"})  # only what was pressed
        self.assertEqual(self.parts(bia), [])
        self.assertEqual(self.text(bia, ".next-team/.gitignore"), "*\n")
        self.sees_all(bia)  # the look finds it and says nothing new
        self.until(bia, {"d.png": "not-here"})
        self.until(rui, {})
        self.has(rui, "art/c.png", 1)
        self.assertIn(content("c1"), self.offers(bia))

    def test_what_is_no_asset_here(self):
        """The .gitignore of another one names code as an asset. All brings it to nobody whose own does not."""
        rui, bia = self.both()
        (self.game(rui) / ".gitignore").write_text(RULES.replace("*.png\n", "*.png\n*.cpp\n"), encoding="utf-8")
        (self.game(rui) / "src").mkdir()
        (self.game(rui) / "src/x.cpp").write_text("x1", encoding="utf-8")
        self.write(rui, d="d1")
        wait_until(lambda: {"src/x.cpp", "d.png"} <= set(assets(bia)), 15, "she never heard of both")
        self.has(bia, "d.png", 1)
        for paths in ([""], ["src/x.cpp"]):
            self.get(bia, *paths)
            self.ends(bia, done=1 if paths == [""] else 0)
        self.assertEqual(self.text(bia, "d.png"), "d1")
        self.assertFalse((self.game(bia) / "src").exists())
        self.assertNotIn(content("x1"), [order["file"] for order in bia.got("fetch")])

    def test_gone_before_it_was_looked_at(self):
        rui, bia = self.both()
        self.write(rui, art__c="c1", d="d1")
        self.until(bia, {"art/c.png": "not-here", "d.png": "not-here"})
        for path in ("art/c.png", "d.png"):
            self.has(bia, path, 1)
        self.get(bia, "")
        self.ends(bia, done=2)
        shutil.rmtree(self.game(bia) / "art")
        (self.game(bia) / "d.png").unlink()
        self.until(bia, {"art/c.png": "not-here", "d.png": "not-here"})
        self.sees_all(bia)
        self.assertEqual(project(bia)["look"]["files"], 2)

    def test_one_that_is_behind(self):
        rui, bia = self.both()
        self.write(rui, a="a2")
        self.until(bia, {"a.png": "behind"})
        self.has(bia, "a.png", 1)
        self.get(bia, "a.png")
        self.ends(bia, done=1)
        self.assertEqual(self.text(bia, "a.png"), "a2")
        self.assertEqual(bia.got("fetch")[0]["old"], (self.game(bia) / "a.png").as_posix())
        self.until(bia, {})
        self.sees_all(rui, bia)
        self.until(rui, {})


class Many(Comes):
    test_one_that_is_not_here = test_one_that_is_behind = None

    def silent(self, pc):
        """Its program answers no fetch from now on."""
        pc.tell(answers={"fetch": []})
        time.sleep(0.2)

    def answers(self, pc):
        """It does, also those that it got."""
        asked = pc.got("fetch")
        pc.tell(answers={"fetch": None})
        for order in asked:
            pc.tell(**order)

    def test_all_of_them_four_at_once(self):
        rui, bia = self.both()
        names = {f"art__{i}": f"c{i}" for i in range(9)}
        self.write(rui, a="a2", b="b2", twin="c1", **names)
        self.write(bia, b="b3")
        self.until(bia, {"a.png": "behind", "b.png": "both", "twin.png": "not-here"} | {f"art/{i}.png": "not-here" for i in range(9)})
        self.has(bia, "art/8.png", 1)
        self.silent(bia)
        self.get(bia, "art/")
        wait_until(lambda: len(bia.got("fetch")) == 4, 10, "never 4")
        time.sleep(1)
        self.assertEqual(len(bia.got("fetch")), 4)
        self.assertEqual(self.about(bia)["left"], 9)
        self.assertEqual(sum(line.get("get", {}).get("now") == "comes" for line in assets(bia).values()), 4)
        self.get(bia, "")
        self.answers(bia)
        self.ends(bia, 30, done=11, both=1, failed=0)
        self.assertEqual(self.about(bia)["have"], self.about(bia)["of"])
        self.assertEqual({self.text(bia, f"art/{i}.png") for i in range(9)}, {f"c{i}" for i in range(9)})
        self.assertEqual((self.text(bia, "a.png"), self.text(bia, "b.png"), self.text(bia, "twin.png")), ("a2", "b3", "c1"))
        self.until(bia, {"b.png": "both"})

    def test_stopped(self):
        rui, bia = self.both()
        self.write(rui, c="c1", d="d1")
        self.until(bia, {"c.png": "not-here", "d.png": "not-here"})
        self.has(bia, "d.png", 1)
        self.silent(bia)
        self.get(bia, "c.png", "d.png")
        self.orders(bia, "fetch", 2)
        self.press(bia, "team.stop-get", id=PROJECT, paths=["c.png"])
        self.orders(bia, "stop", 1)
        self.assertEqual(self.about(bia)["left"], 1)
        bia.tell(answers={"fetch": None})
        time.sleep(0.2)
        self.get(bia, "c.png")  # wanted again after all
        self.ends_with(bia, c="c1")
        self.press(bia, "team.stop-get", id=PROJECT, paths=[""])
        self.ends(bia)
        self.assertFalse((self.game(bia) / "d.png").exists())

    def ends_with(self, pc, **files):
        for name, text in files.items():
            wait_until(lambda name=name, text=text: (self.game(pc) / f"{name}.png").exists() and self.text(pc, f"{name}.png") == text, 15, f"{name} never was {text}: {self.about(pc)}")

    def test_no_room(self):
        rui, bia = self.both()
        self.write(rui, c="c1")
        self.until(bia, {"c.png": "not-here"})
        self.again(bia, rui, "--team-room", "1000")
        self.until(bia, {"c.png": "not-here"})  # the other one may have to tell it again
        self.get(bia, "c.png")
        self.ends(bia, done=0)
        self.assertIn("5.0 GB more", self.about(bia)["problem"])
        self.assertEqual(bia.got("fetch"), [])

    def again(self, pc, other, *extra):
        """Its host starts once more, with these, and meets the other one."""
        if pc.process.poll() is None:
            pc.end()
        self.say_off(other, pc)
        pc.start("--team-rest", str(REST), "--team-bin", str(self.place / "bin"), *extra)
        wait_until(lambda: pc.page.call("team.projects")["projects"], 10, "the project is not there")
        self.connect(pc, other)

    def say_off(self, pc, other):
        pc.says("is-off", id=other.id)
        self.has_way(pc, other, "off")


    def test_who_may_have_what_came_so_far(self):
        rui, bia = self.both()
        self.write(rui, c="c1")
        self.until(bia, {"c.png": "not-here"})
        self.has(bia, "c.png", 1)
        self.silent(bia)
        self.get(bia, "c.png")
        order = self.orders(bia, "fetch", 1)[0]
        self.assertEqual(order["to"], [rui.id])

        def to():
            return [each["to"] for each in bia.got("offer") if each["path"] == order["part"]]

        bia.tell(change={"change": "add", "key": HIS, "person": "1f01f01f01f0", "name": "Ivo", "pc": "IVO", "by": rui.id})
        wait_until(lambda: to() == [sorted([rui.id, HIS])], 10, lambda: f"it is given to {to()}")
        # The same file comes for something else too, and that one fails
        bia.says("failed", what="fetch", file=order["file"], part=str(self.place / "other.part"), why="disk-full")
        time.sleep(0.5)
        self.assertEqual((self.about(bia)["left"], self.about(bia)["failed"]), (1, 0))
        self.press(bia, "team.stop-get", id=PROJECT, paths=[""])
        self.assertEqual(self.orders(bia, "stop", 1), [{"do": "stop", "file": order["file"], "part": order["part"]}])
        self.assertEqual(to()[1:], [[]])  # nobody gets what stays of it


class Wrong(Many):
    test_all_of_them_four_at_once = test_stopped = test_no_room = test_who_may_have_what_came_so_far = None

    def asked(self, **files):
        """Rui has a2, and Bia pressed for it, and her program has not brought it yet."""
        rui, bia = self.both()
        self.write(rui, a="a2")
        self.until(bia, {"a.png": "behind"})
        self.has(bia, "a.png", 1)
        self.silent(bia)
        self.get(bia, "a.png")
        self.orders(bia, "fetch", 1)
        return rui, bia

    def test_changed_here_meanwhile(self):
        _, bia = self.asked()
        self.write(bia, a="a3")
        self.answers(bia)
        self.ends(bia, done=0, both=1)
        self.assertEqual(self.text(bia, "a.png"), "a3")
        self.until(bia, {"a.png": "both"})

    def test_open_in_a_program(self):
        _, bia = self.asked()
        with open(self.game(bia) / "a.png", "rb"):  # Python lets nobody delete it meanwhile
            self.answers(bia)
            wait_until(lambda: assets(bia)["a.png"].get("get", {}).get("now") == "open", 10, "it does not wait")
            self.assertIn("python", assets(bia)["a.png"]["get"]["why"].lower())
            self.assertEqual(self.text(bia, "a.png"), "a1")
        self.ends(bia, done=1)
        self.assertEqual(self.text(bia, "a.png"), "a2")

    def test_the_other_goes_off(self):
        rui, bia = self.asked()
        self.part(rui, bia)
        wait_until(lambda: "nobody" in assets(bia)["a.png"]["get"]["why"], 10, "it does not say so")
        bia.tell(answers={"fetch": None})
        self.connect(rui, bia)
        self.ends(bia, done=1)
        self.assertEqual(self.text(bia, "a.png"), "a2")

    def test_wrong_content(self):
        rui, bia = self.asked()
        rui.tell(answers={"hash": []})  # its host does not see the change
        time.sleep(0.2)
        self.write(rui, a="xx")
        self.answers(bia)
        wait_until(lambda: assets(bia)["a.png"]["get"]["why"] == "nobody-has-it", 10, "it does not say so")
        self.assertEqual((self.text(bia, "a.png"), self.parts(bia)), ("a1", []))

    def test_a_newer_one_meanwhile(self):
        rui, bia = self.asked()
        self.write(rui, a="a3")
        self.orders(bia, "stop", 1)
        self.orders(bia, "fetch", 2)
        self.answers(bia)
        self.ends(bia, done=1)
        self.assertEqual((self.text(bia, "a.png"), self.parts(bia)), ("a3", []))
        self.until(bia, {})

    def test_killed_at_each_step(self):
        rui, bia = self.both()
        kept = self.place / "bin"
        for i, step in enumerate(("whole", "held", "second name", "bin", "put", "took")):
            with self.subTest(step):
                mine, new = f"mine{i}", f"new{i}"
                self.write(bia, a=mine)
                self.until(rui, {"a.png": "behind"})
                self.write(rui, a=mine)
                self.until(rui, {})
                self.write(rui, a=new)
                self.until(bia, {"a.png": "behind"})
                self.again(bia, rui, "--team-dies", step)
                self.has(bia, "a.png", 1)
                self.get(bia, "a.png")
                bia.process.wait(20)
                self.assertIn(self.text(bia, "a.png"), (mine, new))
                self.again(bia, rui)
                self.until(bia, {})
                self.sees_all(rui, bia)
                self.assertEqual(self.text(bia, "a.png"), new)
                self.assertEqual([file.name for file in self.game(bia).glob("*(mine*")], [])
                self.assertEqual({file.read_text(encoding="utf-8") for file in kept.iterdir()}, {mine})
                self.assertEqual(self.parts(bia), [])
                self.assertEqual(list(assets(bia)), ["a.png", "b.png"])
                self.until(rui, {})
                for file in kept.iterdir():
                    file.unlink()


if __name__ == "__main__":
    unittest.main()
