"""nextlink with 2 to 4 processes and an iroh-relay, all on 127.0.0.1.

    NEXTLINK=<nextlink.exe> IROH_RELAY=<iroh-relay.exe> python test_nextlink.py [-v] [name of a test]

Each test ends the processes that it started, by their ids. The files of the relay and what the programs say to stderr are in
link-tests/ beside nextlink.exe.
"""
import json
import os
from pathlib import Path
import queue
import secrets
import socket
import subprocess
import threading
import time
import unittest

LINK = Path(os.environ.get("NEXTLINK", ""))
RELAY = Path(os.environ.get("IROH_RELAY", ""))
WORK = LINK.parent / "link-tests"
HERE = "127.0.0.1"
HIDDEN = getattr(subprocess, "CREATE_NO_WINDOW", 0)


def free_port(kind=socket.SOCK_DGRAM):
    with socket.socket(socket.AF_INET, kind) as one:
        one.bind((HERE, 0))
        return one.getsockname()[1]


class Relay:
    def __init__(self, test, port=None):
        self.port = port or free_port(socket.SOCK_STREAM)
        self.url = f"http://{HERE}:{self.port}"
        config = WORK / f"relay-{self.port}.toml"
        config.write_text(f'http_bind_addr = "{HERE}:{self.port}"\nenable_metrics = false\n', encoding="utf-8")
        with open(WORK / f"relay-{self.port}.log", "ab") as log:
            self.process = subprocess.Popen([RELAY, "--config-path", config], stdin=subprocess.DEVNULL, stdout=log, stderr=log, cwd=WORK, creationflags=HIDDEN)
        test.addCleanup(self.stop)
        for _ in range(200):
            try:
                socket.create_connection((HERE, self.port), 1).close()
                return
            except OSError:
                time.sleep(0.05)
        raise TimeoutError("the relay does not listen")

    def stop(self):
        self.process.kill()
        self.process.wait()


class Link:
    def __init__(self, test, name, key=None):
        self.test, self.name = test, name
        self.key = key or secrets.token_hex(32)
        self.lines, self.passed, self.seen = queue.Queue(), [], []
        self.errors = WORK / f"{name}.err"
        with open(self.errors, "wb") as errors:
            self.process = subprocess.Popen([LINK, "--check"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=errors, cwd=WORK, creationflags=HIDDEN)
        self.reader = threading.Thread(target=self.read, daemon=True)
        self.reader.start()
        test.addCleanup(self.stop)

    def read(self):
        for line in self.process.stdout:
            self.seen.append(line.decode())
            self.lines.put((time.perf_counter(), json.loads(line)))

    def raw(self, line):
        self.process.stdin.write(line + b"\n")
        self.process.stdin.flush()
        return time.perf_counter()

    def say(self, do, **fields):
        return self.raw(json.dumps({"do": do, **fields}).encode())

    def open(self, **fields):
        self.say("open", **{"key": self.key, "listen": [HERE], **fields})
        said = self.wait("is-open")
        self.id, self.port = said["id"], said["port"]
        return self

    def wait(self, kind, seconds=20, **fields):
        """The next line of this kind with these fields, with `at`, the moment when it came. The lines before it stay for later."""
        until = time.perf_counter() + seconds
        before, self.passed = self.passed, []
        while True:
            try:
                at, line = before.pop(0) if before else self.lines.get(timeout=max(0.001, until - time.perf_counter()))
            except queue.Empty:
                of_it = [line for line in self.seen if any(f'"{value}"' in line for value in fields.values())]
                raise AssertionError(f"{self.name}: no {kind} {fields} in {seconds} s, after {self.seen[-6:]}, and of it {of_it[-6:]}") from None
            if line["is"] == kind and all(line.get(name) == value for name, value in fields.items()):
                self.passed += before
                return {**line, "at": at}
            self.passed.append((at, line))

    def wait_on(self, *others):
        """Until each of them is on, in any order."""
        missing = {other.id for other in others}
        while missing:
            missing.discard(self.wait("is-on")["id"])

    def quiet(self, seconds=0):
        """The lines that came until now, or that come in this time."""
        time.sleep(seconds)
        got = [line for _, line in self.passed]
        self.passed = []
        while not self.lines.empty():
            got.append(self.lines.get()[1])
        return got

    def members(self, changes):
        at = self.say("members", changes=changes)
        return {**self.wait("members"), "said": at}

    def sign(self, change, **fields):
        self.say("sign", change=change, **fields)
        return self.wait("signed")["change"]

    def address(self):
        return {self.id: [f"{HERE}:{self.port}"]}

    def end(self):
        self.process.stdin.close()
        return self.process.wait(10)

    def stop(self):
        if self.process.poll() is None:
            self.process.kill()
        self.process.wait()
        self.reader.join(5)
        self.process.stdin.close()
        self.process.stdout.close()
        told = "".join(self.seen) + self.errors.read_text(encoding="utf-8")
        self.test.assertNotIn(self.key, told, "a key is in what the program said")
        self.test.assertNotIn("panicked", told)


class Case(unittest.TestCase):
    maxDiff = None

    def link(self, name, key=None):
        return Link(self, name, key)

    def team(self, *names, second=(), **fields):
        """A network of the first name, with every PC on. All but the first know its address."""
        first = self.link(names[0]).open(**fields)
        self.chain = [first.sign("make", person=names[0], name=names[0].title(), pc=names[0].upper())]
        first.members(self.chain)
        links = [first]
        for name in names[1:]:
            known = {}
            for one in links:
                known |= one.address()
            one = self.link(name).open(network=self.network(first), addresses=known, **fields)
            self.change(first, "add", key=one.id, person=name, name=name.title(), pc=name.upper())
            links.append(one)
        for name in second:
            self.change(first, "second", person=name)
        for one in links[1:]:
            one.members(self.chain)
        for one in links:
            one.wait_on(*(other for other in links if other is not one))
        for one in links:
            one.passed = [(at, line) for at, line in one.passed if line["is"] != "failed"]
        return links

    def network(self, link):
        return link.members(self.chain)["network"]

    def change(self, by, change, **fields):
        self.chain.append(by.sign(change, **fields))
        return by.members(self.chain)

    def talk(self, one, other):
        for sender, getter in ((one, other), (other, one)):
            line = {"say": "hello", "text": f"é \"{secrets.token_hex(4)}\" 美", "number": 2**53 + 1}
            sender.say("send", to=getter.id, line=line)
            self.assertEqual(getter.wait("came", id=sender.id)["line"], line)


class Talk(Case):
    def test_three_talk(self):
        ana, bia, caio = self.team("ana", "bia", "caio")
        self.talk(ana, bia)
        self.talk(bia, caio)
        self.talk(caio, ana)
        for number in range(200):
            ana.say("send", to=bia.id, line={"number": number})
        self.assertEqual([bia.wait("came")["line"]["number"] for _ in range(200)], list(range(200)))

    def test_long_lines(self):
        ana, bia = self.team("ana", "bia")
        most = {"text": "a" * (2**20 - len('{"text":""}'))}
        for _ in range(12):
            ana.say("send", to=bia.id, line=most)
            self.assertEqual(bia.wait("came")["line"], most)
        ana.say("send", to=bia.id, line={"text": most["text"] + "a"})
        self.assertEqual(ana.wait("failed", what="send")["why"], "too-long")
        ana.say("send", to="00" * 32, line={})
        self.assertEqual(ana.wait("failed", what="send")["why"], "is-off")
        self.talk(ana, bia)

    def test_both_call_at_once(self):
        ana, bia = self.link("ana").open(), self.link("bia").open()
        self.chain = [ana.sign("make", person="ana", name="Ana", pc="A")]
        network = self.network(ana)
        self.change(ana, "add", key=bia.id, person="bia", name="Bia", pc="B")
        crossings = 0
        for _ in range(12):
            known = {**ana.address(), **bia.address()}
            ana.end(), bia.end()
            ana, bia = (self.link(one.name, one.key).open(network=network, port=one.port, addresses=known) for one in (ana, bia))
            for one in (ana, bia):
                one.say("members", changes=self.chain)
            time.sleep(1)
            for one in (ana, bia):
                told = [line["is"] for line in one.quiet() if line["is"] in ("is-on", "is-off")]
                self.assertIn(told, (["is-on"], ["is-on", "is-off", "is-on"]), one.name)
                crossings += len(told) > 1
            self.talk(ana, bia)
        print(f"\ntwo connections at once, seen by the host: {crossings} of 24")

    def test_the_program_ends_with_its_input(self):
        ana, bia = self.team("ana", "bia")
        self.assertEqual(ana.end(), 0)
        self.assertEqual(bia.wait("is-off", id=ana.id, seconds=3)["why"], "ended")
        self.assertEqual(self.link("eva").end(), 0)

    def test_the_port_is_kept(self):
        ana, bia = self.team("ana", "bia")
        port = ana.port
        ana.end()
        self.assertEqual(self.link("ana", ana.key).open(port=port).port, port)
        other = self.link("eva").open(port=port)
        self.assertNotEqual(other.port, port)
        self.assertGreater(other.port, 0)


class Who(Case):
    def stranger(self, ana, **fields):
        """Has the key of Ana in a network of her own, and calls her."""
        eva = self.link("eva").open(**fields)
        chain = [eva.sign("make", person="eva", name="Eva", pc="E")]
        eva.members(chain)
        chain.append(eva.sign("add", key=ana.id, person="ana", name="Ana", pc="A"))
        eva.members(chain)
        return eva

    def test_a_stranger_is_refused(self):
        ana, bia = self.team("ana", "bia")
        ana.quiet()
        eva = self.stranger(ana, addresses=ana.address())
        # The word of the gate, which comes before a stream is taken. Any later check says another.
        said = eva.wait("failed", what="call")
        self.assertEqual((said["why"], said["again"]), ("not-a-member", 5))
        self.assertEqual(eva.wait("failed", what="call")["again"], 15)
        self.assertEqual(ana.quiet(), [])
        self.assertNotIn(eva.id, "".join(ana.seen))
        self.talk(ana, bia)

    def test_a_stranger_by_the_relay_is_refused_sooner(self):
        relay = Relay(self)
        ana, _ = self.team("ana", "bia", relay=relay.url)
        ana.wait("relay", on=True)
        ana.quiet()
        eva = self.stranger(ana, relay=relay.url)
        self.assertEqual(eva.wait("failed", what="call", seconds=30)["why"], "refused")
        self.assertNotIn(eva.id, "".join(ana.seen))
        self.assertNotIn(f"{HERE}:{ana.port}", "".join(eva.seen))

    def test_removal(self):
        ana, bia, caio = self.team("ana", "bia", "caio")
        self.change(ana, "remove", key=bia.id)
        at = caio.members(self.chain[-1:])["said"]
        self.assertEqual(ana.wait("is-off", id=bia.id)["why"], "taken-out")
        for other in (ana, caio):
            off = bia.wait("is-off")
            self.assertEqual(off["why"], "taken-out", other.name)
        self.assertLess(off["at"] - at, 1)
        self.assertEqual(bia.wait("failed", what="call")["why"], "not-a-member")
        ana.say("send", to=bia.id, line={"say": "x"})
        self.assertEqual(ana.wait("failed", what="send")["why"], "is-off")
        self.talk(ana, caio)
        # She gets the list too: then she has nobody, and signs nothing.
        self.assertIsNone(bia.members(self.chain)["me"])
        bia.say("sign", change="remove", key=ana.id)
        self.assertEqual(bia.wait("failed", what="sign")["why"], "not-a-member")
        bia.quiet()
        self.assertEqual(bia.quiet(6), [])

    def test_takes_over(self):
        ana, bia, caio = self.team("ana", "bia", "caio", second=["bia"])
        bia.say("sign", change="remove", key=ana.id)
        self.assertEqual(bia.wait("failed", what="sign")["why"], "no-right")
        said = self.change(bia, "takes-over")
        self.assertEqual({one["person"]: one["role"] for one in said["persons"]}, {"bia": "owner", "caio": "member"})
        caio.members(self.chain)
        for _ in range(2):
            self.assertEqual(ana.wait("is-off")["why"], "taken-out")
        self.assertEqual(ana.wait("failed", what="call")["why"], "not-a-member")
        self.change(bia, "remove", key=caio.id)
        self.assertEqual(caio.wait("is-off", id=bia.id)["why"], "taken-out")

    def test_lists_that_are_refused(self):
        ana, bia, caio = self.team("ana", "bia", "caio", second=["bia"])
        old = list(self.chain)
        of_bia = bia.sign("remove", key=caio.id)
        self.change(ana, "add", key=self.link("eva").open().id, person="eva", name="Eva", pc="E")
        broken = json.loads(json.dumps(self.chain))
        broken[1]["name"] = "Rui"
        for changes, why in ((old, "older"), ([*old, of_bia], "different"), (broken, "different"), ([], "nothing"), ([{"number": 1}], "not-a-change"), (self.chain[-1:] * 2, "missing-number")):
            ana.say("members", changes=changes)
            self.assertEqual(ana.wait("failed", what="members")["why"], why)
        for changes, why in ((broken, "bad-sign"), (self.chain[1:], "missing-number")):
            new = self.link("new").open(network=self.network(ana))
            new.say("members", changes=changes)
            self.assertEqual(new.wait("failed", what="members")["why"], why)
        new = self.link("new").open(network="ab" * 32)
        new.say("members", changes=self.chain)
        self.assertEqual(new.wait("failed", what="members")["why"], "other-network")
        new.say("sign", change="make", person="x", name="X", pc="X")
        self.assertEqual(new.wait("failed", what="sign")["why"], "no-members-yet")
        self.talk(ana, caio)

    def test_an_old_number_of_the_protocol(self):
        ana = self.link("ana").open()
        chain = [ana.sign("make", person="ana", name="Ana", pc="A")]
        network = ana.members(chain)["network"]
        old = self.link("old").open(network=network, addresses=ana.address(), check={"protocol": "next-team/0"})
        chain.append(ana.sign("add", key=old.id, person="old", name="Old", pc="O"))
        old.members(chain)
        self.assertEqual(old.wait("failed", what="call")["why"], "other-version")
        ana.end()
        ana = self.link("ana", ana.key).open(network=network, addresses=old.address())
        ana.members(chain)
        self.assertEqual(ana.wait("failed", what="call")["why"], "other-version")
        for one in (ana, old):
            self.assertFalse([line for line in one.seen if '"is-on"' in line or '"came"' in line])

    def test_bad_commands(self):
        ana = self.link("ana")
        key = ana.key
        for line, why in (
            (b"", "not-json"), (b"\xff\xfe", "not-json"), (b"[1]", "not-json"), (key.encode(), "not-json"),
            (b"{}", "not-known"), (json.dumps({"do": key}).encode(), "not-known"),
            (json.dumps({"do": "open", "key": key + "0", "listen": [HERE]}).encode(), "bad-open"),
            (json.dumps({"do": "open", "key": [key], "listen": [HERE]}).encode(), "bad-open"),
            (json.dumps({"do": "open", "key": key, "listen": key}).encode(), "bad-open"),
            (json.dumps({"do": "open", "key": key, "listen": [HERE], key: 1}).encode(), "bad-open"),
            (json.dumps({"do": "open", "key": key, "listen": []}).encode(), "bad-open"),
            (b'{"do":"members","changes":[]}', "not-open"), (b'{"do":"sign","change":"dance"}', "bad-sign"),
            (b'{"do":"send","to":"x","line":{}}', "bad-send"), (b'{"do":"members"}', "bad-members"),
            (b"a" * (9 << 20), "too-long"),
        ):
            ana.raw(line)
            self.assertEqual(ana.wait("bad-command")["why"], why, line[:80])
        ana.say("open", key=key, listen=[HERE], relay="not an address")
        self.assertEqual(ana.wait("failed", what="open")["why"], "bad-relay")
        ana.open()
        ana.say("open", key=key, listen=[HERE])
        self.assertEqual(ana.wait("bad-command")["why"], "already-open")


class Away(Case):
    def test_a_killed_pc(self):
        ana, bia, caio = self.team("ana", "bia", "caio")
        time.sleep(4)
        died = time.perf_counter()
        caio.process.kill()
        for one in (ana, bia):
            off = one.wait("is-off", id=caio.id, seconds=12)
            self.assertEqual(off["why"], "no-answer")
            # An answer may take 5 s, and it is asked every 3 s.
            self.assertTrue(4.5 < off["at"] - died < 9.5, off["at"] - died)
        self.talk(ana, bia)
        # It comes back at its port and calls itself, sooner than it is called again.
        again = self.link("caio", caio.key).open(port=caio.port, addresses={**ana.address(), **bia.address()})
        again.members(self.chain)
        began = time.perf_counter()
        ana.wait("is-on", id=caio.id)
        self.assertLess(time.perf_counter() - began, 4)
        self.talk(ana, again)

    def test_a_pc_that_starts_again_before_it_is_missed(self):
        ana, bia = self.team("ana", "bia")
        for _ in range(2):
            one, other = ana, bia
            other.quiet()
            one.process.kill()
            one.process.wait()
            again = self.link(one.name, one.key).open(port=one.port, addresses=other.address())
            began = again.members(self.chain)["said"]
            on = other.wait("is-on", id=one.id)
            self.assertLess(on["at"] - began, 2)
            again.wait("is-on", id=other.id)
            self.talk(again, other)
            ana, bia = other, again

    def test_the_relay_goes_off_and_on(self):
        relay = Relay(self)
        ana, bia = self.team("ana", "bia", relay=relay.url)
        far = self.link("far").open(network=self.network(ana), relay=relay.url, check={"relayOnly": True})
        self.change(ana, "add", key=far.id, person="far", name="Far", pc="F")
        for one in (bia, far):
            one.members(self.chain)
        self.assertEqual(ana.wait("is-on", id=far.id, seconds=30)["way"], "relay")
        self.talk(ana, far)
        self.only_here(ana, bia, far, relay)
        for one in (ana, bia, far):
            one.wait("relay", on=True)
            one.quiet()

        relay.stop()
        self.assertEqual(far.wait("relay", on=False)["why"], "no-answer")
        self.assertEqual(ana.wait("is-off", id=far.id, seconds=15)["why"], "no-answer")
        # Who has a direct way goes on, and finds the other one by the address that it had.
        self.talk(ana, bia)
        bia.end()
        ana.wait("is-off", id=bia.id)
        bia = self.link("bia", bia.key).open(relay=relay.url, addresses=ana.address())
        bia.members(self.chain)
        self.assertEqual(bia.wait("is-on", id=ana.id)["way"], "direct")
        self.assertEqual(bia.wait("relay")["why"], "no-answer")
        self.talk(ana, bia)

        # Both wait for a minute by now, but they call at once when the relay is there.
        for again in (5, 15, 60):
            ana.wait("failed", what="call", id=far.id, again=again, seconds=60)
        relay = Relay(self, relay.port)
        back = time.perf_counter()
        ana.wait("is-on", id=far.id, seconds=45)
        print(f"\nthe relay is back: on again after {time.perf_counter() - back:.1f} s")
        self.talk(ana, far)

    def only_here(self, *ones):
        """No socket of these processes is on another address."""
        if os.name != "nt":
            return
        ids = {str(one.process.pid) for one in ones}
        rows = [line.split() for line in subprocess.run(["netstat", "-ano"], capture_output=True, text=True, check=True, creationflags=HIDDEN).stdout.splitlines()]
        rows = [row for row in rows if row and row[-1] in ids]
        self.assertGreaterEqual(len(rows), 4)
        for row in rows:
            self.assertTrue(row[1].startswith(HERE), row)


if __name__ == "__main__":
    for program in (LINK, RELAY):
        if not program.is_file():
            raise SystemExit(__doc__)
    WORK.mkdir(exist_ok=True)
    unittest.main()
