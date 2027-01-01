"""An asset of another PC comes into the folder of the project. Two true hosts, each with fake_nextlink.py, which carries the files too.
See docs/specs/team-network.md, "Downloading" and "Putting it in its place".
"""
import json
import time
import unittest

from editor import wait_until
from test_team_look import LookTest
from test_team_projects_host import PROJECT, assets, content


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
        self.assertEqual(orders[offer], {"do": "offer", "file": content("a2"), "path": (self.game(rui) / "a.png").as_posix()})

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


if __name__ == "__main__":
    unittest.main()
