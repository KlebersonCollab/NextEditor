"""A 3D model that a PC of the team makes for another one: two true hosts on this computer, each with fake_nextlink.py, whose wires lead to the
other. The small program of test_own_script.py stands for the 3D script of Rui. See docs/specs/team-network.md, "Hardware of others".
"""
from concurrent.futures import ThreadPoolExecutor
import json

from editor import wait_until
from fake_services import glb, png
from team import Pc
from test_team_lend import LIMIT, WORDS, LendTest, digest


class BorrowTest(LendTest):
    def setUp(self):
        super().setUp()
        self.project = self.place / "project"
        self.project.mkdir()
        for name, shade in (("door.png", 7), ("side.png", 9)):
            (self.project / name).write_bytes(png(shade))

    def both(self, **script):
        """Rui lends to Bia, and both are on."""
        self.one = Pc(self, "one")
        self.name_script(self.one, **script)
        self.begin(self.one)
        self.make(self.one)
        self.his = self.key_of(self.one, "Rui")
        self.two = Pc(self, "two")
        services = self.two.store / "host/services"
        services.mkdir(parents=True)
        (services / "stand-ins.json").write_text("{}", encoding="utf-8")
        (self.two.store / "assistant.json").write_text(json.dumps({"trusted": [self.project.as_posix()]}), encoding="utf-8")
        self.begin(self.two)
        self.enter(self.two)
        self.two.tell(change={"change": "make", "key": self.his, "person": "rui", "name": "Rui", "pc": "STUDIO-01"})
        self.two.tell(change={"change": "add", "key": "me", "person": "bia", "name": "Bia", "pc": "STUDIO-02"})
        self.board(self.two, lambda board: len(board["people"]) == 2)
        self.hers = self.key_of(self.two, "Bia")
        self.one.tell(change={"change": "add", "key": self.hers, "person": "bia", "name": "Bia", "pc": "STUDIO-02"})
        self.board(self.one, lambda board: len(board["people"]) == 2)
        for pc, other, key in ((self.one, self.two, self.hers), (self.two, self.one, self.his)):
            (pc.room / "wires.json").write_text(json.dumps({key: str(other.room)}), encoding="utf-8")
        self.meet()
        self.press(self.one, "team.lend", person="bia", **LIMIT)
        self.lent()

    def begin(self, pc, *extra):
        pc.start("--team-input", str(self.input), *extra)

    def key_of(self, pc, person):
        """The id that its stand-in made for it."""
        def key():
            file = pc.room / "list.json"
            return next((each["pcs"][0]["id"] for each in json.loads(file.read_text(encoding="utf-8"))["persons"] if each["name"] == person), None) if file.exists() else None
        return wait_until(key, 10, f"{person} is not in the list")

    def meet(self):
        self.one.says("is-on", id=self.hers, way="direct", address=None)
        self.two.says("is-on", id=self.his, way="direct", address=None)

    def falls(self, pc):
        """Its host is gone, and the other PC sees that."""
        pc.end()
        other, key = (self.two, self.his) if pc is self.one else (self.one, self.hers)
        other.says("is-off", id=key, why="closed")
        self.settled(other)

    def back(self, pc, *extra):
        self.begin(pc, *extra)
        self.board(pc, lambda board: len(board["people"]) == 2)
        self.meet()
        self.lent()

    def lending(self):
        return self.two.page.call("team.lending")

    def lent(self):
        return wait_until(lambda: next((each for each in self.lending()["others"] if each["isOn"]), None), 20, "nothing is lent to her")

    # ─── A session of Bia ───────────────────────────────────────────────

    def session(self):
        line = self.two.line()
        line.folder = self.project
        return line

    def asks(self, to="door.glb", **more):
        """In the background. Gives what the session is told."""
        pool = ThreadPoolExecutor(1)
        self.addCleanup(pool.shutdown)
        return pool.submit(self.session().call, "generate_3d", to=to, **({"from": ["door.png"]} if not more else more))

    def job(self, to="door.glb"):
        """The newest job of the project."""
        jobs = self.session().call("job")["jobs"]
        return max(jobs, key=lambda each: int(each["job"][1:])) if jobs else None

    def ended(self):
        return wait_until(lambda: (now := self.job()) and now["state"] in ("done", "failed") and now, 60, lambda: f"it did not end: {self.job()}")

    def keeps_nothing(self):
        """No picture, model or request is left in the folder of the network, on either side."""
        def left():
            files = [each.as_posix() for pc in (self.one, self.two) for name in ("asked", "lent") for each in (pc.network() / name).glob("*")]
            kept = json.loads((self.two.network() / "asked.json").read_text(encoding="utf-8"))
            return files + kept["open"] + kept["overs"] + self.has_run(self.one)
        wait_until(lambda: not left(), 30, lambda: f"left: {left()}")


class Makes(BorrowTest):
    def test_by_pictures(self):
        self.both()
        made = self.asks(**{"from": ["door.png", "side.png"]}).result(60)
        self.assertEqual((made["state"], made["files"], made["service"], made["note"]), ("done", ["door.glb"], "Our 3D of the team", "Made by Our 3D on STUDIO-01"))
        self.assertEqual((self.project / "door.glb").read_bytes(), glb())
        self.assertEqual(len(self.made()), 1)
        # Only the other one may have each of them.
        self.assertEqual([(each["file"], each["to"]) for each in self.two.got("offer") if "asked" in each["path"]], [(digest(png(7)), [self.his]), (digest(png(9)), [self.his])])
        self.assertEqual([(each["file"], each["to"], each["from"]) for each in self.two.got("fetch")], [(digest(glb()), [], [self.his])])
        self.keeps_nothing()

    def test_by_words(self):
        self.both(arguments=["make.py", "--words", "{words-file}", "--out", "{out}"], number=None)
        made = self.asks(prompt=WORDS).result(60)
        self.assertEqual((made["state"], made["files"], made["note"]), ("done", ["door.glb"], "Made by Our 3D on STUDIO-01"))
        self.assertEqual((self.tools / "words.seen").read_text(encoding="utf-8"), WORDS)
        self.keeps_nothing()
        self.assertNotIn(WORDS, (self.two.network() / "asked.json").read_text(encoding="utf-8"))


class Falls(BorrowTest):
    STEPS = ("borrow-asked", "borrow-hashed", "borrow-said", "borrow-fetched", "borrow-made", "borrow-over")

    def test_her_host_falls_at_each_step(self):
        """It is made once for each, and she gets it."""
        self.both()
        for at, step in enumerate(self.STEPS, 1):
            with self.subTest(step):
                self.falls(self.two)
                self.back(self.two, "--team-dies", step)
                self.asks(to=f"door-{at}.glb", **{"from": ["door.png"]})
                wait_until(lambda: self.two.process.poll() == 9, 30, f"it did not fall at {step}")
                self.falls(self.two)
                self.back(self.two)
                self.assertEqual(self.ended()["state"], "done")
                self.assertEqual((self.project / f"door-{at}.glb").read_bytes(), glb())
                self.assertEqual(len(self.made()), at)
        self.keeps_nothing()


class Page(BorrowTest):
    def test_what_others_lend_and_how_she_ends_it(self):
        self.both()
        other = self.lent()
        self.assertEqual({name: other[name] for name in ("id", "pc", "person", "name", "takes", "most", "day", "week")}, {"id": self.his, "pc": "STUDIO-01", "person": "rui", "name": "Rui", "takes": [1, 2], "most": 5, "day": [0, 30], "week": [0, 60]})
        self.plan(waits=True)
        self.asks()
        asked = wait_until(lambda: next((each for each in self.lending()["asked"] if each["progress"].startswith("On the card of STUDIO-01")), None), 30, "it did not begin")
        wait_until(self.made, 20, "the script did not begin")
        with self.assertRaisesRegex(Exception, "Only the person"):
            self.two.page.call("team.lend-cancel", press="0" * 32, id=asked["id"])
        self.press(self.two, "team.lend-cancel", id=asked["id"])
        job = self.ended()
        self.assertEqual(job["state"], "failed")
        self.assertIn("You ended it", job["note"])
        self.keeps_nothing()
        lines = self.two.page.call("team.lend-uses", pc=self.his)
        self.assertEqual(([(each["person"], each["name"], each["pc"]) for each in lines["lines"]], lines["sums"]), ([("bia", "Bia", "STUDIO-02")], []))
