"""The network of a team with the true nextlink, nextdoor and iroh-relay, all on 127.0.0.1. Each computer is a host with a store of its
own. Skipped without those programs; TEAM_NET=1 makes that an error. See docs/specs/team-network.md.

    NEXTLINK=<nextlink.exe> NEXTDOOR=<nextdoor.exe> IROH_RELAY=<iroh-relay.exe> python scripts/test.py team_net
"""
import json
import os
from pathlib import Path
import signal
import unittest
from unittest import mock

from editor import PROGRAM, wait_until
from fake_services import glb, png
from team import Door, Pc, Relay, TeamTest, missing, programs, unsealed
from test_ceiling import is_running
from test_team_borrow import BorrowTest
from test_team_lend import LIMIT, digest
from test_team_projects_host import PROJECT, ProjectTest, assets, content, project, seen

ON = ("direct", "relay")


def setUpModule():
    if why := missing():
        if os.environ.get("TEAM_NET") == "1":
            raise RuntimeError(f"TEAM_NET=1, and there is {why}")
        raise unittest.SkipTest(why)


class NetPc(Pc):
    """A computer with the true nextlink. Its relay is on this computer, and not where its server is."""

    def __init__(self, test, name):
        super().__init__(test, name, programs()["NEXTLINK"])

    def start(self, *extra, on=True):
        return super().start("--team-relay", self.test.relay.url, *extra, on=on)

    def status(self):
        return self.page.call("status")["team"]

    def me(self):
        return next(pc["id"] for person in self.board()["people"] for pc in person["pcs"] if pc["isMe"])


def pcs(board):
    """The computers on a page by their ids, with the name of their person."""
    return {pc["id"]: {**pc, "name": person["name"]} for person in board["people"] for pc in person["pcs"]}


def are_on(board, count):
    """So many computers are in the team, and this one is connected with all the others."""
    return len(pcs(board)) == count and all(pc["isMe"] or pc["way"] in ON for pc in pcs(board).values())


class NetTest(TeamTest):
    def setUp(self):
        super().setUp()
        self.door = Door(self)
        self.relay = Relay(self, self.door)

    def pc(self, name="one", *extra, **options):
        return NetPc(self, name).start(*extra, **options)

    def owner(self, name="Rui"):
        pc = self.pc(name.lower())
        self.make(pc, name=name, password=self.door.password, server=self.door.address)
        self.board(pc, lambda board: board["state"] == "member" and board["link"] == "on")
        return pc

    def new_code(self, pc):
        """A new code, as the person would give it to somebody."""
        self.press(pc, "team.new-code")
        return unsealed(self.press(pc, "team.code")["sealed"])

    def knock(self, pc, code, name, at):
        """Somebody types the code. Gives the knock as the owner `at` sees it, after both sides showed the same number."""
        self.enter(pc, name=name, code=code)
        number = self.board(pc, lambda board: board["waits"])["waits"]["number"]
        knocks = self.board(at, lambda board: any(each["number"] == number for each in board["knocks"]))["knocks"]
        return next(each for each in knocks if each["number"] == number)

    def let_in(self, at, name, code, folder=None, **fields):
        """A new computer that the owner `at` says yes to."""
        pc = self.pc(folder or name.lower())
        self.press(at, "team.answer", knock=self.knock(pc, code, name, at)["knock"], yes=True, **fields)
        return pc

    def all_on(self, *team, seconds=20):
        """Each of these computers is connected with all the others, and there are no more of them."""
        for pc in team:
            self.board(pc, lambda board: are_on(board, len(team)), seconds)

    def team(self, *names, second=()):
        """Computers of these people, all connected. The first one owns the network."""
        first = self.owner(names[0])
        code = self.new_code(first)
        team = [first, *(self.let_in(first, name, code) for name in names[1:])]
        for name in second:
            self.press(first, "team.second", person=self.person(first, name), isSecond=True)
        self.all_on(*team)
        return team

    def person(self, pc, name):
        return next(each["person"] for each in pc.board()["people"] if each["name"] == name)

    def remove(self, at, name):
        self.press(at, "team.remove", person=self.person(at, name))

    def is_out(self, pc):
        """Its computer was taken out and has nothing of the network any more. The page says by whom only when the list came before
        the word of the door, and that is chance."""
        note = self.board(pc, lambda board: board["state"] == "none", 30)["note"]
        self.assertEqual(note["why"], "taken-out")
        wait_until(lambda: not list(pc.folder().rglob("key.dat")), 5, "its key is still there")
        self.assertIsNone(pc.network())

    def fetches(self, pc, number, line, *givers):
        """Its program, which is through_nextlink.py, asks these for the file. Gives the word that it ended with, and what came."""
        part = self.place / f"{number}.part"
        pc.tell(do="fetch", file=line["id"], size=line["size"], part=part.as_posix(), to=[], **{"from": [giver.me() for giver in givers]})

        def end():
            said = [json.loads(each) for each in (pc.room / "said.jsonl").read_text(encoding="utf-8").splitlines()]
            return next((each.get("why", each["is"]) for each in said if each.get("part") == part.as_posix() and each["is"] in ("whole", "failed")), None)
        wait_until(end, 45, "nothing came and nothing failed")
        return end(), part.read_bytes() if end() == "whole" else None


class Enters(NetTest):
    def test_from_nothing_to_connected(self):
        rui = self.owner()
        code = self.new_code(rui)
        self.assertEqual(code.split("/")[0], self.door.address)
        bia = self.pc("bia")
        knock = self.knock(bia, code, "Bia", rui)
        self.assertEqual(knock["name"], "Bia")
        self.assertRegex(knock["number"], r"^\d{3} \d{3}$")
        waits = bia.board()
        self.assertEqual((waits["state"], waits["waits"]["inviter"], waits["people"]), ("knocking", "Rui", []))
        self.press(rui, "team.answer", knock=knock["knock"], yes=True)
        self.all_on(rui, bia)
        self.assertEqual([(each["name"], each["role"]) for each in bia.board()["people"]], [("Bia", "member"), ("Rui", "owner")])
        self.assertEqual(rui.board()["knocks"], [])
        self.assertEqual((rui.status()["on"], bia.status()["on"]), (1, 1))

    def test_no_and_another_pc_of_somebody(self):
        rui = self.owner()
        code = self.new_code(rui)
        bia = self.pc("bia")
        self.press(rui, "team.answer", knock=self.knock(bia, code, "Bia", rui)["knock"], yes=False)
        note = self.board(bia, lambda board: board["state"] == "none")["note"]
        self.assertEqual((note["why"], note["by"]), ("no", "Rui"))
        self.assertFalse(list(bia.folder().rglob("key.dat")))
        self.assertEqual(len(rui.board()["people"]), 1)
        studio = self.let_in(rui, "Rui", code, folder="studio", person=self.person(rui, "Rui"))
        self.all_on(rui, studio)
        for pc in (rui, studio):
            self.assertEqual([(each["name"], each["role"], len(each["pcs"])) for each in pc.board()["people"]], [("Rui", "owner", 2)])

    def test_the_answer_comes_later(self):
        rui, bia = self.owner(), self.pc("bia")
        knock = self.knock(bia, self.new_code(rui), "Bia", rui)
        bia.end()
        self.press(rui, "team.answer", knock=knock["knock"], yes=True)
        self.board(rui, lambda board: len(board["people"]) == 2)
        bia.start()
        self.all_on(rui, bia)


class Owners(NetTest):
    def test_second_owner_answers(self):
        rui, bia = self.team("Rui", "Bia", second=["Bia"])
        code = self.new_code(rui)
        self.board(bia, lambda board: board["code"])
        self.assertEqual(unsealed(self.press(bia, "team.code")["sealed"]), code)
        rui.end()
        ivo = self.let_in(bia, "Ivo", code)
        self.board(ivo, lambda board: any(pc["name"] == "Bia" and pc["way"] in ON for pc in pcs(board).values()))
        rui.start()
        self.all_on(rui, bia, ivo)

    def test_a_code_stopped_while_its_owner_was_off(self):
        rui, bia = self.team("Rui", "Bia", second=["Bia"])
        self.board(bia, lambda board: board["code"])
        rui.end()
        self.press(bia, "team.no-code")
        rui.start()
        self.all_on(rui, bia)
        for pc in (rui, bia, rui):  # she hears the letters from him again, before the door answers
            self.board(pc, lambda board: not board["code"])
        self.refused("There is no code now", self.press, rui, "team.code")
        self.new_code(rui)
        self.board(bia, lambda board: board["code"])

    def test_take_over(self):
        rui, bia, ivo = self.team("Rui", "Bia", "Ivo", second=["Bia"])
        self.board(bia, lambda board: board["can"]["takeOver"])
        self.press(bia, "team.take-over")
        self.is_out(rui)
        self.all_on(bia, ivo)
        self.assertEqual(bia.board()["role"], "owner")
        self.assertEqual({each["name"]: each["role"] for each in ivo.board()["people"]}, {"Bia": "owner", "Ivo": "member"})


class Leaves(NetTest):
    def test_taken_out_while_on(self):
        rui, bia, ivo, eva = self.team("Rui", "Bia", "Ivo", "Eva")
        self.folder.mkdir(parents=True, exist_ok=True)
        work = self.folder / "work.txt"
        work.write_text("of the project", encoding="utf-8")
        self.remove(rui, "Ivo")
        self.is_out(ivo)
        self.all_on(rui, bia, eva)
        wait_until(lambda: not ivo.status()["process"], 10, "it still has a connection program")
        self.assertEqual(work.read_text(encoding="utf-8"), "of the project")

    def test_taken_out_while_off(self):
        rui, bia, ivo = self.team("Rui", "Bia", "Ivo")
        ivo.end()
        self.remove(rui, "Ivo")
        self.all_on(rui, bia)
        ivo.start()
        self.is_out(ivo)
        self.all_on(rui, bia)

    def test_another_was_off(self):
        rui, bia, ivo, eva = self.team("Rui", "Bia", "Ivo", "Eva")
        bia.end()
        self.remove(rui, "Eva")
        self.board(ivo, lambda board: len(board["people"]) == 3)
        for pc in (rui, ivo):
            pc.end()
        # Nobody else is there, so what it knows now is from the door.
        bia.start()
        self.assertEqual({pc["name"] for pc in pcs(self.board(bia, lambda board: len(board["people"]) == 3)).values()}, {"Rui", "Bia", "Ivo"})
        bia.end()
        rui.start()
        self.board(rui, lambda board: board["can"]["remove"])
        self.remove(rui, "Ivo")
        self.board(rui, lambda board: len(board["people"]) == 2)
        rui.end()
        self.door.end()
        # Without the door these two cannot know it, and go on as before.
        bia.start(), ivo.start()
        for pc, other in ((bia, "Ivo"), (ivo, "Bia")):
            self.board(pc, lambda board, other=other: any(each["name"] == other and each["way"] in ON for each in pcs(board).values()))
        self.door.start()
        self.is_out(ivo)
        self.board(bia, lambda board: {each["name"] for each in board["people"]} == {"Bia", "Rui"}, 35)

    def test_comes_back_with_a_new_key(self):
        rui, bia = self.team("Rui", "Bia")
        before = bia.me()
        self.remove(rui, "Bia")
        self.is_out(bia)
        self.board(rui, lambda board: len(board["people"]) == 1 and not board["code"])
        code = self.new_code(rui)
        self.press(rui, "team.answer", knock=self.knock(bia, code, "Bia", rui)["knock"], yes=True)
        self.all_on(rui, bia)
        self.assertNotEqual(bia.me(), before)
        self.assertNotIn(before, pcs(rui.board()))


class Falls(NetTest):
    def test_the_door_is_off(self):
        rui, bia = self.team("Rui", "Bia")
        self.door.end()
        self.board(rui, lambda board: board["door"] is False, 40)
        self.refused("The server does not answer", self.press, rui, "team.new-code")
        self.all_on(rui, bia)
        self.door.start()
        self.board(rui, lambda board: board["door"], 40)
        self.new_code(rui)
        self.all_on(rui, bia)

    def test_nextlink_is_killed(self):
        team = rui, bia, _ = self.team("Rui", "Bia", "Ivo")
        before = bia.status()["process"]
        os.kill(before, signal.SIGTERM)
        self.board(bia, lambda _: bia.status()["process"] not in (0, before))
        self.all_on(*team, seconds=30)

    def test_the_host_is_killed(self):
        rui, bia = self.team("Rui", "Bia")
        me, link = bia.me(), bia.status()["process"]
        self.assertTrue(is_running(link))
        bia.end()
        wait_until(lambda: not is_running(link), 5, "nextlink outlived its host")
        bia.start()
        self.all_on(rui, bia, seconds=30)
        self.assertEqual(bia.me(), me)


class Shared(NetTest, ProjectTest):
    """The records of a project between true hosts, signed and checked by the true nextlink."""

    def sharing(self, *names):
        """Computers of these people that share a project. The first one has a.png and b.png, and the others got them."""
        team = first, *others = self.team(*names)
        for pc in team:
            self.share(pc)
        self.files(first, a="a1", b="b1")
        for pc in others:
            self.until(pc, {"a.png": "not-here", "b.png": "not-here"})
            self.files(pc, a="a1", b="b1")
            self.until(pc, {})
        self.rests(*team)
        return team

    def test_behind(self):
        rui, bia = self.sharing("Rui", "Bia")
        self.files(rui, a="a2")
        self.until(bia, {"a.png": "behind"})
        self.assertEqual([(each["by"], each["id"]) for each in assets(bia)["a.png"]["versions"]], [("Rui", content("a2"))])
        self.files(bia, a="a2", b="")
        self.until(rui, {"b.png": "deleted"})
        self.until(bia, {})
        self.assertEqual([project(pc)["refused"] for pc in (rui, bia)], [0, 0])

    def test_both_changed(self):
        rui, bia = self.sharing("Rui", "Bia")
        rui.end()
        self.files(bia, a="a-of-bia", c="c1")
        self.rests(bia)
        bia.end()
        rui.start()
        wait_until(lambda: rui.page.call("team.projects")["projects"], 20, "the project is not there")
        self.files(rui, a="a-of-rui", b="b2")
        self.rests(rui)
        self.assertEqual(seen(rui), {})
        bia.start()
        self.all_on(rui, bia)
        self.until(rui, {"a.png": "both", "c.png": "not-here"})
        self.until(bia, {"a.png": "both", "b.png": "behind"})
        for pc in (rui, bia):
            self.assertEqual({(each["by"], each["id"]) for each in assets(pc)["a.png"]["versions"]}, {("Rui", content("a-of-rui")), ("Bia", content("a-of-bia"))})

    def test_who_was_taken_out(self):
        rui, bia, ivo = self.sharing("Rui", "Bia", "Ivo")
        self.files(bia, a="a2", c="c1")
        for pc in (rui, ivo):
            self.until(pc, {"a.png": "behind", "c.png": "not-here"})
        self.remove(rui, "Bia")
        self.is_out(bia)
        self.all_on(rui, ivo)
        for pc in (rui, ivo):
            wait_until(lambda pc=pc: "Bia" not in self.makers(pc), 15, f"{pc.name} still has what she signed")
        # Who comes later never knew her, and has all the same
        eva = self.let_in(rui, "Eva", self.new_code(rui))
        self.all_on(rui, ivo, eva)
        self.share(eva)
        self.until(eva, dict.fromkeys(("a.png", "b.png", "c.png"), "not-here"))
        self.assertEqual(assets(eva)["a.png"]["versions"][0]["id"], content("a2"))
        self.rests(rui, ivo, eva)
        self.assertEqual(project(eva)["refused"], 0, project(eva)["why"])

    def test_who_was_off_has_what_she_left(self):
        rui, bia, ivo = self.sharing("Rui", "Bia", "Ivo")
        rui.end()
        self.files(bia, c="c1")
        self.until(ivo, {"c.png": "not-here"})
        self.rests(ivo)
        for pc in (bia, ivo):  # so that he cannot get it from her before he takes her out
            pc.end()
        rui.start()
        self.board(rui, lambda board: len(board["people"]) == 3)
        self.remove(rui, "Bia")
        ivo.start()
        self.all_on(rui, ivo)
        self.until(rui, {"c.png": "not-here"})
        self.assertEqual(assets(rui)["c.png"]["versions"][0]["by"], "Ivo")
        for pc in (rui, ivo):
            wait_until(lambda pc=pc: "Bia" not in self.makers(pc), 15, f"{pc.name} still has what she signed")
        self.rests(rui, ivo)

    def makers(self, pc):
        return {version["by"] for each in assets(pc).values() for version in each["versions"]}


class Rights(NetTest, ProjectTest):
    """Who knows the id of a file and may not have it. Bia is at her program herself, so it asks for what her host would not."""

    def pc(self, name="one", *extra, **options):
        pc = NetPc(self, name)
        if name == "bia":
            pc.link = Path(__file__).with_name("through_nextlink.py")
        return pc.start("--team-rest", "0.5", *extra, **options)

    def test_the_right_is_taken_away(self):
        rui, bia, eva = self.team("Rui", "Bia", "Eva")
        for pc in (rui, bia, eva):
            self.share(pc)
            (self.place / pc.name / "game/.gitignore").write_text("# NextEditor assets: shared by the network of the team\n*.png\n# NextEditor assets end\n", encoding="utf-8")
        his = {name: os.urandom(3_000_000) for name in ("cow.png", "hen.png")}
        for name, data in his.items():
            (self.place / "rui/game" / name).write_bytes(data)
        for pc in (bia, eva):
            self.until(pc, dict.fromkeys(his, "not-here"))
            wait_until(lambda pc=pc: [each["pcs"] for each in assets(pc).values()] == [1, 1], 20, f"{pc.name} does not know that he has them")
        known = {name: each["versions"][0] for name, each in assets(bia).items()}
        self.assertEqual(self.fetches(bia, 1, known["cow.png"], rui), ("whole", his["cow.png"]))

        rights = {self.person(rui, "Eva"): "gets"}
        self.press(rui, "team.share", id=PROJECT, folder="", name="Game", all="none", people=rights)
        wait_until(lambda: bia.page.call("team.projects")["projects"] == [], 20, "she has the project still")
        self.press(eva, "team.get", id=PROJECT, paths=["hen.png"])
        wait_until(lambda: project(eva)["get"]["done"] == 1, 30, lambda: f"it never came to Eva: {project(eva)}")
        self.assertEqual((self.place / "eva/game/hen.png").read_bytes(), his["hen.png"])
        wait_until(lambda: assets(rui)["hen.png"]["pcs"] == 1, 20, "she does not say that she has it")  # so she offers it too
        for number, name in ((2, "hen.png"), (3, "cow.png")):
            self.assertEqual(self.fetches(bia, number, known[name], rui, eva), ("nobody-has-it", None))

        self.press(rui, "team.share", id=PROJECT, folder="", name="Game", all="none", people=rights | {self.person(rui, "Bia"): "gets"})
        wait_until(lambda: bia.page.call("team.projects")["offered"], 20, "she does not hear of it again")
        self.assertEqual(self.fetches(bia, 4, known["hen.png"], rui), ("whole", his["hen.png"]))


class Lent(NetTest, BorrowTest):
    """Rui makes a model for Bia. Eva is at her program herself, and knows the ids of the picture and of the model."""

    def setUp(self):
        super().setUp()
        self.runs = self.place / "rui/store/host/services/own"

    def pc(self, name="one", *extra, **options):
        pc = NetPc(self, name)
        if name == "rui":
            self.name_script(pc)
        elif name == "bia":
            self.trusts(pc)
        else:
            pc.link = Path(__file__).with_name("through_nextlink.py")
        return pc.start("--team-input", str(self.input), *extra, **options)

    def test_only_she_gets_it(self):
        self.one, self.two, eva = self.team("Rui", "Bia", "Eva")
        self.press(self.one, "team.lend", person=self.person(self.one, "Bia"), **LIMIT)
        self.lent()
        self.plan(waits=True)
        self.asks()
        self.works("On the card of ")  # so her picture came to him
        picture, model = ({"id": digest(data), "size": len(data)} for data in (png(7), glb()))
        self.assertEqual(self.fetches(eva, 1, picture, self.one, self.two), ("nobody-has-it", None))

        self.two.end()  # so the model stays with him until Eva asked for it
        self.go()
        wait_until(lambda: [each["state"] for each in self.mine(self.one)["now"]] == ["done"], 30, "he did not make it")
        self.assertEqual(self.fetches(eva, 2, model, self.one), ("nobody-has-it", None))
        self.two.start("--team-input", str(self.input))
        self.done()
        for number, line in ((3, picture), (4, model)):
            self.assertEqual(self.fetches(eva, number, line, self.one, self.two), ("nobody-has-it", None))
        self.keeps_nothing()


class Looked(NetTest, ProjectTest):
    """True files, hashed by the true nextlink."""

    def pc(self, name="one", *extra, **options):
        return super().pc(name, "--team-rest", "0.5", "--team-bin", str(self.place / "bin"), *extra, **options)

    def test_true_files(self):
        rui, bia = self.team("Rui", "Bia")
        games = []
        for pc in (rui, bia):
            self.share(pc)
            games.append(self.place / pc.name / "game")
            (games[-1] / ".gitignore").write_text("# NextEditor assets: shared by the network of the team\n*.png\n# NextEditor assets end\n", encoding="utf-8")
        large = bytes(range(256)) * 20_000  # 5 MB, more than one piece
        for game in games:
            (game / "a.png").write_text("a1", encoding="utf-8")
            (game / "large.png").write_bytes(large)
        for pc in (rui, bia):
            wait_until(lambda pc=pc: project(pc)["look"]["files"] == 2, 20, f"{pc.name} did not see its files")
        self.rests(rui, bia)
        self.until(rui, {})
        self.until(bia, {})
        before = assets(bia)
        (games[0] / "a.png").write_text("a2", encoding="utf-8")
        (games[0] / "large.png").rename(games[0] / "größe.png")
        self.until(bia, {"a.png": "behind", "größe.png": "renamed"})
        found, his = assets(bia), assets(rui)
        changed, renamed = (found[path]["versions"][0] for path in ("a.png", "größe.png"))
        self.assertEqual((changed["id"], found["a.png"]["here"]), (his["a.png"]["here"], before["a.png"]["here"]))
        self.assertNotEqual(changed["id"], before["a.png"]["here"])
        self.assertEqual((renamed["id"], renamed["size"], found["größe.png"]["from"]), (before["large.png"]["here"], len(large), "large.png"))
        self.assertEqual([project(pc)["refused"] for pc in (rui, bia)], [0, 0])
        wait_until(lambda: [assets(bia)[path]["pcs"] for path in ("a.png", "größe.png")] == [1, 1], 10, "she does not know that he has them")
        self.assertEqual(assets(rui)["a.png"]["pcs"], 0)
        self.buttons(rui, bia, *games)

    def buttons(self, rui, bia, his, hers):
        """She renames the one file too, and takes his version of the other one, which both changed."""
        def does(deed, path, **more):
            line = assets(bia)[path]
            file = {"path": path, "here": line["here"], "versions": [each["id"] for each in line["versions"]], "from": line["from"], **more}
            self.assertEqual(self.press(bia, f"team.{deed}", id=PROJECT, files=[file]), {"changed": []})
            wait_until(lambda: not project(bia)["get"]["left"], 30, lambda: f"it never ended: {project(bia)}")
            self.assertEqual((project(bia)["get"]["done"], project(bia)["get"]["problem"]), (1, ""))

        large, theirs = (his / "größe.png").read_bytes(), assets(rui)["a.png"]["here"]
        does("rename-too", "größe.png")
        self.assertEqual((sorted(file.name for file in hers.glob("*.png")), (hers / "größe.png").read_bytes() == large), (["a.png", "größe.png"], True))
        self.until(bia, {"a.png": "behind"})
        (hers / "a.png").write_text("a3", encoding="utf-8")
        for pc in (rui, bia):
            self.until(pc, {"a.png": "both"})
        does("take", "a.png", take=theirs)
        self.assertEqual((hers / "a.png").read_text(encoding="utf-8"), "a2")
        self.assertEqual([(file.name, file.read_text(encoding="utf-8")) for file in (self.place / "bin").glob("*")], [("a (mine).png", "a3")])
        self.rests(rui, bia)
        for pc in (rui, bia):
            self.until(pc, {})

    def test_all_of_some_small_ones(self):
        rui, bia = self.team("Rui", "Bia")
        games = [self.place / pc.name / "game" for pc in (rui, bia)]
        for pc, game in zip((rui, bia), games, strict=True):
            self.share(pc)
            (game / ".gitignore").write_text("# NextEditor assets: shared by the network of the team\n*.png\n# NextEditor assets end\n", encoding="utf-8")
        his = {f"{name}.png": os.urandom(count) for name, count in (("hero", 3_000_000), ("sky", 200_000), ("old", 1000), ("step", 50_000))}
        for name, data in his.items():
            (games[0] / name).write_bytes(data)
        self.until(bia, dict.fromkeys(his, "not-here"))
        wait_until(lambda: [each["pcs"] for each in assets(bia).values()] == [1] * 4, 20, "she does not know that he has them")
        self.press(bia, "team.get", id=PROJECT, paths=[""])
        wait_until(lambda: project(bia)["get"]["done"] == 4, 20, lambda: f"they never came: {project(bia)['get']}, {assets(bia)}")
        self.assertEqual({name: (games[1] / name).read_bytes() for name in his}, his)

    def comes(self, before, after):
        """Rui has `after` as big.png, and Bia presses for it and has `before` there, if anything."""
        rui, bia = self.team("Rui", "Bia")
        games = [self.place / pc.name / "game" for pc in (rui, bia)]
        for pc, game in zip((rui, bia), games, strict=True):
            self.share(pc)
            (game / ".gitignore").write_text("# NextEditor assets: shared by the network of the team\n*.png\n# NextEditor assets end\n", encoding="utf-8")
        if before:  # hers is first, so she made what is replaced, and it goes to her bin
            (games[1] / "big.png").write_bytes(before)
            self.until(rui, {"big.png": "not-here"})
            (games[0] / "big.png").write_bytes(before)
            self.rests(rui, bia)
            wait_until(lambda: all(assets(pc).get("big.png", {}).get("what") == "same" for pc in (rui, bia)), 30, "they never had the same")
        (games[0] / "big.png").write_bytes(after)
        self.until(bia, {"big.png": "behind" if before else "not-here"})
        wait_until(lambda: assets(bia)["big.png"]["pcs"] == 1, 20, "she does not know that he has it")
        self.press(bia, "team.get", id=PROJECT, paths=["big.png"])
        wait_until(lambda: project(bia)["get"]["done"] == 1, 60, lambda: f"it never came: {project(bia)}, {assets(bia)}")
        self.assertEqual((games[1] / "big.png").read_bytes(), after)
        self.assertEqual([file.read_bytes() == before for file in (self.place / "bin").glob("*")], [True] if before else [])
        self.assertEqual(list((games[1] / ".next-team").glob("*.part")), [])
        self.until(bia, {})
        self.until(rui, {})

    def test_a_large_one_comes(self):
        self.comes(b"", os.urandom(50_000_000))

    def test_a_newer_one_comes(self):
        before = os.urandom(20_000_000)
        self.comes(before, before[:10_000_000] + b"new" + before[10_000_003:])


@unittest.skipUnless(PROGRAM.with_name("nextlink.exe").exists(), "no nextlink.exe beside the editor: NEXTEDITOR_PROGRAM has to name one of a release")
class InstalledTest(NetTest):
    """The network as the installer brings it: the editor copies its host and nextlink.exe, and they run from there."""

    def test_the_host_has_its_program(self):
        window, _ = self.window()
        host = wait_until(lambda: next(self.store.glob("host/*/nexthost.exe"), None), 30, "the window did not copy the host")
        link = host.with_name("nextlink.exe")  # where a host looks for it when it is not in a check
        self.assertEqual(link.read_bytes(), PROGRAM.with_name("nextlink.exe").read_bytes())
        window.kill()
        window.wait()
        with mock.patch("team.HOST", host):
            pc = NetPc(self, "rui")
            pc.link = link.with_name("missing.exe")
            pc.start()
            self.refused("This build has no program for the network", self.make, pc, password=self.door.password, server=self.door.address)
            pc.end()
            pc.link = link
            pc.start()
            self.make(pc, password=self.door.password, server=self.door.address)
            board = self.board(pc, lambda board: board["state"] == "member" and board["link"] == "on")
        self.assertEqual(board["problem"], "")


if __name__ == "__main__":
    unittest.main()
