"""What a host sees in the true folder of a shared project, and what the other PC hears of it. The connection program is fake_nextlink.py, which
hashes the files as the true one does. See docs/specs/team-network.md, "What is in the folder".
"""
import json
import os
import threading
import time
import unittest

from editor import wait_until
from team import HIS
from test_team_projects_host import (
    PROJECT,
    ProjectTest,
    assets,
    content,
    project,
    records,
    seen,
)

REST = 0.5
RULES = """build/
# NextEditor assets: shared by the network of the team
*.png
*.py
art/**
!art/small/
!art/small/**
# NextEditor assets end
"""
LONGEST = 0.2  # no answer of the host may take longer, as the page waits for it


class LookTest(ProjectTest):
    def pc(self, name="one", *extra, **options):
        return super().pc(name, "--team-rest", str(REST), *extra, **options)

    def starts(self, pc):
        pc.start("--team-rest", str(REST))
        wait_until(lambda: pc.page.call("team.projects")["projects"], 10, "the project is not there")

    def game(self, pc):
        return self.place / pc.name / "game"

    def write(self, pc, **files):
        """True files, with the name of their content in them."""
        for path, name in files.items():
            file = self.game(pc) / (path.replace("__", "/") + ".png")
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_text(name, encoding="utf-8")

    def shared(self, pc):
        self.game(pc).mkdir(parents=True)
        (self.game(pc) / ".gitignore").write_text(RULES, encoding="utf-8")
        self.share(pc)

    def sees_all(self, *team, seconds=15):
        """Whatever was done in the folders has been seen, and told."""
        time.sleep(2 * REST)
        for pc in team:
            wait_until(lambda pc=pc: not project(pc)["look"]["isBusy"] and not project(pc)["isBusy"], seconds, f"{pc.name} never had seen all: {project(pc)}")

    def both(self):
        """Rui and Bia have the same a.png and b.png, and are connected."""
        rui = self.owner()
        bia = self.member(rui)
        self.wire(rui, bia)
        for pc in (rui, bia):
            self.shared(pc)
        self.connect(rui, bia)
        self.write(rui, a="a1", b="b1")
        self.until(bia, {"a.png": "not-here", "b.png": "not-here"})
        self.write(bia, a="a1", b="b1")
        self.until(bia, {})
        self.sees_all(rui, bia)
        return rui, bia


class Sees(LookTest):
    def test_changed_new_and_gone(self):
        rui, bia = self.both()
        self.write(rui, a="a2", art__new="n1", art__small__no="x", build__no="x")
        (self.game(rui) / "notes.txt").write_text("x", encoding="utf-8")
        (self.game(rui) / "art/some.txt").write_text("text", encoding="utf-8")
        self.until(bia, {"a.png": "behind", "art/new.png": "not-here", "art/some.txt": "not-here"})
        version = assets(bia)["a.png"]["versions"][0]
        self.assertEqual((version["by"], version["id"], version["size"]), ("Rui", content("a2"), 2))
        self.assertAlmostEqual(version["time"], time.time(), delta=60)
        (self.game(rui) / "b.png").unlink()
        self.until(rui, {"b.png": "not-here"})
        self.sees_all(rui)
        self.assertEqual(seen(bia).get("b.png"), None)  # gone is not deleted
        self.write(rui, b="b1")
        self.until(rui, {})
        self.assertEqual(set(assets(rui)), {"a.png", "b.png", "art/new.png", "art/some.txt"})
        self.assertEqual(project(rui)["look"], {"isBusy": False, "files": 4, "refused": 0, "why": "", "problem": ""})

    def test_renamed(self):
        rui, bia = self.both()
        self.write(rui, one__c="c1", one__d="d1")
        self.write(bia, one__c="c1", one__d="d1")
        self.sees_all(rui, bia)
        self.assertEqual((seen(rui), seen(bia)), ({}, {}))
        (self.game(rui) / "a.png").rename(self.game(rui) / "art.png")
        (self.game(rui) / "one").rename(self.game(rui) / "two")
        self.until(bia, {"art.png": "renamed", "two/c.png": "renamed", "two/d.png": "renamed"})
        self.assertEqual({path: each["from"] for path, each in assets(bia).items() if each["from"]}, {"art.png": "a.png", "two/c.png": "one/c.png", "two/d.png": "one/d.png"})
        self.until(rui, {})
        self.assertEqual(len([each for each in records(rui) if each["path"] == "art.png"]), 1)

    def test_the_new_path_is_seen_first(self):
        """The two halves of a renamed file in the order that the folder gives only under load, so they are told here."""
        rui, bia = self.both()

        def tell(*files):
            rui.page.call("team.tell-files", id=PROJECT, files=list(files))

        def new(path, name, at):
            return {"path": path, "what": "seen", "id": content(name), "size": 2, "time": int(time.time()), "at": at, "isNew": True}

        def lost(path, at):
            return {"path": path, "what": "lost", "at": at}

        tell(new("two/a.png", "a1", 1000), lost("a.png", 1000 + REST / 2))
        self.until(bia, {"two/a.png": "renamed"})
        self.assertEqual(assets(bia)["two/a.png"]["from"], "a.png")
        self.until(rui, {})
        tell(new("copy.png", "b1", 2000))  # and told before the old one is lost
        self.until(bia, {"two/a.png": "renamed", "copy.png": "not-here"})
        tell(lost("b.png", 2000 + REST / 2))
        self.until(bia, {"two/a.png": "renamed", "copy.png": "renamed"})
        tell(new("three.png", "a1", 3000), lost("two/a.png", 3000 + 2 * REST))  # a copy: the old one was there for longer
        self.until(rui, {"two/a.png": "not-here"})
        self.until(bia, {"two/a.png": "renamed", "copy.png": "renamed", "three.png": "not-here"})

    def test_copied_and_then_gone(self):
        rui, bia = self.both()
        self.write(rui, copy="a1")
        self.until(bia, {"copy.png": "not-here"})
        (self.game(rui) / "a.png").unlink()
        self.until(rui, {"a.png": "not-here"})
        self.sees_all(rui)
        self.assertEqual(seen(bia), {"copy.png": "not-here"})

    def test_written_slowly(self):
        rui, bia = self.both()
        asked = len(rui.got("hash"))
        with open(self.game(rui) / "a.png", "w", encoding="utf-8") as file:
            for _ in range(8):  # each pause is shorter than the rest
                file.write("part")
                file.flush()
                time.sleep(REST / 2)
            self.assertEqual(len(rui.got("hash")), asked)
            time.sleep(4 * REST)  # nobody writes, and it is still open
            self.assertEqual(len(rui.got("hash")), asked)
        self.until(bia, {"a.png": "behind"})
        self.sees_all(rui)
        told = [each["id"] for each in records(rui) if each["path"] == "a.png"]
        self.assertEqual(told, [content("a1"), content("part" * 8)])

    def test_what_runs_is_not_told(self):
        rui, _ = self.both()
        for _ in range(2):
            (self.game(rui) / "tool.py").write_text("x", encoding="utf-8")
            self.sees_all(rui)
        look = project(rui)["look"]
        self.assertEqual((look["refused"], look["files"]), (1, 2))
        self.assertIn("tool.py: .py runs by itself", look["why"])
        (self.game(rui) / "tool.py").unlink()
        wait_until(lambda: not project(rui)["look"]["refused"], 10, "it is still refused")
        self.assertEqual(set(assets(rui)), {"a.png", "b.png"})

    def test_rules_change(self):
        rui, bia = self.both()
        self.write(rui, art__small__one="s1")
        (self.game(rui) / ".gitignore").unlink()
        wait_until(lambda: "does not say" in project(rui)["look"]["problem"], 10, "it still has the rules")
        (self.game(rui) / "a.png").unlink()
        self.sees_all(rui)
        self.assertEqual((seen(rui), seen(bia)), ({}, {}))  # without the rules nothing is said
        (self.game(rui) / ".gitignore").write_text(RULES.replace("!art/small/\n!art/small/**\n", ""), encoding="utf-8")
        self.until(bia, {"art/small/one.png": "not-here"})
        self.until(rui, {"a.png": "not-here"})


class Away(LookTest):
    def test_the_folder_is_away(self):
        rui, bia = self.both()
        away = self.game(rui).with_name("away")
        self.game(rui).rename(away)
        wait_until(lambda: project(rui)["look"]["problem"] == "The folder of the project is not there", 10, "it does not say so")
        (away / "b.png").unlink()
        time.sleep(3 * REST)
        self.assertEqual((seen(rui), seen(bia)), ({}, {}))
        away.rename(self.game(rui))
        self.write(rui, a="a2")
        self.until(bia, {"a.png": "behind"})
        self.until(rui, {"b.png": "not-here"})
        self.assertEqual(project(rui)["look"]["problem"], "")

    def test_what_changed_while_the_host_was_off(self):
        rui, bia = self.both()
        self.write(rui, c="c1", d="d1")
        self.until(bia, {"c.png": "not-here", "d.png": "not-here"})
        self.sees_all(rui)
        time.sleep(1.5)  # what it keeps is written once in a second
        rui.end()
        bia.says("is-off", id=rui.id)
        asked = len(rui.got("hash"))
        self.write(rui, a="a2")
        (self.game(rui) / "b.png").unlink()
        (self.game(rui) / "c.png").rename(self.game(rui) / "e.png")
        self.starts(rui)
        self.connect(rui, bia)
        self.until(bia, {"a.png": "behind", "c.png": "not-here", "d.png": "not-here", "e.png": "not-here"})
        self.until(rui, {"b.png": "not-here", "c.png": "not-here"})
        self.assertEqual(sorted(os.path.basename(order["path"]) for order in rui.got("hash")[asked:]), ["a.png", "e.png"])

    def test_the_program_falls_while_it_hashes(self):
        rui, bia = self.both()
        rui.tell(answers={"hash": []})
        time.sleep(0.1)
        asked = len(rui.got("hash"))
        self.write(rui, a="a2", c="c1")
        self.orders(rui, "hash", asked + 2)
        rui.tell(fall=True)
        self.orders(rui, "open", 2)
        self.board(rui, lambda board: board["link"] == "on")
        bia.says("is-off", id=rui.id)
        self.connect(rui, bia)
        self.until(bia, {"a.png": "behind", "c.png": "not-here"})

    def test_another_folder(self):
        rui, bia = self.both()
        other = self.place / "rui/other"
        other.mkdir()
        (other / ".gitignore").write_text(RULES, encoding="utf-8")
        (other / "a.png").write_text("older", encoding="utf-8")
        self.press(rui, "team.share", id=PROJECT, folder=str(other), name="Game")
        self.until(rui, {"a.png": "both", "b.png": "not-here"})
        self.write(rui, a="a3")  # in the folder of before
        self.sees_all(rui)
        self.assertEqual(assets(rui)["a.png"]["here"], content("older"))
        self.press(rui, "team.unshare", id=PROJECT)
        self.assertEqual(list(rui.folder().rglob("look.lines")), [])


class Many(LookTest):
    COUNT = int(os.environ.get("TEAM_LOOK_COUNT", "20000"))

    def watched(self, pc, work):
        """Does the work while the page asks all the time. How long it took, and the longest answer. What it got last is in self.got."""
        longest, isOver = {}, threading.Event()
        line = pc.line("window", pc.window.pid)

        def ask():
            while not isOver.is_set():
                for operation, fields in (("team.board", {}), ("team.projects", {}), ("team.assets", {"id": PROJECT})):
                    began = time.monotonic()
                    self.got[operation] = line.call(operation, **fields)
                    longest[operation] = max(longest.get(operation, 0), time.monotonic() - began)
                time.sleep(0.01)

        page = threading.Thread(target=ask)
        began = time.monotonic()
        page.start()
        try:
            work()
        finally:
            isOver.set()
            page.join()
        return time.monotonic() - began, longest

    def test_many(self):
        rui = self.owner()
        folder = self.game(rui) / "art/many"
        for i in range(self.COUNT):
            if not i % 500:
                (folder / str(i // 500)).mkdir(parents=True)
            with open(folder / str(i // 500) / f"{i}.png", "w", encoding="utf-8") as file:
                file.write(str(i))
        (self.game(rui) / ".gitignore").write_text("", encoding="utf-8")
        self.got = {}
        self.share(rui)

        def has_all(name):
            """The paths are sorted, so the first one is the last to go when all of them are renamed."""
            page, found = self.got.get("team.assets", {"count": 0}), project(rui)
            return page["count"] == self.COUNT and page["assets"][0]["path"].startswith(f"art/{name}/") and not found["isBusy"] and not found["look"]["isBusy"]

        def first():
            (self.game(rui) / ".gitignore").write_text(RULES, encoding="utf-8")
            wait_until(lambda: has_all("many"), 120, "it never had seen all")

        def renamed():
            folder.rename(folder.with_name("other"))
            wait_until(lambda: has_all("other"), 120, "it never had seen all again")

        times = {}
        def another():
            """Somebody more may have them, so each is offered again. The host says 20 thousand offers and answers meanwhile."""
            rui.tell(change={"change": "add", "key": HIS, "person": "1f01f01f01f0", "name": "Ivo", "pc": "IVO", "by": rui.id})
            wait_until(lambda: (rui.room / "got.jsonl").read_bytes().count(f'"to": ["{HIS}"]'.encode()) == self.COUNT, 120, "they never were offered to him")

        for work in (first, renamed, another):
            took, longest = self.watched(rui, work)
            times[work.__name__] = {"took": round(took, 1), **{operation: round(1000 * each) for operation, each in longest.items()}}
        print(json.dumps(times))
        told = [each for each in assets(rui).values() if each["what"] == "same"]
        self.assertEqual(len(told), self.COUNT)
        for each in times.values():
            self.assertLess(max(value for name, value in each.items() if name != "took"), 1000 * LONGEST, times)


if __name__ == "__main__":
    unittest.main()
