"""nextdoor with computers that are door-say, and at the end with an iroh-relay and nextlink too, all on 127.0.0.x.

    NEXTDOOR=<nextdoor.exe> DOOR_SAY=<door-say.exe> NEXTLINK=<nextlink.exe> IROH_RELAY=<iroh-relay.exe> python test_nextdoor.py [-v] [name of a test]

Each test has a door and a folder of its own in door-tests/ beside nextdoor.exe, so they can run beside each other. It ends the
processes that it started, by their ids.
"""
from concurrent.futures import ThreadPoolExecutor
import http.client
import json
import os
from pathlib import Path
import random
import secrets
import shutil
import socket
import subprocess
import time
import unittest

import test_nextlink as nextlink
from test_nextlink import HERE, HIDDEN, free_port

DOOR = Path(os.environ.get("NEXTDOOR", "")).resolve()
SAY = Path(os.environ.get("DOOR_SAY", "")).resolve()
WORK = DOOR.parent / "door-tests"


def until(what, seconds=5):
    """What `what` gives, as soon as it is something."""
    end = time.perf_counter() + seconds
    while time.perf_counter() < end:
        got = what()
        if got:
            return got
        time.sleep(0.02)
    raise AssertionError(f"not in {seconds} s")


class Door:
    def __init__(self, test, folder):
        self.test, self.folder = test, folder
        self.store = folder / "store"
        self.again = self.store / "restart-relay"
        self.port, self.relay_asks = free_port(socket.SOCK_STREAM), free_port(socket.SOCK_STREAM)
        self.url = f"http://{HERE}:{self.port}"
        self.config = self.write("door", self.port, self.relay_asks)
        self.out, self.log = folder / "door.out", folder / "door.log"
        self.hidden = []
        self.start()
        self.password = self.out.read_text(encoding="utf-8").removeprefix("password: ").strip()
        self.hidden.append(self.password)
        test.addCleanup(self.end)

    def write(self, name, port, relay_asks, at=HERE):
        config = self.folder / f"{name}.toml"
        config.write_text(f'listen = "{at}:{port}"\nstore = "{self.store.as_posix()}"\nrelay_asks = "{HERE}:{relay_asks}"\n', encoding="utf-8")
        return config

    def said(self):
        return self.log.read_text(encoding="utf-8") if self.log.exists() else ""

    def start(self):
        before = self.said().count("the door listens")
        with open(self.out, "ab") as out, open(self.log, "ab") as log:
            self.process = subprocess.Popen([DOOR, "--config", self.config], stdin=subprocess.DEVNULL, stdout=out, stderr=log, creationflags=HIDDEN)
        until(lambda: self.said().count("the door listens") > before or self.process.poll() is not None, 10)
        self.test.assertIsNone(self.process.poll(), self.said())

    def kill(self):
        self.process.kill()
        self.process.wait()

    def once(self, *words, config=None):
        """Another nextdoor that ends by itself."""
        return subprocess.run([DOOR, "--config", config or self.config, *words], stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=10, creationflags=HIDDEN)

    def file(self, network):
        return self.store / "networks" / f"{network}.json"

    def post(self, what, body, at=HERE, method="POST"):
        """The status and the answer. `body` is JSON or bytes."""
        connection = http.client.HTTPConnection(HERE, self.port, timeout=10, source_address=(at, 0))
        try:
            connection.request(method, what, body if isinstance(body, bytes) else json.dumps(body))
            answer = connection.getresponse()
            return answer.status, json.loads(answer.read())
        finally:
            connection.close()

    def relay_may(self, key):
        connection = http.client.HTTPConnection(HERE, self.relay_asks, timeout=10)
        try:
            connection.request("POST", "/relay", headers={"X-Iroh-Endpoint-Id": key})
            answer = connection.getresponse()
            return answer.status, answer.read()
        finally:
            connection.close()

    def connect(self, at=HERE):
        one = socket.create_connection((HERE, self.port), 10, source_address=(at, 0))
        self.test.addCleanup(one.close)
        return one

    def end(self):
        self.kill()
        said = self.said()
        self.test.assertNotIn("panicked", said)
        for text in self.hidden:
            self.test.assertNotIn(text, said, "the log has what it must not have")


def is_closed(connection, seconds):
    """Does the door end this connection, without an answer, in this time?"""
    connection.settimeout(seconds)
    try:
        return connection.recv(1) == b""
    except ConnectionError:
        return True
    except TimeoutError:
        return False


class Pc:
    """One computer. Each has its own address, so that no limit of an address is met by chance."""
    count = 1

    def __init__(self, door, name, at=None, key=None):
        Pc.count += 1
        self.door, self.name = door, name
        self.at = at or f"127.0.0.{Pc.count}"
        self.key = key or secrets.token_hex(32)
        self.process = subprocess.Popen([SAY], stdin=subprocess.PIPE, stdout=subprocess.PIPE, creationflags=HIDDEN)
        door.test.addCleanup(self.stop)
        self.id = self.do("open", door=door.url, key=self.key, **{"from": self.at})["id"]
        door.hidden += [self.key, self.id, name, name.upper()]

    def say(self, do, **fields):
        self.process.stdin.write(json.dumps({"do": do, **fields}).encode() + b"\n")
        self.process.stdin.flush()
        return json.loads(self.process.stdout.readline())

    def do(self, do, **fields):
        said = self.say(do, **fields)
        self.door.test.assertNotIn("why", said, (self.name, do))
        return said

    def why(self, do, **fields):
        return self.say(do, **fields).get("why")

    def make(self, name=None, password=None):
        return self.do("make", password=password or self.door.password, person=self.name.lower(), name=name or self.name, pc=self.name.upper())["network"]

    def code(self):
        said = self.do("new-code", name=self.name, relay="https://relay.example.com")
        self.door.hidden += [said["code"], said["code"].replace("-", "")]
        return said

    def knock(self, code):
        return self.do("knock", code=code, name=self.name, pc=self.name.upper())

    def changes(self, **fields):
        return self.do("chain", **fields)["changes"]

    def sign(self, change, **fields):
        return self.do("sign", change=change, **fields)["change"]

    def change(self, change, **fields):
        """What a PC does for each change: it looks, signs, brings it and looks again."""
        self.changes()
        last = self.do("put", change=self.sign(change, **fields))["last"]
        self.changes()
        return last

    def add(self, other):
        return self.change("add", key=other.id, person=other.name.lower(), name=other.name, pc=other.name.upper())

    def ask(self, ask, **fields):
        """The body of a signed ask, with the time that the door wants: in its first minute that is not the one of now."""
        if "time" not in fields:
            old = self.do("signed", ask={"ask": "knocks"}, **{**fields, "time": 1000})
            fields["time"] = self.door.post("/ask", old, self.at)[1]["time"]
        return self.do("signed", ask=ask, **fields)

    def stop(self):
        self.process.kill()
        self.process.wait()
        self.process.stdin.close()
        self.process.stdout.close()


class Case(unittest.TestCase):
    maxDiff = None

    def setUp(self):
        self.folder = WORK / self.id().removeprefix("__main__.")
        shutil.rmtree(self.folder, ignore_errors=True)
        self.folder.mkdir(parents=True)
        self.door = Door(self, self.folder)

    def team(self, *names, second=()):
        """The computers of a network. The first one owns it."""
        first, *others = pcs = [Pc(self.door, name) for name in names]
        self.network = first.make()
        for one in others:
            first.add(one)
            if one.name in second:
                first.change("second", person=one.name.lower())
        for one in pcs:
            one.changes(network=self.network)
        return pcs

    def files(self):
        return {file: file.read_bytes() for file in self.door.store.rglob("*") if file.is_file() and file.name != "lock"}


class Entering(Case):
    def test_let_in(self):
        ana, bia = Pc(self.door, "Ana"), Pc(self.door, "Beatriz")
        network = ana.make()
        code = ana.code()
        self.assertRegex(code["code"], r"^([0-9A-Z]{4}-){3}[0-9A-Z]{4}$")
        got = bia.do("invitation", code=code["code"].lower().replace("-", " "))
        self.assertEqual(got, {"network": network, "by": ana.id, "name": "Ana", "relay": "https://relay.example.com"})
        mine = bia.knock(code["code"])
        self.assertEqual(bia.do("look", knock=mine["knock"])["is"], "waits")
        knock = {"knock": mine["knock"], "key": bia.id, "name": "Beatriz", "pc": "BEATRIZ", "number": mine["number"]}
        self.assertRegex(str(mine["number"]), r"^\d{3} ?\d{3}$")
        self.assertEqual(ana.do("knocks"), {"others": 0, "knocks": [knock]})

        # An answer that is lost on the way: the same knock again is the same one, and no limit counts it.
        sealed = self.door.post("/ask", ana.ask({"ask": "knocks"}))[1]["knocks"][0]["sealed"]
        for _ in range(8):
            self.assertEqual(self.door.post("/knock", {"code": code["name"], "sealed": sealed}, bia.at), (200, {"knock": mine["knock"]}))
        self.assertEqual(len(ana.do("knocks")["knocks"]), 1)

        # The code opens nothing, and the yes alone does not either.
        self.assertEqual(bia.why("chain"), "not-a-member")
        self.assertEqual(self.door.relay_may(bia.id), (200, b"false"))
        ana.do("answer", knock=mine["knock"], yes=True)
        self.assertEqual(bia.do("look", knock=mine["knock"])["is"], "yes")
        self.assertEqual(bia.why("chain"), "not-a-member")
        self.assertEqual(ana.add(bia), 2)
        self.assertEqual(bia.changes(), ana.changes())
        self.assertEqual(self.door.relay_may(bia.id), (200, b"true"))
        self.assertEqual(ana.do("knocks")["knocks"], [])

    def test_refused(self):
        ana, bia, caio = self.team("Ana", "Bia", "Caio", second=["Bia"])
        eva = Pc(self.door, "Evandro")
        code = ana.code()["code"]
        mine = eva.knock(code)["knock"]
        # A member does not answer, and sees no knock. A second owner does.
        for do, fields in (("knocks", {}), ("answer", {"knock": mine, "yes": True}), ("no-code", {}), ("new-code", {"name": "Caio", "relay": ""})):
            self.assertEqual(caio.why(do, **fields), "no-right", do)
        bia.do("answer", knock=mine, yes=False)
        self.assertEqual(eva.do("look", knock=mine)["is"], "no")
        self.assertEqual(eva.why("chain", network=self.network), "not-a-member")
        self.assertEqual(ana.do("knocks"), {"others": 0, "knocks": []})

        self.assertEqual(eva.why("invitation", code="0000-0000-0000-0000"), "no-such-code")
        self.assertEqual(eva.why("knock", code="0000-0000-0000-0000", name="E", pc="E"), "no-such-code")
        new = ana.code()["code"]
        self.assertEqual(eva.why("invitation", code=code), "no-such-code")
        self.assertEqual(eva.why("look", knock=mine), "gone")
        self.assertEqual(ana.why("answer", knock=mine, yes=True), "gone")
        mine = eva.knock(new)["knock"]
        ana.do("no-code")
        self.assertEqual(eva.why("look", knock=mine), "gone")
        self.assertEqual(eva.why("knock", code=new, name="E", pc="E"), "no-such-code")

    def test_password(self):
        ana, eva = Pc(self.door, "Ana"), Pc(self.door, "Evandro")
        fields = {"person": "eva", "name": "Eva", "pc": "E"}
        for number in range(10):
            self.assertEqual(eva.why("make", password=["0000-0000-0000-0000", "", "x" * 2000][number % 3], **fields), "wrong-password")
        said = eva.say("make", password=self.door.password, **fields)
        self.assertEqual(said["why"], "too-often")
        self.assertTrue(3500 < said["again"] <= 3601, said)
        self.assertEqual(self.files().keys(), {self.door.store / "password"})
        ana.make()

        said = self.door.once("--new-password")
        new = said.stdout.removeprefix("password: ").strip()
        self.door.hidden.append(new)
        self.assertRegex(new, r"^([0-9A-Z]{4}-){3}[0-9A-Z]{4}$")
        self.assertNotIn(new, said.stderr)
        self.assertEqual(ana.why("make", password=self.door.password, **fields), "wrong-password")
        ana.make("Ana 2", new)

    def test_twenty_networks(self):
        ana = Pc(self.door, "Ana")
        networks = {ana.make(f"Ana {number}") for number in range(20)}
        self.assertEqual(len(networks), 20)
        self.assertEqual(ana.why("make", password=self.door.password, person="ana", name="Ana 20", pc="A"), "too-many-networks")
        # The first change again is the same network, when the answer was lost.
        first = ana.changes()[0]
        self.assertEqual(self.door.post("/make", {"password": self.door.password, "change": first}), (200, {"last": 1}))
        self.assertEqual(len(list((self.door.store / "networks").iterdir())), 20)

    def test_limits_of_knocks(self):
        ana = Pc(self.door, "Ana")
        ana.make()
        code = ana.code()["code"]
        houses = [Pc(self.door, f"Gustavo {number}") for number in range(5)]
        for one in houses[:4]:
            for _ in range(5):
                one.knock(code)
            said = one.say("knock", code=code, name="G", pc="G")
            self.assertEqual(said["why"], "too-often")
            self.assertTrue(3500 < said["again"] <= 3601, said)
        last = houses[4]
        self.assertEqual(last.why("knock", code=code, name="G", pc="G"), "door-is-full")
        knocks = ana.do("knocks")["knocks"]
        self.assertEqual(len(knocks), 20)
        ana.do("answer", knock=knocks[7]["knock"], yes=False)
        last.knock(code)
        self.assertEqual(last.why("knock", code=code, name="G", pc="G"), "door-is-full")

    def test_asks_of_one_address(self):
        ana = Pc(self.door, "Ana")
        ana.make()
        house = "127.0.1.1"
        for _ in range(120):
            self.assertEqual(self.door.post("/look", {"knock": "00" * 32}, house), (403, {"why": "gone"}))
        status, said = self.door.post("/look", {"knock": "00" * 32}, house)
        self.assertEqual((status, said["why"]), (429, "too-often"))
        self.assertTrue(0 < said["again"] <= 61, said)
        self.assertEqual(self.door.post("/ask", ana.ask({"ask": "chain", "after": 0}), house)[0], 429)
        ana.changes()


class Changes(Case):
    def test_two_owners_for_one_number(self):
        ana, bia, caio = self.team("Ana", "Bia", "Caio", second=["Bia"])
        last = len(ana.changes())
        with ThreadPoolExecutor(2) as threads:
            for number in range(15):
                # Both look, and both sign what comes next.
                signed = [(one, one.changes() and one.sign("rename", person="caio", name=f"Caio {one.name} {number}")) for one in (ana, bia)]
                said = list(threads.map(lambda pair: pair[0].say("put", change=pair[1]), signed))
                last += 1
                self.assertCountEqual(said, [{"last": last}, {"why": "taken", "last": last}])
                winner = said.index({"last": last})
                self.assertEqual(caio.changes()[-1], signed[winner][1])
        ana.changes()
        ahead = ana.sign("rename", person="caio", name="Caio")
        ahead["number"] += 1
        self.assertEqual(ana.say("put", change=ahead), {"why": "missing-number", "last": last})

    def test_the_same_change_twice(self):
        ana, bia = self.team("Ana", "Bia")
        change = ana.sign("rename", person="bia", name="Bianca")
        for _ in range(3):
            self.assertEqual(ana.do("put", change=change)["last"], 3)
        # Any member may bring it, and an old one is known too.
        self.assertEqual(bia.do("put", change=change)["last"], 3)
        self.assertEqual(ana.change("rename", person="bia", name="Bia"), 4)
        self.assertEqual(ana.do("put", change=change)["last"], 4)
        self.assertEqual(len(bia.changes()), 4)
        # With another field it is another one.
        self.assertEqual(ana.why("put", change={**change, "name": "Rui"}), "taken")

    def test_removal(self):
        ana, bia, caio = self.team("Ana", "Bia", "Caio")
        eva = Pc(self.door, "Evandro")
        code = ana.code()["code"]
        mine = eva.knock(code)["knock"]
        self.assertFalse(self.door.again.exists())
        ana.change("remove", key=caio.id)
        until(self.door.again.exists, 2)
        self.assertEqual(self.door.relay_may(caio.id), (200, b"false"))
        self.assertEqual(self.door.relay_may(bia.id), (200, b"true"))
        # He learns that, and nothing more.
        for ask in ({"ask": "chain", "after": 0}, {"ask": "chain", "after": 99}, {"ask": "knocks"}, {"ask": "no-code"}, {"ask": "change", "change": ana.changes()[-1]}):
            self.assertEqual(self.door.post("/ask", caio.ask(ask), caio.at), (403, {"why": "taken-out"}), ask)
        # He may have the code, so it is stopped.
        self.assertEqual(caio.why("invitation", code=code), "no-such-code")
        self.assertEqual(eva.why("look", knock=mine), "gone")
        self.assertEqual(len(bia.changes()), 4)

    def test_takes_over(self):
        ana, bia, caio = self.team("Ana", "Bia", "Caio", second=["Bia"])
        bia.change("takes-over")
        until(self.door.again.exists, 2)
        self.assertEqual(ana.why("chain"), "taken-out")
        self.assertEqual(self.door.relay_may(ana.id), (200, b"false"))
        bia.code()
        self.assertEqual(len(caio.changes()), 5)

    def test_the_relay_starts_again_only_when_it_has_to(self):
        ana, bia, caio = self.team("Ana", "Bia", "Caio")
        # Bia is in another network too, so the relay keeps her.
        other = Pc(self.door, "Ana", key=ana.key)
        other.make("Ana 2")
        other.add(bia)
        ana.change("remove", key=bia.id)
        self.assertEqual(self.door.relay_may(bia.id), (200, b"true"))
        time.sleep(0.5)
        self.assertFalse(self.door.again.exists())
        other.change("remove", key=bia.id)
        until(self.door.again.exists, 2)
        # The next time is a minute later. When the door ends before that, it is not forgotten.
        self.door.again.unlink()
        ana.change("remove", key=caio.id)
        time.sleep(1)
        self.assertFalse(self.door.again.exists())
        self.door.kill()
        self.door.start()
        until(self.door.again.exists, 2)
        self.door.again.unlink()
        self.door.kill()
        self.door.start()
        time.sleep(1)
        self.assertFalse(self.door.again.exists(), "nothing is open any more")

    def test_strangers_and_another_network(self):
        ana, bia = self.team("Ana", "Bia")
        rui = Pc(self.door, "Rui")
        theirs = rui.make()
        for network, why in ((self.network, "not-a-member"), ("ab" * 32, "no-such-network")):
            self.assertEqual(self.door.post("/ask", rui.ask({"ask": "chain", "after": 0}, network=network), rui.at), (403, {"why": why}))
        self.assertEqual(ana.why("chain", network=theirs), "not-a-member")
        # A change of one network does not count in another, also when its signer owns both.
        other = Pc(self.door, "Ana", key=ana.key)
        other.make("Ana 2")
        other.add(rui)
        change = ana.sign("rename", person="ana", name="Anna")
        self.assertEqual(change["number"], 3)
        self.assertIsNotNone(other.why("put", change=change))
        self.assertEqual(len(other.changes()), 2)
        # An ask that was changed on the way, or that somebody else signed.
        good = ana.ask({"ask": "chain", "after": 0})
        for bad in ({"ask": '{"ask":"no-code"}'}, {"by": bia.id}, {"network": theirs}, {"time": good["time"] + 1}, {"once": "00" * 16}):
            self.assertEqual(self.door.post("/ask", {**good, **bad}), (403, {"why": "bad-sign"}), bad)
        self.assertEqual(self.door.post("/ask", good)[0], 200)

    def test_an_old_backup(self):
        ana, bia, caio = self.team("Ana", "Bia", "Caio")
        file = self.door.file(self.network)
        backup = file.read_bytes()
        ana.change("remove", key=caio.id)
        ana.change("second", person="bia")
        bia.changes()
        until(self.door.again.exists, 2)
        self.door.again.unlink()
        self.door.kill()
        file.write_bytes(backup)
        self.door.start()
        # The door says that it has less, and a PC brings the rest. Until then it knows the old list.
        said = bia.do("chain")
        self.assertEqual((said["last"], len(said["changes"])), (3, 5))
        self.assertEqual(self.door.relay_may(caio.id), (200, b"true"))
        for change in said["changes"][said["last"]:]:
            bia.do("put", change=change)
        self.assertEqual(ana.do("chain")["last"], 5)
        self.assertEqual(caio.why("chain"), "taken-out")
        self.assertEqual(self.door.relay_may(caio.id), (200, b"false"))
        until(self.door.again.exists, 2)

    def test_a_broken_file(self):
        ana, _ = self.team("Ana", "Bia")
        file = self.door.file(self.network)
        good = file.read_bytes()
        self.door.kill()
        for broken in (good.replace(b'"Bia"', b'"Rui"'), good[:-20], b""):
            self.assertNotEqual(broken, good)
            file.write_bytes(broken)
            said = self.door.once()
            self.assertNotEqual(said.returncode, 0)
            self.assertIn("Put its backup in its place", said.stderr)
            self.assertNotIn("Rui", said.stderr)
            self.assertNotIn("Bia", said.stderr)
        file.write_bytes(good)
        self.door.start()
        self.assertEqual(len(ana.changes()), 2)


class Attacks(Case):
    def test_an_ask_counts_once_and_soon(self):
        ana, _ = self.team("Ana", "Bia")
        ask = {"ask": "chain", "after": 0}
        # The time that the door takes for now, which is not the one of this PC just after a start.
        now = self.door.post("/ask", ana.ask(ask, time=1000))[1]["time"]
        body = ana.ask(ask, time=now)
        self.assertEqual(self.door.post("/ask", body)[0], 200)
        self.assertEqual(self.door.post("/ask", body, "127.0.1.1"), (403, {"why": "said-twice"}))
        for away in (-1000, -130, 130, 1000):
            status, said = self.door.post("/ask", ana.ask(ask, time=now + away))
            self.assertEqual((status, said["why"]), (403, "clock"), away)
            # With the time of the door it goes.
            self.assertEqual(self.door.post("/ask", ana.ask(ask, time=said["time"]))[0], 200)

    def test_an_ask_from_before_a_restart(self):
        ana, _ = self.team("Ana", "Bia")
        ask = {"ask": "chain", "after": 0}
        # The clock of a PC may be before the one of the door, so these are good for a while.
        said = []
        for away in (0, 20, 40, 58):
            body = ana.ask(ask, time=int(time.time()) + away)
            status, no = self.door.post("/ask", body)
            if status != 200:
                self.assertEqual(no["why"], "clock")
                body = ana.ask(ask, time=no["time"])
                self.assertEqual(self.door.post("/ask", body)[0], 200)
            said.append(body)
            self.door.kill()
            self.door.start()
            for old in said:
                status, no = self.door.post("/ask", old)
                self.assertEqual((status, no["why"]), (403, "clock"), old["time"] - time.time())
            self.assertEqual(self.door.post("/ask", ana.ask(ask, time=no["time"]))[0], 200)
            # A PC does that by itself.
            ana.changes()

    def test_large_and_senseless_asks(self):
        ana, _ = self.team("Ana", "Bia")
        for what in ("/ask", "/make", "/nothing"):
            self.assertEqual(self.door.post(what, b"x" * 8192), (400, {"why": "bad-ask"}))
            self.assertEqual(self.door.post(what, b"x" * 8193), (413, {"why": "too-long"}))
        for body in (b"", b"[]", b"{}", b"\xff", b"[" * 8000, b'{"code":"' + b"0" * 63 + b'"}'):
            for what in ("/ask", "/make", "/invitation", "/knock", "/look"):
                self.assertEqual(self.door.post(what, body), (400, {"why": "bad-ask"}), (what, body[:20]))
        self.assertEqual(self.door.post("/ask", b"", method="GET")[0], 405)
        # It says how much comes, or never ends: the door does not wait for it.
        for head, part in ((b"Content-Length: 99999999999\r\n", b"x" * 1000), (b"Transfer-Encoding: chunked\r\n", b"3e8\r\n" + b"x" * 1000 + b"\r\n")):
            one = self.door.connect("127.0.1.1")
            one.sendall(b"POST /ask HTTP/1.1\r\nHost: x\r\n" + head + b"\r\n")
            with self.assertRaises(ConnectionError, msg="the door took two million bytes"):
                for _ in range(2000):
                    one.sendall(part)
                    time.sleep(0.001)
        one = self.door.connect("127.0.1.1")
        try:
            one.sendall(b"POST /ask HTTP/1.1\r\nX: " + b"x" * 1_000_000)
            self.assertIn(b" 431 ", one.recv(100))
        except ConnectionError:
            pass
        ana.changes()

    def test_slow_clients(self):
        ana, _ = self.team("Ana", "Bia")
        began = time.perf_counter()
        head, body = self.door.connect("127.0.1.1"), self.door.connect("127.0.1.2")
        head.sendall(b"POST /ask HT")
        body.sendall(b"POST /ask HTTP/1.1\r\nHost: x\r\nContent-Length: 8000\r\n\r\n")
        self.assertTrue(is_closed(head, 15))
        self.assertTrue(8 < time.perf_counter() - began < 13, time.perf_counter() - began)
        body.settimeout(1)
        ends = None
        while ends is None and time.perf_counter() - began < 40:
            try:
                body.sendall(b"x")
                if body.recv(1) == b"":
                    ends = time.perf_counter() - began
            except TimeoutError:
                ana.changes()
            except ConnectionError:
                ends = time.perf_counter() - began
        self.assertTrue(ends and 28 < ends < 33, ends)

    def test_too_many_connections(self):
        ana, _ = self.team("Ana", "Bia")
        house = [self.door.connect("127.0.1.1") for _ in range(16)]
        self.assertTrue(is_closed(self.door.connect("127.0.1.1"), 3))
        ana.changes()
        house.pop().close()
        until(lambda: not is_closed(self.door.connect("127.0.1.1"), 0.3))
        for one in house:
            one.close()
        # 256 of all. The ones of the relay have their own places.
        time.sleep(0.5)
        many = [self.door.connect(f"127.0.2.{number // 16 + 1}") for number in range(256)]
        self.assertTrue(is_closed(self.door.connect("127.0.3.1"), 3))
        self.assertEqual(ana.why("chain"), "door-is-off")
        self.assertEqual(self.door.relay_may(ana.id), (200, b"true"))
        for one in many:
            one.close()
        until(lambda: ana.why("chain") is None)


class Life(Case):
    def test_killed_and_started_again(self):
        ana, bia = self.team("Ana", "Bia")
        rui = Pc(self.door, "Rui")
        code = ana.code()["code"]
        mine = rui.knock(code)["knock"]
        for turn in range(6):
            kept = len(ana.changes())
            with ThreadPoolExecutor(1) as threads:
                killed = threads.submit(lambda: (time.sleep(random.uniform(0.05, 0.3)), self.door.kill()))
                # Each change counts here only when the door said that it has it.
                for number in range(50):
                    change = ana.sign("rename", person="bia", name=f"Bia {turn} {number}")
                    if ana.say("put", change=change) != {"last": kept + 1}:
                        break
                    kept += 1
                    if "why" in ana.say("chain"):
                        break
                killed.result()
            self.door.start()
            # It can have the one more whose answer was lost.
            self.assertIn(ana.do("chain")["last"] - kept, (0, 1))
        self.assertEqual(bia.changes(), ana.changes())
        self.assertEqual(rui.do("look", knock=mine)["is"], "waits")
        self.assertEqual(rui.do("invitation", code=code)["network"], self.network)
        self.assertEqual([one["key"] for one in ana.do("knocks")["knocks"]], [rui.id])
        self.assertEqual(self.door.out.read_text(encoding="utf-8").count("password"), 1)
        rui.make()

    def test_a_second_door_on_one_store(self):
        ana, _ = self.team("Ana", "Bia")
        before = self.files()
        config = self.door.write("second", free_port(socket.SOCK_STREAM), free_port(socket.SOCK_STREAM))
        said = self.door.once(config=config)
        self.assertNotEqual(said.returncode, 0)
        self.assertIn("another nextdoor has this folder", said.stderr)
        self.assertEqual((said.stdout, self.files()), ("", before))
        ana.changes()

    def test_what_is_written_down(self):
        ana, bia = Pc(self.door, "Ana"), Pc(self.door, "Beatriz")
        ana.make()
        code = ana.code()["code"]
        mine = bia.knock(code)["knock"]
        ana.why("make", password="1111-2222-3333-4444", person="x", name="Xavier", pc="X")
        bia.why("invitation", code="5555-6666-7777-8888")
        letters = [code, self.door.password, "1111-2222-3333-4444", "5555-6666-7777-8888"]
        never = [*letters, *(one.replace("-", "") for one in letters), ana.key, bia.key, '"127.0.', "Xavier", "relay.example.com"]
        # Until she is let in, only the sealed knock is there. The names of members are in the list.
        for file, text in self.files().items():
            for word in [*never, "Beatriz", "BEATRIZ", bia.id]:
                self.assertNotIn(word.encode(), text, file.name)
        ana.do("answer", knock=mine, yes=True)
        ana.add(bia)
        ana.change("remove", key=bia.id)
        until(self.door.again.exists, 2)
        for file, text in self.files().items():
            for word in never:
                self.assertNotIn(word.encode(), text, file.name)
        # The end of each test looks for these in the log. The only address there is the one of the door.
        self.door.hidden += never
        said = self.door.said()
        self.assertIn("a wrong password", said)
        self.assertEqual(said.count("127.0."), said.count(f"{HERE}:{self.door.port}"))

    def test_only_this_computer_without_a_certificate(self):
        self.door.kill()
        # An address of nobody, so that nothing listens when this is broken.
        config = self.door.write("open", free_port(socket.SOCK_STREAM), free_port(socket.SOCK_STREAM), at="192.0.2.1")
        said = self.door.once(config=config)
        self.assertNotEqual(said.returncode, 0)
        self.assertIn("only on 127.0.0.1", said.stderr)


class Relay(nextlink.Relay):
    """The relay that asks the door."""
    def __init__(self, test, door, folder):
        self.port = free_port(socket.SOCK_STREAM)
        self.url = f"http://{HERE}:{self.port}"
        self.config, self.log = folder / "relay.toml", folder / "relay.log"
        self.config.write_text(f'http_bind_addr = "{HERE}:{self.port}"\nenable_metrics = false\naccess.http.url = "http://{HERE}:{door.relay_asks}/relay"\n', encoding="utf-8")
        self.start()
        test.addCleanup(self.stop)

    def start(self):
        with open(self.log, "ab") as log:
            self.process = subprocess.Popen([nextlink.RELAY, "--config-path", self.config], stdin=subprocess.DEVNULL, stdout=log, stderr=log, creationflags=HIDDEN)
        until(self.listens, 10)

    def listens(self):
        try:
            socket.create_connection((HERE, self.port), 1).close()
            return True
        except OSError:
            return False


class WithTheRelay(Case):
    def setUp(self):
        super().setUp()
        nextlink.WORK = self.folder
        self.relay = Relay(self, self.door, self.folder)

    def link(self, pc, changes=None, **fields):
        link = nextlink.Link(self, pc.name.lower(), pc.key).open(network=self.network, relay=self.relay.url, **fields)
        link.members(changes or pc.changes())
        return link

    def talk(self, one, other):
        nextlink.Case.talk(self, one, other)

    def reaches(self, one, other):
        """A line gets there. When the relay is back soon the connection never ended, so there can be no `is-on` to wait for."""
        for number in range(30):
            one.say("send", to=other.id, line={"try": number})
            try:
                return other.wait("came", id=one.id, line={"try": number}, seconds=1)
            except AssertionError:
                pass
        self.fail(f"{one.name} does not reach {other.name}")

    def test_who_is_taken_out_loses_the_relay(self):
        pcs = ana, bia, caio = self.team("Ana", "Bia", "Caio")
        eva = Pc(self.door, "Evandro")
        # Only the relay, so that nothing else can carry a line.
        a, b, c = (self.link(one, check={"relayOnly": True}) for one in pcs)
        e = self.link(eva, ana.changes(), check={"relayOnly": True})
        self.assertEqual(e.wait("relay")["why"], "refused")
        for one in (a, b, c):
            one.wait("relay", on=True)
        for one, other in ((a, b), (b, c), (c, a)):
            self.assertEqual(one.wait("is-on", id=other.id, seconds=30)["way"], "relay")
            other.wait("is-on", id=one.id, seconds=30)
            self.talk(one, other)

        ana.change("remove", key=bia.id)
        until(self.door.again.exists, 2)
        for one in (a, c):
            one.members(ana.changes())
        for one in (a, b, c):
            one.quiet()
        self.relay.stop()
        self.relay.start()
        began = time.perf_counter()
        for one in (a, c):
            one.wait("relay", on=True, seconds=30)
        for one, other in ((a, c), (c, a)):
            self.reaches(one, other)
        print(f"\nthe relay started again: the others talk after {time.perf_counter() - began:.1f} s")
        b.wait("relay", on=False, why="refused", seconds=30)
        self.assertFalse([line for line in b.quiet(3) if line["is"] == "is-on" or line["is"] == "relay" and line["on"]])
        self.assertFalse([line for line in map(json.loads, e.seen) if line["is"] == "is-on" or line["is"] == "relay" and line["on"]])

        # The door is off: nobody new comes, and who is there goes on.
        a.quiet(), c.quiet()
        self.door.kill()
        time.sleep(3)
        self.talk(a, c)
        self.assertFalse([line for line in a.quiet() + c.quiet() if line["is"] in ("is-off", "relay")])

    def test_the_door_is_off(self):
        ana, bia = self.team("Ana", "Bia")
        a = self.link(ana)
        b = self.link(bia, addresses=a.address())
        a.wait_on(b)
        b.wait_on(a)
        for one in (a, b):
            one.wait("relay", on=True)
        changes = bia.changes()
        self.door.kill()
        self.assertEqual(ana.why("chain"), "door-is-off")
        self.talk(a, b)
        # A PC that comes now gets no relay, but the others by the addresses that it knows.
        b.end()
        a.wait("is-off", id=b.id)
        b = self.link(bia, changes, addresses=a.address())
        self.assertEqual(b.wait("is-on", id=a.id)["way"], "direct")
        a.wait("is-on", id=b.id)
        self.talk(a, b)
        self.assertEqual(b.wait("relay")["why"], "refused")
        # The door is there again, and nobody has to start anything.
        self.door.start()
        began = time.perf_counter()
        b.wait("relay", on=True, seconds=40)
        print(f"\nthe door is back: the relay takes her after {time.perf_counter() - began:.1f} s")
        self.talk(a, b)


if __name__ == "__main__":
    for program in (DOOR, SAY, nextlink.LINK, nextlink.RELAY):
        if not program.is_file():
            raise SystemExit(__doc__)
    WORK.mkdir(exist_ok=True)
    unittest.main()
