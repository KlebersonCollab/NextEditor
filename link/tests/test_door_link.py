"""nextlink with the true nextdoor and an iroh-relay that asks it, all on 127.0.0.1.

    NEXTDOOR=<nextdoor.exe> NEXTLINK=<nextlink.exe> IROH_RELAY=<iroh-relay.exe> python test_door_link.py [-v] [name of a test]

Each test has a door, a relay and a folder of its own in door-link-tests/ beside nextlink.exe, so they can run beside each other. It
ends the processes that it started, by their ids. HTTPS is in nextlink/tests/https.rs.
"""
import http.client
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import shutil
import socket
import threading
import time
import unittest

import test_nextdoor as nextdoor
from test_nextdoor import until
import test_nextlink as nextlink
from test_nextlink import HERE, LINK

WORK = LINK.resolve().parent / "door-link-tests"
# Letters of a right form that no door knows.
NOBODYS = "K7QM-4TZP-9XWD-2HNC"


class LosesAnswers:
    """Stands between nextlink and the door. While `loses`, the door gets each ask and its answer goes nowhere."""
    def __init__(self, test, door):
        self.loses, self.lost = False, 0
        between = self

        class Handler(BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def do_POST(self):
                body = self.rfile.read(int(self.headers["Content-Length"]))
                connection = http.client.HTTPConnection(HERE, door.port, timeout=10)
                connection.request("POST", self.path, body)
                answer = connection.getresponse()
                text = answer.read()
                connection.close()
                if between.loses:
                    between.lost += 1
                    self.close_connection = True
                    return
                self.send_response(answer.status)
                self.send_header("Content-Length", str(len(text)))
                self.end_headers()
                self.wfile.write(text)

            def log_message(self, *_):
                pass

        class Server(ThreadingHTTPServer):
            def handle_error(self, *_):
                """nextlink was ended while it had a connection."""

        server = Server((HERE, 0), Handler)
        self.url = f"http://{HERE}:{server.server_port}"
        threading.Thread(target=server.serve_forever, daemon=True).start()
        test.addCleanup(server.server_close)
        test.addCleanup(server.shutdown)


class Case(unittest.TestCase):
    maxDiff = None

    def setUp(self):
        self.folder = WORK / self.id().removeprefix("__main__.")
        shutil.rmtree(self.folder, ignore_errors=True)
        self.folder.mkdir(parents=True)
        nextlink.WORK = self.folder
        self.door = nextdoor.Door(self, self.folder)
        self.relay = nextdoor.Relay(self, self.door, self.folder)

    def owner(self, name="ana"):
        """Makes the network."""
        one = nextlink.Link(self, name).open(door=self.door.url, relay=self.relay.url)
        one.say("make", password=self.door.password, person=name, name=name.title(), pc=name.upper())
        said = one.wait("members")
        one.changes, self.network = said["changes"], said["network"]
        one.wait("made")
        return one

    def member(self, name, key=None, **fields):
        """A PC that knows the network, as after a start. It did not say `members`."""
        return nextlink.Link(self, name, key).open(**{"network": self.network, "door": self.door.url, "relay": self.relay.url, **fields})

    def again(self, one, **fields):
        """The same PC after a start, with the list that its host kept."""
        one.stop()
        other = self.member(f"{one.name}-again", one.key, **{"port": one.port, **fields})
        other.changes = getattr(one, "changes", [])
        return other

    def change(self, by, change, **fields):
        by.say("change", change=change, **fields)
        by.changes = by.changes + by.wait("members")["changes"]
        by.wait("changed")

    def news(self, one, changes):
        """What the host does with the changes that another one sends."""
        one.changes = changes
        return one.members(changes)

    def team(self, *names, second=()):
        """PCs that are all on and have the whole list. The first one owns the network."""
        first = self.owner(names[0])
        others = [self.member(name) for name in names[1:]]
        for one in others:
            self.change(first, "add", key=one.id, person=one.name, name=one.name.title(), pc=one.name.upper())
        for name in second:
            self.change(first, "second", person=name)
        links = [first, *others]
        for one in others:
            self.news(one, first.changes)
        for one in links:
            one.wait_on(*(other for other in links if other is not one))
        return links

    def code(self, owner):
        owner.say("new-code")
        letters = owner.wait("code")["letters"]
        self.door.hidden += [letters, letters.replace("-", "")]
        owner.say("knocks", letters=letters)
        return letters

    def knocks(self, letters, name):
        """A new PC that knocks, and its knock."""
        one = nextlink.Link(self, name).open(door=self.door.url)
        one.say("enter", letters=letters, name=name.title(), pc=name.upper())
        return one, one.wait("knocked")

    def sees(self, owner, *others):
        """Until the owner sees the knocks of these PCs and no other."""
        ids = {other.id for other in others}
        while True:
            knocks = owner.wait("knocks")["knocks"]
            if {knock["id"] for knock in knocks} == ids:
                return knocks

    def why(self, one, do, **fields):
        one.say(do, **fields)
        return one.wait("failed", what=do)["why"]

    def count(self, one, kind):
        return [json.loads(line)["is"] for line in one.seen].count(kind)


class Entering(Case):
    def test_two_from_nothing(self):
        ana = self.owner()
        letters = self.code(ana)
        self.assertEqual(ana.wait("knocks")["knocks"], [])
        bia = nextlink.Link(self, "bia").open(door=self.door.url, check={"relayOnly": True})
        bia.say("enter", letters=letters.lower(), name="Beatriz", pc="STUDIO-02")
        mine = bia.wait("knocked")
        self.assertEqual((mine["name"], mine["by"]), ("Ana", ana.id))
        [knock] = ana.wait("knocks")["knocks"]
        self.assertEqual((knock["id"], knock["name"], knock["pc"], knock["number"]), (bia.id, "Beatriz", "STUDIO-02", mine["number"]))
        ana.say("answer", knock=knock["knock"], person="bia")
        self.assertTrue(ana.wait("answered")["yes"])
        list_of_bia = bia.wait("members")
        self.assertEqual((list_of_bia["me"], len(list_of_bia["changes"])), ("bia", 2))
        self.assertEqual(bia.wait("is-on", id=ana.id, seconds=30)["way"], "relay")
        ana.wait("is-on", id=bia.id)

    def test_refused(self):
        ana = self.owner()
        letters = self.code(ana)
        bia, mine = self.knocks(letters, "bia")
        [knock] = self.sees(ana, bia)
        ana.say("answer", knock=knock["knock"])
        self.assertFalse(ana.wait("answered", knock=knock["knock"])["yes"])
        self.assertEqual(bia.wait("not-let-in", knock=mine["knock"])["why"], "no")
        self.sees(ana)
        self.assertEqual(self.why(ana, "answer", knock=knock["knock"], person="bia"), "gone")

        caio, mine = self.knocks(letters, "caio")
        self.sees(ana, caio)
        ana.say("stop-code")
        ana.wait("no-code")
        self.assertEqual(caio.wait("not-let-in", knock=mine["knock"])["why"], "gone")
        self.assertEqual(self.why(caio, "enter", letters=letters, name="Caio", pc="CAIO"), "no-such-code")
        for one in (bia, caio):
            self.assertEqual(self.count(one, "members") + self.count(one, "is-on"), 0)
            self.assertEqual(self.count(one, "not-let-in"), 1)
        self.assertEqual(self.door.relay_may(bia.id), (200, b"false"))

    def test_wrong_code(self):
        ana = self.owner()
        letters = self.code(ana)
        bia = nextlink.Link(self, "bia").open(door=self.door.url)
        for wrong in ("", "K7QM", NOBODYS):
            self.assertEqual(self.why(bia, "enter", letters=wrong, name="Bia", pc="BIA"), "no-such-code")
        self.assertEqual(self.why(bia, "enter", letters=letters, name="", pc="BIA"), "bad-text")
        self.assertEqual(self.why(ana, "knocks", letters="K7QM"), "no-such-code")
        # The wrong ones are not in the way of the right one.
        bia.say("enter", letters=letters, name="Bia", pc="BIA")
        bia.wait("knocked")
        # An owner with other letters sees only that somebody is there.
        ana.say("knocks", letters=NOBODYS)
        ana.wait("knocks", knocks=[], others=1)
        ana.say("knocks", letters=letters)
        ana.wait("knocks", others=0)
        # A new code stops the one before.
        self.code(ana)
        self.assertEqual(bia.wait("not-let-in")["why"], "gone")
        self.assertEqual(self.why(bia, "enter", letters=letters, name="Bia", pc="BIA"), "no-such-code")

    def test_wrong_password(self):
        who = {"person": "ana", "name": "Ana", "pc": "ANA"}
        for bad in ("http://192.0.2.1:8443", "relay", "ftp://127.0.0.1"):
            one = nextlink.Link(self, "bad")
            one.say("open", key=one.key, listen=[HERE], door=bad)
            self.assertEqual(one.wait("failed", what="open")["why"], "bad-door")
        between = LosesAnswers(self, self.door)
        ana = nextlink.Link(self, "ana").open(door=between.url, relay=self.relay.url)
        self.assertEqual(self.why(ana, "make", password="1111-2222-3333-4444", **who), "wrong-password")
        self.assertEqual(self.why(ana, "new-code"), "no-members-yet")
        self.assertEqual(self.count(ana, "members"), 0)
        # The door makes it and the answer is lost. Said again, it is the same network.
        between.loses = True
        self.assertEqual(self.why(ana, "make", password=self.door.password, **who), "door-is-off")
        self.assertEqual(between.lost, 1)
        between.loses = False
        ana.say("make", password=self.door.password, **who)
        network = ana.wait("members")["network"]
        ana.wait("made")
        self.assertEqual([file.stem for file in (self.door.store / "networks").glob("*.json")], [network])
        self.assertEqual(self.why(ana, "make", password=self.door.password, **who), "already-in")

    def test_the_answer_comes_while_off(self):
        ana = self.owner()
        letters = self.code(ana)
        bia, knock_of_bia = self.knocks(letters, "bia")
        caio, knock_of_caio = self.knocks(letters, "caio")
        bia.stop()
        caio.stop()
        names = {knock["id"]: knock["knock"] for knock in self.sees(ana, bia, caio)}
        ana.say("answer", knock=names[bia.id], person="bia")
        self.assertTrue(ana.wait("answered")["yes"])
        ana.say("answer", knock=names[caio.id])
        self.assertFalse(ana.wait("answered")["yes"])
        self.assertEqual((knock_of_bia["network"], knock_of_bia["relay"]), (self.network, f"{self.relay.url}/"))
        bia, caio = self.again(bia), self.again(caio)
        bia.say("wait", knock=knock_of_bia["knock"])
        caio.say("wait", knock=knock_of_caio["knock"])
        said = bia.wait("members")
        self.assertEqual((said["me"], len(said["changes"])), ("bia", 2))
        self.assertEqual(caio.wait("not-let-in")["why"], "no")
        bia.wait("is-on", id=ana.id, seconds=30)
        self.assertEqual(self.count(caio, "members"), 0)


class Owners(Case):
    def test_two_owners_at_once(self):
        ana, bia = self.team("ana", "bia", second=["bia"])
        caio, davi, eva = (self.member(name) for name in ("caio", "davi", "eva"))
        self.change(ana, "add", key=caio.id, person="caio", name="Caio", pc="CAIO")
        # Nobody told her of it. She sees it, and then she can say it again.
        add = {"change": "add", "key": davi.id, "person": "davi", "name": "Davi", "pc": "DAVI"}
        self.assertEqual(self.why(bia, "change", **add), "look-again")
        self.assertEqual([line["is"] for line in map(json.loads, bia.seen)][-2:], ["members", "failed"])
        bia.changes = bia.changes + bia.wait("members")["changes"]
        self.assertEqual(bia.changes, ana.changes)
        self.change(bia, "add", **{name: value for name, value in add.items() if name != "change"})
        self.news(ana, bia.changes)

        # In one moment: one of them is sooner, and both end with one list.
        for name, one in (("ana", ana), ("bia", bia)):
            one.say("change", change="rename", person=name, name=f"{name.title()} New")
        ends = {one.name: until(lambda one=one: self.end_of_change(one), 10) for one in (ana, bia)}
        self.assertEqual(sorted(ends.values()), ["changed", "look-again"])
        late = ana if ends["ana"] == "look-again" else bia
        late.say("change", change="rename", person=late.name, name=f"{late.name.title()} New")
        late.wait("changed")
        said = [line for line in map(json.loads, late.seen) if line["is"] == "members"][-1]
        self.assertEqual(said["number"], len(bia.changes) + 2)
        self.assertEqual({person["name"] for person in said["persons"]} & {"Ana New", "Bia New"}, {"Ana New", "Bia New"})

        # Both let the same PC in, and it is in the list once.
        letters = self.code(ana)
        bia.say("knocks", letters=letters)
        eva.stop()
        eva, _ = self.knocks(letters, "eva-new")
        [one], [other] = self.sees(ana, eva), self.sees(bia, eva)
        self.assertEqual(one, other)
        for owner in (ana, bia):
            owner.say("answer", knock=one["knock"], person="eva")
        for owner in (ana, bia):
            self.assertTrue(owner.wait("answered")["yes"])
        self.assertEqual(eva.wait("members")["number"], len(bia.changes) + 3)

    def end_of_change(self, one):
        """What came last of a change that was said after all others had ended."""
        last = json.loads(one.seen[-1])
        return {"changed": "changed", "failed": last.get("why")}.get(last["is"])

    def test_the_letters_reach_a_second_owner(self):
        ana, bia = self.team("ana", "bia", second=["bia"])
        letters = self.code(ana)
        ana.say("send", to=bia.id, line={"say": "code", "letters": letters})
        line = bia.wait("came", id=ana.id)["line"]
        self.assertEqual(line, {"say": "code", "letters": letters})
        caio, mine = self.knocks(letters, "caio")
        bia.say("knocks", letters=line["letters"])
        [knock] = self.sees(bia, caio)
        self.assertEqual((knock["name"], knock["number"]), ("Caio", mine["number"]))
        bia.say("answer", knock=knock["knock"], person="caio")
        self.assertTrue(bia.wait("answered")["yes"])
        self.assertEqual(caio.wait("members")["me"], "caio")
        caio.wait("is-on", id=bia.id, seconds=30)
        ana.say("stop-code")
        ana.wait("no-code")
        ana.say("send", to=bia.id, line={"say": "code", "letters": None})
        self.assertIsNone(bia.wait("came", id=ana.id)["line"]["letters"])

    def test_a_code_that_was_stopped_while_its_owner_was_off(self):
        ana, bia = self.team("ana", "bia", second=["bia"])
        letters = self.code(ana)
        ana.stop()
        bia.say("stop-code")
        bia.wait("no-code")
        ana = self.again(ana)
        ana.members(ana.changes)
        self.assertEqual(self.why(ana, "knocks", letters=letters), "no-such-code")
        letters = self.code(ana)
        ana.say("knocks", letters=letters)
        self.assertEqual(ana.wait("knocks")["knocks"], [])

    def test_who_was_off_during_a_removal(self):
        ana, bia, caio = self.team("ana", "bia", "caio", second=["bia"])
        old = ana.changes
        ana.stop()
        self.change(bia, "remove", key=caio.id)
        # Who was taken out goes on with the old list, asks no door and calls her.
        caio.stop()
        caio = nextlink.Link(self, "caio-again", caio.key).open(network=self.network, addresses=ana.address())
        caio.members(old)
        ana = self.again(ana)
        said = self.news(ana, old)
        self.assertEqual((said["number"], len(said["changes"])), (len(old) + 1, 1))
        self.assertNotIn(caio.id, json.dumps(said["persons"]))
        ana.wait("is-on", id=bia.id, seconds=30)
        # A call of his came to her after she had the new list, and was refused.
        while caio.wait("failed", id=ana.id, why="not-a-member", seconds=30)["at"] < said["at"]:
            pass
        self.assertNotIn(caio.id, "".join(line for line in ana.seen if json.loads(line)["is"] == "is-on"))
        self.assertEqual(self.count(caio, "is-on"), 0)


class Away(Case):
    def test_the_door_is_off_at_the_start(self):
        ana, bia = self.team("ana", "bia", second=["bia"])
        ana.stop()
        caio = self.member("caio")
        self.change(bia, "add", key=caio.id, person="caio", name="Caio", pc="CAIO")
        self.door.kill()
        # Something listens there and never answers, so that the whole time passes.
        with socket.create_server((HERE, self.door.port)):
            ana = self.again(ana, addresses=bia.address())
            said = self.news(ana, ana.changes)
            self.assertNotIn("changes", said)
            self.assertEqual(said["number"], 3)
            took = said["at"] - said["said"]
            self.assertTrue(4.5 < took < 7, took)
            self.assertFalse(ana.wait("door")["on"])
            ana.wait("is-on", id=bia.id)
            self.assertEqual(self.why(ana, "new-code"), "door-is-off")
        # The relay is on again sooner than the door answers, so the ask for the list waits there.
        self.door.start()
        self.assertTrue(ana.wait("door", seconds=45)["on"])
        said = ana.wait("members", number=4)
        self.assertEqual(said["changes"], bia.changes[3:])
        self.assertEqual([line for line in map(json.loads, ana.seen) if line["is"] == "failed" and line["what"] == "list"], [])

    def test_an_old_copy_at_the_door(self):
        ana, bia, caio = self.team("ana", "bia", "caio")
        file = self.door.file(self.network)
        old = file.read_bytes()
        self.change(ana, "remove", key=caio.id)
        self.change(ana, "rename", person="ana", name="Ana New")
        number = len(ana.changes)
        # Only the one who is to bring it is on.
        caio.stop()
        ana.stop()

        def is_old():
            until(self.door.again.exists, 2)
            self.door.again.unlink()
            self.door.kill()
            file.write_bytes(old)
            self.door.start()
            self.assertEqual(self.door.relay_may(caio.id), (200, b"true"))

        def whole(name):
            """The list of a PC that gets all of it from the door."""
            one = self.member(name, bia.key)
            said = one.members([])
            one.stop()
            return said["changes"]

        # One who has no right to change anything brings what the door lost.
        bia.stop()
        is_old()
        bia = self.again(bia)
        self.assertEqual(self.news(bia, ana.changes)["number"], number)
        self.assertEqual(self.door.relay_may(caio.id), (200, b"false"))
        bia.stop()
        self.assertEqual(whole("bia-lost"), ana.changes)
        # An owner who is on and changes something brings it too.
        ana = self.again(ana)
        self.news(ana, ana.changes)
        ana.wait("relay", on=True)
        ana.quiet(1)
        is_old()
        self.change(ana, "second", person="bia")
        self.assertEqual(self.door.relay_may(caio.id), (200, b"false"))
        self.assertEqual(whole("bia-lost-again"), ana.changes)
        self.assertEqual(len(ana.changes), number + 1)


class Out(Case):
    def test_removal(self):
        ana, bia, caio = self.team("ana", "bia", "caio")
        for one in (ana, bia, caio):
            one.wait("relay", on=True)
        davi = self.member("davi")
        self.change(ana, "add", key=davi.id, person="davi", name="Davi", pc="DAVI")
        davi.changes = ana.changes
        davi.stop()
        self.change(ana, "remove", key=bia.id)
        self.change(ana, "remove", key=davi.id)
        ana.wait("is-off", id=bia.id)
        bia.wait("taken-out")
        self.assertEqual(self.door.relay_may(bia.id), (200, b"false"))
        until(self.door.again.exists, 2)
        # As the server does when this file is there.
        self.relay.stop()
        self.relay.start()
        bia.wait("relay", on=False, why="refused", seconds=30)
        caio.wait("relay", on=False)
        caio.wait("relay", on=True, seconds=30)
        for do, fields in (("new-code", {}), ("change", {"change": "takes-over"}), ("enter", {"letters": NOBODYS, "name": "B", "pc": "B"}), ("members", {"changes": []})):
            self.assertEqual(self.why(bia, do, **fields), "taken-out")

        # One who was off hears it at the start, also once.
        davi = self.again(davi)
        davi.say("members", changes=davi.changes)
        davi.wait("taken-out")
        self.assertEqual(self.why(davi, "new-code"), "taken-out")
        time.sleep(6)
        for one in (bia, davi):
            self.assertEqual(self.count(one, "taken-out"), 1)
        self.assertEqual(self.count(davi, "is-on"), 0)
        self.assertEqual(self.count(ana, "taken-out") + self.count(caio, "taken-out"), 0)


class Secrets(Case):
    def test_what_is_written_down(self):
        wrong = "1111-2222-3333-4444"
        ana = nextlink.Link(self, "one").open(door=self.door.url, relay=self.relay.url)
        who = {"person": "ana", "name": "Anastácia", "pc": "OFICINA-71"}
        self.why(ana, "make", password=wrong, **who)
        ana.say("make", password=self.door.password, **who)
        self.network = ana.wait("made") and json.loads(ana.seen[-2])["network"]
        letters = self.code(ana)
        bia = nextlink.Link(self, "two").open(door=self.door.url)
        self.why(bia, "enter", letters=NOBODYS, name="Benedita", pc="GALPAO-82")
        bia.say("enter", letters=letters, name="Benedita", pc="GALPAO-82")
        mine = bia.wait("knocked")
        [knock] = self.sees(ana, bia)
        names = ["Anast", "OFICINA-71", "Benedita", "GALPAO-82"]
        list_at_door = self.door.file(self.network)
        self.look_for(["Benedita", "GALPAO-82"], [])

        # Lines that are wrong have the same things in them.
        for line in (f'{{"do": "enter", "letters": "{letters}", "name": 5, "pc": "GALPAO-82"}}', f'{{"do": "{letters}"}}', f'{{"do": "knocks", "{letters}": 1}}',
                     f'{{"do": "make", "password": ["{self.door.password}"]}}', f'{{"do": "open", "key": "{bia.key}", "name": "Benedita"}}', f'{letters} {bia.key}'):
            bia.raw(line.encode())
            self.assertIn(bia.wait("bad-command")["why"], ("bad-ask", "not-known", "bad-open", "not-json"))
        self.why(bia, "make", password=self.door.password, person="bia", name="Benedita", pc="GALPAO-82")
        ana.say("send", to=bia.id, line={"say": "code", "letters": letters})
        ana.wait("failed", what="send")

        ana.say("answer", knock=knock["knock"], person="bia")
        bia.wait("members")
        ana.wait("is-on", id=bia.id, seconds=30)
        ana.say("send", to=bia.id, line={"say": "code", "letters": letters})
        bia.wait("came")
        self.door.kill()
        for do, fields in (("new-code", {}), ("change", {"change": "rename", "person": "ana", "name": "Anastácia B"})):
            self.assertEqual(self.why(ana, do, **fields), "door-is-off")
        self.door.start()
        ana.say("change", change="remove", key=bia.id)
        ana.wait("changed")
        bia.wait("taken-out")
        self.assertEqual(self.why(bia, "wait", knock=mine["knock"]), "taken-out")
        self.relay.stop()
        self.relay.start()
        bia.wait("relay", on=False, seconds=30)

        secrets = [one for text in (letters, self.door.password, wrong, NOBODYS) for one in (text, text.replace("-", ""))] + [ana.key, bia.key]
        self.assertTrue(list_at_door.exists())
        self.look_for(secrets, [])
        self.look_for(names, [list_at_door])
        for one in (ana, bia):
            self.assertEqual(one.errors.read_bytes(), b"")
            for text in one.seen:
                kind = json.loads(text)["is"]
                for word in secrets:
                    if kind not in ("code", "came") or word not in (letters, letters.replace("-", "")):
                        self.assertNotIn(word, text, one.name)
                if kind not in ("members", "knocks", "knocked"):
                    for word in names:
                        self.assertNotIn(word, text, one.name)

    def look_for(self, words, but):
        """None of these words is in a file, whatever its letters are. The door says its password once, in door.out."""
        files = [file for file in self.folder.rglob("*") if file.is_file() and file.name not in ("lock", "door.out") and file not in but]
        self.assertGreater(len(files), 4)
        for file in files:
            text = file.read_bytes().lower()
            for word in words:
                self.assertNotIn(word.lower().encode(), text, file)


if __name__ == "__main__":
    unittest.main()
