"""Checks the service "Our 3D of the team": what a session and the page get of a 3D script that somebody of the team lends. A folder of
the test stands for the part of the host with the network, and no PC, no card and no service is asked.

Build first (zig build), then: python scripts/test.py team_script
"""
import json
import shutil
import time

from editor import ROOT, wait_until
from fake_services import glb, meshy
from host import ON
from test_own_script import PageTest, RunTestBase

SCENE = {"to": "door.glb", "from": ["door.png"]}


class TeamTestBase(RunTestBase):
    def setUp(self):
        super().setUp()
        self.team = self.store / "team-stand-in"
        self.team.mkdir()
        self.stands = {"lends": self.team.as_posix()}

    def lends(self, **more):
        (self.team / "lends.json").write_text(json.dumps({"isLent": True, **more}), encoding="utf-8")

    def asked(self):
        file = self.team / "asked.txt"
        return [json.loads(line) for line in file.read_text(encoding="utf-8").splitlines()] if file.exists() else []

    def says(self, run, **state):
        """How the run is from now on, in one step, because the host reads it at any moment."""
        new = self.team / "state.new"
        new.write_text(json.dumps(state), encoding="utf-8")
        new.replace(self.team / run / "state.json")

    def makes(self, run, *files):
        for name in files:
            (self.team / run / name).write_bytes(glb() if name.endswith(".glb") else b"o door\n")
        self.says(run, state="made", files=files)

    def maker_of(self, job):
        return next(each["service"] for each in self.line("window").call("services.list")["jobs"] if each["id"] == job)

    def order(self):
        return [each["service"] for each in self.page.call("services.list")["order"]["model-3d"]]


class TeamScriptTest(TeamTestBase):
    """What a session gets."""

    def test_it_is_asked_once_and_its_files_come(self):
        self.lends()
        self.start(meshy=meshy)
        job = self.make()
        run = f"{job}-1"
        wait_until(self.asked, 20, "the team was not asked")
        self.says(run, progress="In the queue of STUDIO-02, 2 before it")
        wait_until(lambda: "In the queue of STUDIO-02, 2 before it" in self.state(job).get("note", ""), 20, "how far it is was not told")
        time.sleep(3)  # some more looks
        self.again()
        wait_until(lambda: "In the queue" in self.state(job).get("note", ""), 20, "it does not go on")
        self.makes(run, "1.glb", "2.obj")
        made = self.ended(job)
        self.assertEqual((made["state"], made["files"], self.maker_of(job), made["note"]), ("done", ["door.glb", "door.obj"], "Our 3D of the team", "Made by Our 3D on STUDIO-02"))
        self.assertEqual((self.folder / "door.glb").read_bytes(), glb())
        self.assertEqual(self.asked(), [{"name": run, "pictures": [["image/png", (self.folder / "door.png").stat().st_size]], "words": ""}])
        wait_until(lambda: not (self.team / run).exists(), 20, "what was asked was not given up")
        self.assertEqual(self.fakes["meshy"].asked, [])

    def test_a_host_that_ended_before_it_wrote_that_it_asked(self):
        self.lends()
        self.start()
        job = self.make()
        wait_until(self.asked, 20, "the team was not asked")
        self.agent.disconnect()
        self.end_host()
        kept = json.loads(self.jobs_file())
        for each in kept:
            each.pop("handle", None)
        (self.services / "jobs.json").write_text(json.dumps(kept), encoding="utf-8")
        self.agent = self.host()
        self.says(f"{job}-1", progress="On the card of STUDIO-02")
        wait_until(lambda: "On the card of STUDIO-02" in self.state(job).get("note", ""), 20, "it was not found again")
        self.assertEqual(len(self.asked()), 1)

    def test_after_a_restart_nobody_who_costs_money_is_asked(self):
        """The PC that lends is off at the start of the host, and the job had not begun."""
        self.start(meshy=meshy)
        self.agent.disconnect()
        self.end_host()
        kept = {"id": "j1", "kind": "model-3d", "state": "working", "count": 1, "project": self.folder.as_posix(), "to": "door.glb", "session": "", "asked": "", "service": "team-script", "files": [], "note": "", "problem": "",
                "began": int(time.time()), "ended": 0, "prompt": "", "size": "", "format": "glb", "from": ["door.png"], "made": 0}
        (self.services / "jobs.json").write_text(json.dumps([kept]), encoding="utf-8")
        self.lends(isLent=False, why="STUDIO-02, which lends its 3D script to you, is off")
        self.agent, self.page = self.host(), self.line("window")
        job = self.ended("j1")
        self.assertEqual((job["state"], self.maker_of("j1")), ("failed", "Our 3D of the team"))
        self.assertIn("no other service was asked: STUDIO-02, which lends its 3D script to you, is off", job["note"])
        self.assertEqual((self.page.call("services.asks")["asks"], self.fakes["meshy"].asked), ([], []))

    def test_at_the_limit_the_person_is_asked_for_what_costs_money(self):
        why = "One run on STUDIO-02 can take 5 minutes, and 3 of 30 are left today"
        self.lends(why=why)
        self.start(meshy=meshy)
        job = self.make()
        self.assertEqual(self.question()["service"], "meshy")
        self.assertEqual(self.fakes["meshy"].asked, [], "it was paid before the person said yes")
        self.answer("once")
        made = self.ended(job)
        self.assertEqual((made["state"], self.maker_of(job), made["note"]), ("done", "Meshy", f"{why}, so Meshy makes it"))
        self.assertEqual(self.asked(), [])

    def test_a_failure_goes_to_no_service_that_costs(self):
        self.lends()
        self.start(meshy=meshy)
        job = self.make()
        wait_until(self.asked, 20, "the team was not asked")
        self.says(f"{job}-1", state="failed", why='STUDIO-02 said: "It ended with code 3"')
        ended = self.ended(job)
        self.assertEqual(ended["state"], "failed")
        self.assertIn('no other service was asked: STUDIO-02 said: "It ended with code 3"', ended["note"])
        self.assertEqual((self.page.call("services.asks")["asks"], self.fakes["meshy"].asked), ([], []))

    def test_what_is_gone_is_not_asked_for_again(self):
        self.lends()
        self.start()
        job = self.make()
        wait_until(self.asked, 20, "the team was not asked")
        shutil.rmtree(self.team / f"{job}-1")
        self.assertIn("is gone, and it was not asked for again", self.ended(job)["note"])
        self.assertEqual(len(self.asked()), 1)

    def test_the_own_one_comes_first(self):
        self.plan()
        self.lends()
        self.named()
        self.assertEqual(self.call("generate_3d", **SCENE)["service"], "Our 3D")
        self.assertEqual(self.asked(), [])

    def test_its_place_in_an_order_that_was_saved_before(self):
        self.start()
        for saved, now in ((["meshy", "own-script", "tripo"], ["meshy", "own-script", "team-script", "tripo"]), (["own-script", "meshy", "team-script"], ["own-script", "meshy", "team-script"])):
            with self.subTest(saved=saved):
                self.page.call("services.order", kind="model-3d", services=saved)
                self.assertEqual(self.order()[:len(now)], now)

    def test_while_nobody_lends_a_session_hears_nothing_of_it(self):
        self.start()
        self.assertNotIn("team", json.dumps(self.call("services")))
        with self.assertRaises(Exception) as refused:
            self.call("generate_3d", **SCENE)
        self.assertNotIn("team", str(refused.exception))
        self.refuses("Nobody of the team lends their 3D script to you", self.call, "generate_3d", service="team-script", **SCENE)
        self.lends()
        self.assertIn({"service": "team-script", "name": "Our 3D of the team", "state": "ready"}, self.call("services")["model-3d"])

    def test_the_tools_are_the_same_for_everybody(self):
        """Each word of them is paid by each conversation, and another text makes it read everything again."""
        self.start()
        before = self.agent.call("describe")
        self.lends()
        self.assertIn("team-script", json.dumps(self.call("services")))
        self.assertEqual(json.dumps(self.agent.call("describe")), json.dumps(before))
        self.assertIn("generate_3d", json.dumps(before))


class TeamPageTest(TeamTestBase):
    """Its row in the page AI Services."""

    OPEN, SIZE, options = PageTest.OPEN, PageTest.SIZE, PageTest.SIZE

    def row(self, name):
        """The row as the page has it, which has a switch and no button for a key. Its picture is in the folder of the test results."""
        picture = ROOT / f"zig-out/tests/team-row-{name}.png"
        picture.parent.mkdir(parents=True, exist_ok=True)
        printed = self.play_remembering(*self.OPEN, "see model-3d Our 3D of the team", f"shot {picture.as_posix()}", "wait 5", "state", extra=(*ON, *self.options))
        board = next(each["aiServices"] for each in printed if "aiServices" in each)
        self.assertEqual(board["services"]["team-script"]["isOfTeam"], True)
        return next(each["state"] for each in board["order"]["model-3d"] if each["service"] == "team-script")

    def test_who_lends_is_seen(self):
        self.start()
        self.assertEqual(self.row("nobody"), "not set up")
        self.lends()
        self.assertEqual(self.row("lent"), "ready")
