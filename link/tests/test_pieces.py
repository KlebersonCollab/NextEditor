"""Files in pieces between 2 to 4 processes of nextlink, all on 127.0.0.1.

    NEXTLINK=<nextlink.exe> IROH_RELAY=<iroh-relay.exe> python test_pieces.py [-v] [name of a test]

The files are in zig-out/team-net/pieces/<process id> and are deleted at the end, so several runs can go beside each other.
"""
import ctypes
import os
from pathlib import Path
import random
import shutil
import time
import unittest

import test_nextlink as base
from test_nextlink import LINK, RELAY, Case, Link, Relay

WORK = Path(__file__).resolve().parents[2] / "zig-out" / "team-net" / "pieces" / str(os.getpid())
MB = 1 << 20


class Memory(ctypes.Structure):
    _fields_ = [("size", ctypes.c_uint32), ("faults", ctypes.c_uint32), *((name, ctypes.c_size_t) for name in ("peak", "now", "a", "b", "c", "d", "file", "peak_file"))]


def most_memory(link):
    """The most MB that the process had in memory, and that it asked for."""
    memory = Memory(size=ctypes.sizeof(Memory))
    handle = ctypes.c_void_p(int(link.process._handle))
    if not ctypes.windll.kernel32.K32GetProcessMemoryInfo(handle, ctypes.byref(memory), memory.size):
        raise ctypes.WinError()
    return memory.peak / MB, memory.peak_file / MB


class Pc(Link):
    def open(self, **fields):
        check = {**fields.pop("check", {}), **self.test.checks.get(self.name, {})}
        return super().open(**fields, **({"check": check} if check else {}))

    def path(self, name):
        folder = WORK / self.test.id().rsplit(".", 1)[1] / self.name
        folder.mkdir(parents=True, exist_ok=True)
        return folder / name

    def hash(self, path):
        self.say("hash", path=str(path))
        return self.wait("hashed", path=str(path))

    def has(self, name, data, **fields):
        """Writes a file and offers it."""
        path = self.path(name)
        path.write_bytes(data)
        file = self.hash(path)
        self.test.assertEqual(file["size"], len(data))
        self.offer(file, path, **fields)
        return file

    def offer(self, file, path, **fields):
        """Returns when the line was read: another PC may ask sooner than that. The orders are followed one after the other."""
        self.say("offer", file=file["file"], path=str(path), **fields)
        self.raw(b"{}")
        self.wait("bad-command", why="not-known")

    def part(self, file):
        return self.path(file["file"] + ".part")

    def fetch(self, file, *givers, **fields):
        self.say("fetch", **{"file": file["file"], "size": file["size"], "part": str(self.part(file)), "from": [one.id for one in givers], **fields})

    def whole(self, file, data, seconds=40):
        """Waits until the file is whole, and looks at it."""
        said = self.wait("whole", seconds, file=file["file"])
        self.test.assertEqual(self.part(file).read_bytes(), data)
        self.test.assertEqual(said["had"] + sum(said["from"].values()), count(data))
        return said

    def until_it_has(self, file, pieces):
        while True:
            have = self.wait("piece-count", file=file["file"])["have"]
            if have >= pieces:
                return have


def count(data):
    return -(-len(data) // MB)


class Pieces(Case):
    def setUp(self):
        self.checks = {}
        self.random = random.Random(self.id())
        folder = WORK / self.id().rsplit(".", 1)[1]
        # The links stop first: what is added last is done first.
        self.addCleanup(shutil.rmtree, folder, ignore_errors=True)

    def link(self, name, key=None):
        return Pc(self, name, key)

    def data(self, size):
        return self.random.randbytes(size)

    def slow(self, *names):
        """What these PCs send is under the limit of the upload."""
        for name in names:
            self.checks.setdefault(name, {})["outside"] = True

    # What has to work.

    def test_three_get_a_file_from_one(self):
        self.slow("ana")
        pcs = self.team("ana", "bia", "caio", "davi")
        ana, others = pcs[0], pcs[1:]
        ana.say("limit", upload=60 * MB)
        data = self.data(150 * MB + 12345)
        file = ana.has("a.bin", data)
        begin = time.perf_counter()
        for one in others:
            one.fetch(file, *(pc for pc in pcs if pc is not one))
        for one in others:
            one.whole(file, data)
        seconds = time.perf_counter() - begin
        gave = sum(ana.wait("gave", file=file["file"], id=one.id)["pieces"] for one in others)
        memory = [most_memory(one) for one in pcs]
        print(f"\n3 PCs got {len(data) / MB:.0f} MB in {seconds:.1f} s, and the first one sent {gave / count(data):.2f} times the size. Memory {memory}")
        self.assertLess(gave, 1.6 * count(data))
        self.assertLess(max(map(max, memory)), 200)

    def test_a_giver_is_killed(self):
        self.slow("ana", "bia")
        ana, bia, caio = self.team("ana", "bia", "caio")
        data = self.data(60 * MB)
        for one in (ana, bia):
            one.say("limit", upload=10 * MB)
            file = one.has("a.bin", data)
        caio.fetch(file, ana, bia)
        caio.until_it_has(file, 15)
        ana.stop()
        said = caio.whole(file, data)
        self.assertGreater(said["from"][ana.id], 0)
        self.assertGreater(said["from"][bia.id], 30)

    def test_who_gets_is_killed_and_goes_on(self):
        self.slow("ana")
        ana, bia = self.team("ana", "bia")
        ana.say("limit", upload=15 * MB)
        data = self.data(60 * MB + 1)
        file = ana.has("a.bin", data)
        bia.fetch(file, ana)
        have = bia.until_it_has(file, 15)
        bia.stop()
        ana.wait("is-off", id=bia.id)
        ana.wait("gave", id=bia.id)
        again = self.link("bia", bia.key).open(network=self.network(ana), addresses=ana.address())
        again.members(self.chain)
        again.wait_on(ana)
        again.fetch(file, ana)
        said = again.whole(file, data)
        self.assertGreaterEqual(said["had"], have)
        self.assertEqual(ana.wait("gave", id=bia.id)["pieces"], count(data) - said["had"])

    def test_a_wrong_piece(self):
        self.checks["ana"] = {"wrongPieces": list(range(5, 20))}
        ana, bia, caio = self.team("ana", "bia", "caio")
        data = self.data(20 * MB)
        for one in (ana, bia):
            file = one.has("a.bin", data)
        caio.fetch(file, ana, bia)
        caio.whole(file, data)
        said = caio.wait("wrong-piece")
        self.assertEqual((said["id"], said["count"]), (ana.id, 1))
        self.assertIn(said["piece"], range(5, 20))
        # It is the only one that has these, and after three it is asked for nothing.
        for number in (2, 3):
            other = ana.has(f"{number}.bin", self.data(8 * MB))
            caio.fetch(other, ana)
            self.assertEqual(caio.wait("wrong-piece", file=other["file"])["count"], number)
            self.assertEqual(caio.wait("failed", file=other["file"])["why"], "nobody-has-it")
        right = ana.has("right.bin", self.data(MB))
        caio.fetch(right, ana)
        self.assertEqual(caio.wait("failed", file=right["file"])["why"], "nobody-has-it")
        bia.fetch(right, ana)
        bia.wait("whole", file=right["file"])

    def test_a_stranger_gets_nothing(self):
        ana, _ = self.team("ana", "bia")
        file = ana.has("a.bin", self.data(5 * MB))
        eva = self.link("eva").open(addresses=ana.address())
        chain = [eva.sign("make", person="eva", name="Eva", pc="E")]
        eva.members(chain)
        eva.members([*chain, eva.sign("add", key=ana.id, person="ana", name="Ana", pc="A")])
        self.assertEqual(eva.wait("failed", what="call", id=ana.id)["why"], "not-a-member")
        eva.fetch(file, ana)
        told = eva.quiet(4) + ana.quiet()
        self.assertFalse([line for line in told if line["is"] in ("piece-count", "whole", "gave", "is-on")], told)
        self.assertFalse(eva.part(file).exists())
        eva.say("stop", file=file["file"])
        self.assertEqual(eva.wait("failed", what="fetch")["why"], "stopped")

    def test_taken_out_in_the_middle(self):
        self.slow("ana")
        ana, bia = self.team("ana", "bia")
        ana.say("limit", upload=10 * MB)
        data = self.data(60 * MB)
        file = ana.has("a.bin", data)
        bia.fetch(file, ana)
        bia.until_it_has(file, 10)
        self.change(ana, "remove", key=bia.id)
        self.assertEqual(ana.wait("is-off")["why"], "taken-out")
        self.assertLess(ana.wait("gave", id=bia.id)["pieces"], 40)
        bia.wait("is-off", id=ana.id)
        bia.quiet(1)
        told = bia.quiet(3)
        self.assertFalse([line for line in told if line["is"] in ("piece-count", "whole")], told)

    # Who may have it.

    def refused(self, pc, file, *givers):
        """It gets nothing, and hears what it hears of a file that nobody has."""
        told = []
        for asked in (file, {"file": "ab" * 32, "size": file["size"]}):
            pc.fetch(asked, *givers)
            self.assertEqual({pc.wait("gone", 2, file=asked["file"])["id"] for _ in givers}, {one.id for one in givers})
            failed = pc.wait("failed", file=asked["file"])
            told.append({key: value for key, value in failed.items() if key not in ("file", "part", "at")})
            self.assertFalse(pc.part(asked).exists())
        self.assertEqual(told[0], told[1])
        self.assertEqual(told[0]["why"], "nobody-has-it")

    def test_only_for_some(self):
        self.slow("ana")
        ana, bia, caio = self.team("ana", "bia", "caio")
        ana.say("limit", upload=10 * MB)
        data = self.data(30 * MB + 1)
        file = ana.has("a.bin", data, to=[bia.id])
        self.refused(caio, file, ana)
        bia.fetch(file, ana, to=[ana.id])
        bia.until_it_has(file, 5)
        self.refused(caio, file, ana, bia)
        said = bia.whole(file, data)
        self.assertEqual(said["from"], {ana.id: count(data)})
        self.refused(caio, file, ana, bia)
        # One more place, for others: each of them counts.
        place = ana.path("b.bin")
        place.write_bytes(data)
        ana.offer(file, place, to=[])
        self.refused(caio, file, ana)
        # The file of the download is for another one now.
        bia.offer(file, bia.part(file), to=[caio.id])
        caio.fetch(file, bia)
        caio.whole(file, data)
        self.assertFalse([line for line in ana.quiet() if line["is"] == "gave" and line["id"] == caio.id])

    def test_not_for_it_any_more_in_the_middle(self):
        self.slow("ana")
        ana, bia, caio, davi = self.team("ana", "bia", "caio", "davi")
        ana.say("limit", upload=16 * MB)
        data = self.data(80 * MB)
        file = ana.has("a.bin", data, to=[bia.id, caio.id])
        bia.fetch(file, ana)
        caio.fetch(file, ana)
        davi.fetch(file, caio)
        for one in (bia, davi):
            one.until_it_has(file, 5)
        ana.offer(file, ana.path("a.bin"), to=[caio.id])
        caio.offer(file, caio.part(file), to=[])
        for one, giver in ((bia, ana), (davi, caio)):
            self.assertEqual(one.wait("gone", 2, file=file["file"])["id"], giver.id)
            self.assertEqual(one.wait("failed", file=file["file"])["why"], "nobody-has-it")
            one.quiet()
            self.assertLess(giver.wait("gave", id=one.id)["pieces"], 60)
        caio.whole(file, data)
        for one in (bia, davi):
            self.assertFalse([line for line in one.quiet() if line["is"] in ("piece-count", "whole")])

    def test_for_a_project_and_for_lending_at_once(self):
        self.slow("ana")
        ana, bia, caio = self.team("ana", "bia", "caio")
        ana.say("limit", upload=20 * MB)
        data = self.data(30 * MB)
        file = ana.has("a.bin", data)
        lent, third = bia.path("lent.part"), bia.path("third.part")
        bia.fetch(file, ana)
        for part in (lent, third):
            bia.fetch(file, ana, part=str(part), to=[])
        bia.wait("piece-count", part=str(third))
        bia.say("stop", file=file["file"], part=str(third))
        self.assertEqual(bia.wait("failed", file=file["file"], part=str(third))["why"], "stopped")
        for part in (lent, bia.part(file)):
            bia.wait("whole", file=file["file"], part=str(part))
            self.assertEqual(part.read_bytes(), data)
        caio.fetch(file, bia)
        caio.whole(file, data)
        caio.part(file).unlink()
        caio.say("withdraw", file=file["file"], path=str(caio.part(file)))
        # Only the lent one is left.
        bia.say("withdraw", file=file["file"], path=str(bia.part(file)))
        self.refused(caio, file, bia)

    # The other cases.

    def test_a_silent_giver_does_not_hold_up_the_end(self):
        self.checks["ana"] = {"gives": 3}
        ana, bia, caio = self.team("ana", "bia", "caio")
        data = self.data(40 * MB)
        for one in (ana, bia):
            file = one.has("a.bin", data)
        begin = time.perf_counter()
        caio.fetch(file, ana, bia)
        said = caio.whole(file, data)
        self.assertEqual(said["from"][ana.id], 3)
        self.assertLess(time.perf_counter() - begin, 8)

    def test_equal_pieces_of_an_older_version(self):
        ana, bia = self.team("ana", "bia")
        old = self.data(30 * MB + 5)
        new = bytearray(old + self.data(2 * MB))
        new[7 * MB + 3] ^= 1
        file = ana.has("a.bin", bytes(new))
        place = bia.path("a.bin")
        place.write_bytes(old)
        bia.fetch(file, ana, old=str(place))
        said = bia.whole(file, bytes(new))
        # 29 of the 30 whole ones. The last one of the old file was shorter.
        self.assertEqual((said["had"], said["from"]), (29, {ana.id: 4}))
        self.assertEqual(place.read_bytes(), old)

    def test_a_file_that_changed_is_gone(self):
        ana, bia = self.team("ana", "bia")
        file = ana.has("a.bin", self.data(3 * MB))
        place = ana.path("a.bin")
        place.write_bytes(self.data(3 * MB))
        bia.fetch(file, ana)
        self.assertEqual(ana.wait("gone", file=file["file"])["path"], str(place))
        self.assertEqual(bia.wait("gone", file=file["file"])["id"], ana.id)
        self.assertEqual(bia.wait("failed", file=file["file"])["why"], "nobody-has-it")
        # Not offered, withdrawn, and not there.
        withdrawn = ana.has("b.bin", self.data(MB))
        ana.say("withdraw", file=withdrawn["file"], path=str(ana.path("b.bin")))
        ana.offer(file, ana.path("nothing.bin"))
        for file in (withdrawn, {"file": "ab" * 32, "size": 5}):
            bia.fetch(file, ana)
            self.assertEqual(bia.wait("failed", file=file["file"])["why"], "nobody-has-it")
        ana.say("hash", path=str(ana.path("nothing.bin")))
        self.assertEqual(ana.wait("failed", what="hash")["why"], "not-found")
        ana.say("hash", path=str(WORK))
        self.assertIn(ana.wait("failed", what="hash")["why"], ("no-file", "no-access"))

    def test_a_size_that_is_not_right_takes_no_disk(self):
        ana, bia = self.team("ana", "bia")
        file = ana.has("a.bin", self.data(3 * MB))
        for size in (3 * MB - 1, 900_000 * MB):
            wrong = {**file, "size": size}
            bia.fetch(wrong, ana)
            self.assertEqual(bia.wait("failed", file=file["file"])["why"], "nobody-has-it")
            self.assertFalse(bia.part(file).exists())
        bia.fetch({**file, "size": 2**63}, ana)
        self.assertEqual(bia.wait("failed", file=file["file"])["why"], "too-large")
        bia.fetch({"file": "ab" * 32, "size": 0}, ana)
        self.assertEqual(bia.wait("failed")["why"], "not-this-size")
        self.assertLess(max(most_memory(bia)), 100)
        for line in (b'{"do": "hash", "path": "a.bin"}', b'{"do": "offer", "file": "ab", "path": "C:/a"}', b'{"do": "limit", "upload": -1}', b'{"do": "stop"}', b'{"do": "fetch", "file": 1}',
                     b'{"do": "offer", "file": "%s", "path": "C:/a", "to": null}' % (b"ab" * 32), b'{"do": "offer", "file": "%s", "path": "C:/a", "to": ["a"]}' % (b"ab" * 32)):
            bia.raw(line)
            self.assertTrue(bia.wait("bad-command")["why"].startswith("bad-"))

    def test_the_upload_limit_is_only_for_outside(self):
        self.slow("ana")
        ana, bia, caio = self.team("ana", "bia", "caio")
        ana.say("limit", upload=10 * MB)
        bia.say("limit", upload=10 * MB)
        data = self.data(40 * MB)
        seconds = {}
        for giver in (ana, bia):
            file = giver.has("a.bin", data)
            begin = time.perf_counter()
            caio.fetch(file, giver)
            caio.whole(file, data)
            seconds[giver.name] = time.perf_counter() - begin
            caio.part(file).unlink()
        print(f"\n40 MB with a limit of 10 MB/s: {seconds['ana']:.1f} s to outside, {seconds['bia']:.1f} s in the house")
        self.assertTrue(3.7 < seconds["ana"] < 6, seconds)
        self.assertLess(seconds["bia"], 2)

    def test_who_got_it_gives_it(self):
        ana, bia, caio = self.team("ana", "bia", "caio")
        data = self.data(10 * MB + 7)
        file = ana.has("a.bin", data)
        bia.fetch(file, ana)
        bia.whole(file, data)
        ana.stop()
        # The .part is offered by itself, also while the host moves it.
        place = bia.path("moved.bin")
        os.replace(bia.part(file), place)
        caio.fetch(file, bia)
        time.sleep(0.3)
        bia.offer(file, place)
        caio.whole(file, data)
        self.assertFalse([line for line in bia.quiet() if line["is"] == "gone"])
        # After a new start the list is not known, and it is read again for the first one that asks.
        network = self.network(bia)
        bia.stop()
        again = self.link("bia", bia.key).open(network=network, addresses=caio.address())
        again.members(self.chain)
        again.wait_on(caio)
        again.offer(file, place)
        caio.part(file).unlink()
        caio.say("withdraw", file=file["file"], path=str(caio.part(file)))
        caio.fetch(file, again)
        caio.whole(file, data)

    def test_many_small_files(self):
        ana, bia, caio = self.team("ana", "bia", "caio")
        files = []
        for number in range(200):
            data = self.data(number if number < 50 else self.random.choice((900, 70_000, MB + 1)))
            files.append((ana.has(f"{number}.bin", data), data))
            path = bia.path(f"{number}.bin")
            path.write_bytes(data)
            bia.offer(files[-1][0], path)
        begin = time.perf_counter()
        for file, _ in files:
            caio.fetch(file, ana, bia)
        for file, data in files:
            caio.whole(file, data)
        print(f"\n200 small files in {time.perf_counter() - begin:.1f} s")

    def test_a_download_that_begins_late(self):
        """Its clock was there before it looked who gives: that is not a file that nobody has."""
        self.checks["bia"] = {"beginsLate": 20}
        ana, bia = self.team("ana", "bia")
        files = [(ana.has(f"{number}.bin", data), data) for number, data in enumerate(map(self.data, range(900, 920)))]
        for file, _ in files:
            bia.fetch(file, ana)
        for file, data in files:
            bia.whole(file, data)
        self.assertEqual([line for line in bia.seen if '"failed"' in line], [])

    def test_through_the_server(self):
        relay = Relay(self)
        for name in ("ana", "bia"):
            self.checks[name] = {"relayOnly": True}
        ana = self.link("ana").open(relay=relay.url)
        self.chain = [ana.sign("make", person="ana", name="Ana", pc="A")]
        ana.members(self.chain)
        ana.wait("relay", on=True)
        bia = self.link("bia").open(network=self.network(ana), relay=relay.url)
        self.change(ana, "add", key=bia.id, person="bia", name="Bia", pc="B")
        bia.members(self.chain)
        self.assertEqual(bia.wait("is-on", id=ana.id)["way"], "relay")
        ana.say("limit", upload=0)
        data = self.data(30 * MB)
        file = ana.has("a.bin", data)
        bia.fetch(file, ana)
        bia.whole(file, data)


if __name__ == "__main__":
    for program in (LINK, RELAY):
        if not program.is_file():
            raise SystemExit(__doc__)
    WORK.mkdir(parents=True)
    base.WORK = WORK
    try:
        unittest.main()
    finally:
        shutil.rmtree(WORK, ignore_errors=True)
