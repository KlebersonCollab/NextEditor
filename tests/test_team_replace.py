"""A finished file takes the place of an asset, and what was there is never lost: src/nexthost/team/replace.cpp, without the host."""

from concurrent.futures import ThreadPoolExecutor
import ctypes
from ctypes import wintypes
import msvcrt
import os
from pathlib import Path
import stat
import struct
import subprocess
import sys
import threading
import unittest
import uuid

from editor import FOLDERS, ROOT, remove

sys.path.insert(0, str(ROOT / "scripts"))
from tools import find_zig

SOURCE, PROBE = "src/nexthost/team/replace.cpp", "tests/team_replace_probe.cpp"
FLAGS = ["-target", "x86_64-windows-gnu", "-std=c++23", "-O1","-DUNICODE", "-D_UNICODE", "-DNOMINMAX", "-DWIN32_LEAN_AND_MEAN", "-DNEXT_TEAM_STEPS", "-Isrc"]
LIBRARIES = ["-luser32", "-lshell32", "-lole32", "-lrstrtmgr"]
BUILT = FOLDERS / f"team-replace-{os.getpid()}"
OLD, NEW, SAVED = b"old" * 1000, b"new" * 2000, b"saved meanwhile"
CHANGED = "Somebody put another file there meanwhile"
READ, WRITE, DELETE = 0x80000000, 0x40000000, 0x00010000  # the accesses of CreateFileW
SHARES_READ, SHARES_WRITE, SHARES_DELETE = 1, 2, 4
SHARES_ALL = SHARES_READ | SHARES_WRITE | SHARES_DELETE

KERNEL = ctypes.WinDLL("kernel32", use_last_error=True)
KERNEL.CreateFileW.restype = wintypes.HANDLE
KERNEL.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
KERNEL.CloseHandle.argtypes = [wintypes.HANDLE]
KERNEL.DeviceIoControl.argtypes = [wintypes.HANDLE, wintypes.DWORD, ctypes.c_char_p, wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p]


def zig(*arguments):
    made = subprocess.run([find_zig(), "c++", *map(str, arguments)], cwd=ROOT, capture_output=True, encoding="utf-8", errors="replace")
    if made.returncode:
        raise RuntimeError("the program of this test was not built:\n" + made.stderr[:3000])


def build(name, *changes):
    """The program, with parts of the library written in another way."""
    text = (ROOT / SOURCE).read_text(encoding="utf-8")
    for old, new in changes:
        if text.count(old) != 1:
            raise RuntimeError(f"{name}: the part is written in another way now: {old}")
        text = text.replace(old, new)
    file = BUILT / f"{name}.cpp"
    file.write_text(text, encoding="utf-8")
    zig(file, BUILT / "probe.o", *FLAGS, *LIBRARIES, "-o", BUILT / f"{name}.exe")
    return f"{name}.exe"


def setUpModule():
    BUILT.mkdir(parents=True, exist_ok=True)
    zig("-c", PROBE, *FLAGS, "-o", BUILT / "probe.o")
    build("whole")


def tearDownModule():
    remove(BUILT)


class Opened:
    """A file that this program has open, as the programs of the person do."""

    def __init__(self, path, access, shares, flags=0):
        self.handle = KERNEL.CreateFileW(str(path), access, shares, None, 3, flags, None)
        if self.handle == wintypes.HANDLE(-1).value:
            raise ctypes.WinError(ctypes.get_last_error())

    def __enter__(self):
        return self

    def __exit__(self, *_):
        KERNEL.CloseHandle(self.handle)


def read(file):
    """What `open` of Python cannot while the program holds it, as it does not let others delete."""
    with open(msvcrt.open_osfhandle(Opened(file, READ, SHARES_ALL).handle, os.O_RDONLY), "rb") as content:
        return content.read()


def make_junction(link, target):
    subprocess.run(["cmd", "/c", "mklink", "/J", str(link), str(target)], check=True, capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW)


def turn_into_junction(folder, target):
    """The same folder is a link from now on, also for who has it open."""
    there, shown = f"\\??\\{target}".encode("utf-16-le"), str(target).encode("utf-16-le")
    paths = there + b"\0\0" + shown + b"\0\0"
    data = struct.pack("<HHHH", 0, len(there), len(there) + 2, len(shown)) + paths
    data = struct.pack("<IHH", 0xA0000003, len(data), 0) + data
    with Opened(folder, WRITE, SHARES_ALL, 0x02200000) as opened:
        if not KERNEL.DeviceIoControl(opened.handle, 0x900A4, data, len(data), None, 0, ctypes.byref(wintypes.DWORD()), None):
            raise ctypes.WinError(ctypes.get_last_error())


class Place:
    def __init__(self, probe, project, path):
        self.program = subprocess.Popen([BUILT / probe, project, path], stdin=subprocess.PIPE, stdout=subprocess.PIPE, encoding="utf-8", creationflags=subprocess.CREATE_NO_WINDOW)
        self.limit = threading.Timer(60, self.program.kill)
        self.limit.start()

    def tell(self, *words):
        self.program.stdin.write("\t".join(map(str, words)) + "\n")
        self.program.stdin.flush()

    def hear(self):
        return self.program.stdout.readline().rstrip("\n")

    def ask(self, *words):
        self.tell(*words)
        return self.hear()

    def close(self):
        self.limit.cancel()
        self.program.stdin.close()
        self.program.stdout.close()
        self.program.wait(20)


class Replace(unittest.TestCase):
    probe = "whole.exe"

    def setUp(self):
        self.place = BUILT / uuid.uuid4().hex[:8]
        self.project, self.bin, self.outside = (self.place / name for name in ("project", "bin", "outside"))
        for folder in (self.project / ".next-team", self.bin, self.outside):
            folder.mkdir(parents=True)
        self.addCleanup(remove, self.place)
        self.new = self.finished()

    def finished(self, name="new", content=NEW):
        file = self.project / ".next-team" / name
        file.write_bytes(content)
        return file

    def old(self, path="art/a.png", content=OLD):
        file = self.project / path
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_bytes(content)
        return file

    def at(self, path="art/a.png"):
        place = Place(self.probe, self.project, path)
        self.addCleanup(place.close)
        return place

    def files(self, folder=None):
        """All that is in the project, without the finished file."""
        folder = folder or self.project
        return {each.relative_to(folder).as_posix(): read(each) for each in folder.rglob("*") if each.is_file() and ".next-team" not in each.parts}

    def assertNothingDone(self, files):
        self.assertEqual(self.files(), files)
        self.assertEqual(self.new.read_bytes(), NEW)
        self.assertEqual(self.files(self.bin), {})
        self.assertEqual(self.files(self.outside), {})

    def test_free_place(self):
        for path in ("a.png", "art/trees/oak/a.png"):
            place = self.at(path)
            self.assertEqual(place.ask("hold"), "free")
            self.assertEqual(place.ask("put", self.finished()), "ok")
            self.assertEqual(self.files()[path], NEW)
        self.assertFalse(self.new.exists())
        self.assertEqual(place.ask("hold"), "file")  # the same one goes on with what it put

    def test_folders_that_somebody_made_meanwhile(self):
        place = self.at("art/trees/a.png")
        self.assertEqual(place.ask("hold"), "free")
        (self.project / "art/trees").mkdir(parents=True)
        self.assertEqual(place.ask("put", self.new), "ok")
        self.assertEqual(self.files(), {"art/trees/a.png": NEW})

    def test_replaces(self):
        self.old()
        place = self.at()
        self.assertEqual(place.ask("hold"), "file")
        self.assertEqual(place.ask("put", self.new), "ok")
        self.assertEqual(self.files(), {"art/a.png": NEW})
        self.assertFalse(self.new.exists())

    def test_only_what_is_held(self):
        self.old()
        place = self.at()
        self.assertEqual(place.ask("put", self.new), "The place is not held")
        place.ask("hold")
        place.ask("let")
        self.assertEqual(place.ask("put", self.new), "The place is not held")
        place.ask("hold")
        self.assertEqual(place.ask("put", self.outside), "The finished file is not a file")
        self.assertIn("code 2", place.ask("put", self.outside / "nothing"))
        self.assertNothingDone({"art/a.png": OLD})
        self.assertEqual(place.ask("put", self.new), "ok")  # it is held all the time

    def test_bin(self):
        self.old()
        place = self.at()
        place.ask("hold")
        self.assertEqual(place.ask("put", self.new, self.bin), "ok")
        self.assertEqual(self.files(), {"art/a.png": NEW})
        self.assertEqual(self.files(self.bin), {"a (mine).png": OLD})

    def test_bin_leaves_a_file_with_that_name(self):
        self.old()
        self.old("art/a (mine).png", SAVED)
        place = self.at()
        place.ask("hold")
        self.assertEqual(place.ask("put", self.new, self.bin), "ok")
        self.assertEqual(self.files(), {"art/a.png": NEW, "art/a (mine).png": SAVED})
        self.assertEqual(self.files(self.bin), {"a (mine 2).png": OLD})

    def test_bin_that_does_not_take_it(self):
        for mode in (stat.S_IWRITE, stat.S_IREAD):
            if (self.project / "art/a.png").exists():
                os.chmod(self.project / "art/a.png", stat.S_IWRITE)
            os.chmod(self.old(), mode)
            place = self.at()
            for bin, problem in (("refuses", "the bin is full"), ("forgets", "The bin did not take the file")):
                place.ask("hold")
                self.assertEqual(place.ask("put", self.new, bin), problem)
                self.assertNothingDone({"art/a.png": OLD})
            place.ask("let")

    def in_recycle_bin(self, name):
        """The two files that Windows keeps of each: $I with the path, $R with the content."""
        found = []
        for folder in Path(self.place.drive + "/$Recycle.Bin").glob("S-1-*"):
            try:
                abouts = list(folder.glob("$I*"))
            except OSError:
                continue  # of another person
            for about in abouts:
                try:
                    if name.encode("utf-16-le") in about.read_bytes():
                        found.append((about, about.with_name("$R" + about.name[2:])))
                except OSError:
                    continue
        return found

    def test_true_recycle_bin(self):
        name = uuid.uuid4().hex
        self.old(f"art/{name}.png", b"few")

        def take_out():
            for both in self.in_recycle_bin(name):
                for each in both:
                    each.unlink(missing_ok=True)

        self.addCleanup(take_out)
        place = self.at(f"art/{name}.png")
        place.ask("hold")
        self.assertEqual(place.ask("put", self.new, "recycle"), "ok")
        self.assertEqual(self.files(), {f"art/{name}.png": NEW})
        ((_, content),) = self.in_recycle_bin(name)
        self.assertEqual(content.read_bytes(), b"few")
        take_out()
        self.assertEqual(self.in_recycle_bin(name), [])

    def test_disk_without_a_bin(self):
        if self.probe == "whole.exe":
            self.probe = build("no bin", NO_BIN)
        self.old()
        place = self.at()
        place.ask("hold")
        self.assertEqual(place.ask("put", self.new, "recycle"), "There is no Recycle Bin that takes it")
        self.assertNothingDone({"art/a.png": OLD})

    def test_link_on_the_way(self):
        (self.outside / "trees").mkdir()
        make_junction(self.project / "art", self.outside)
        for path in ("art/a.png", "art/trees/a.png"):
            place = self.at(path)
            self.assertEqual(place.ask("hold"), "refused: The folder art is a link to somewhere else")
            self.assertEqual(place.ask("put", self.new), "The place is not held")
        self.assertNothingDone({})

    def test_link_at_the_place(self):
        (self.project / "art").mkdir()
        make_junction(self.project / "art/a.png", self.outside)
        self.assertEqual(self.at().ask("hold"), "refused: There is a link to somewhere else")
        (self.project / "art/b.png").mkdir()
        self.assertEqual(self.at("art/b.png").ask("hold"), "refused: There is a folder with this name")
        self.old("art/c")
        self.assertEqual(self.at("art/c/a.png").ask("hold"), "refused: c is a file, and a folder is needed there")
        self.assertNothingDone({"art/c": OLD})

    def test_folder_of_the_project_behind_a_link(self):
        self.old()
        make_junction(self.place / "link", self.project)
        place = Place(self.probe, self.place / "link", "art/a.png")
        self.addCleanup(place.close)
        self.assertEqual(place.ask("hold"), "file")
        self.assertEqual(place.ask("put", self.new), "ok")
        self.assertEqual(self.files(), {"art/a.png": NEW})

    def test_link_that_comes_after_hold(self):
        place = self.at()
        self.assertEqual(place.ask("hold"), "free")
        make_junction(self.project / "art", self.outside)
        self.assertEqual(place.ask("put", self.new), "The folder art is a link to somewhere else")
        self.assertNothingDone({})

    def test_held_folder_stays_where_it_is(self):
        (self.project / "art").mkdir()
        place = self.at()
        self.assertEqual(place.ask("hold"), "free")
        with self.assertRaises(PermissionError, msg="the folder went away"):
            os.rename(self.project / "art", self.project / "other")
        with self.assertRaises(PermissionError, msg="the folder was deleted"):
            os.rmdir(self.project / "art")
        place.ask("let")
        os.rmdir(self.project / "art")

    def test_held_folder_becomes_a_link(self):
        (self.project / "art").mkdir()
        place = self.at()
        self.assertEqual(place.ask("hold"), "free")
        turn_into_junction(self.project / "art", self.outside)
        self.assertEqual(place.ask("put", self.new), "The folder art is a link to somewhere else")
        self.assertNothingDone({})

    def test_open_in_a_program(self):
        file = self.old()
        place = self.at()
        for access, shares in ((READ | WRITE, SHARES_ALL), (READ, SHARES_READ | SHARES_WRITE), (READ, 0)):
            with Opened(file, access, shares):
                self.assertRegex(place.ask("hold"), r"^open: python[\w.]*\.exe$")
                self.assertEqual(place.ask("put", self.new), "The place is not held")
            self.assertNothingDone({"art/a.png": OLD})
        self.assertEqual(place.ask("hold"), "file")
        self.assertEqual(place.ask("put", self.new), "ok")
        self.assertEqual(self.files(), {"art/a.png": NEW})

    def test_who_only_reads_is_no_hindrance(self):
        file = self.old()
        place = self.at()
        with Opened(file, READ, SHARES_ALL):
            self.assertEqual(place.ask("hold"), "file")
            self.assertEqual(place.ask("put", self.new), "ok")
            self.assertEqual(self.files(), {"art/a.png": NEW})

    def test_nobody_writes_while_it_is_held(self):
        file = self.old()
        place = self.at()
        place.ask("hold")
        with self.assertRaises(PermissionError, msg="it was written"), Opened(file, WRITE, SHARES_ALL):
            pass
        self.assertEqual(read(file), OLD)  # as nextlink does meanwhile
        place.ask("let")
        file.write_bytes(SAVED)
        self.assertEqual(file.read_bytes(), SAVED)

    def save(self, file):
        """As most programs do: a new file beside it, which then takes its name."""
        beside = self.outside / "saved"
        beside.write_bytes(SAVED)
        os.rename(file, self.outside / "before")
        os.rename(beside, file)
        (self.outside / "before").unlink()

    def test_saved_after_hold(self):
        file = self.old()
        place = self.at()
        for bin in ((), (self.bin,)):
            place.ask("hold")
            self.save(file)
            self.assertEqual(place.ask("put", self.new, *bin), CHANGED)
            self.assertNothingDone({"art/a.png": SAVED})
        place.ask("hold")
        file.rename(self.outside / "moved")
        self.assertEqual(place.ask("put", self.new), CHANGED)
        (self.outside / "moved").unlink()
        self.assertNothingDone({})

    def test_saved_while_the_bin_works(self):
        file = self.old()
        place = self.at()
        place.ask("hold")
        place.ask("stop", "second name")
        self.assertEqual(place.ask("put", self.new, self.bin), "at second name")
        self.save(file)
        self.assertEqual(place.ask("go"), CHANGED)
        self.assertEqual(self.files(), {"art/a.png": SAVED})
        self.assertEqual(self.files(self.bin), {"a (mine).png": OLD})
        self.assertEqual(self.new.read_bytes(), NEW)

    def test_read_only(self):
        for bin in ((), (self.bin,)):
            file = self.old()
            os.chmod(file, stat.S_IREAD)
            place = self.at()
            self.assertEqual(place.ask("hold"), "file")
            self.assertEqual(place.ask("put", self.finished(), *bin), "ok")
            self.assertEqual(self.files(), {"art/a.png": NEW})
        self.assertEqual(self.files(self.bin), {"a (mine).png": OLD})

    def test_names(self):
        long = "/".join(["folder-with-a-long-name"] * 4)
        long += "/" + "x" * (240 - len(str(self.project)) - len(long) - 6) + ".png"
        self.assertEqual(len(str(self.project / long)), 240)
        for path in ("árvores/木 дерево 🌳.png", "no extension", "art/.hidden", "a. b/c.d.png", long):
            for content in (None, OLD):
                place = self.at(path)
                self.assertEqual(place.ask("hold"), "file" if content else "free", path)
                self.assertEqual(place.ask("put", self.finished(), *([self.bin] if content else [])), "ok", path)
                self.assertEqual(self.files()[path], NEW)
        self.assertEqual(len(self.files()), 5)
        self.assertEqual(len(self.files(self.bin)), 5)

    def test_open_with_a_long_name(self):
        name = "木" * 100 + ".png"
        with Opened(self.old(name), READ, SHARES_READ):
            self.assertRegex(self.at(name).ask("hold"), r"^open: python")

    def test_letters_that_differ_by_case(self):
        self.old("Art/Oak.PNG")
        place = self.at("art/oak.png")
        self.assertEqual(place.ask("hold"), "file")
        self.assertEqual(place.ask("put", self.new, self.bin), "ok")
        self.assertEqual(self.files(), {"Art/oak.png": NEW})
        self.assertEqual(self.files(self.bin), {"oak (mine).png": OLD})

    def test_killed_at_each_step(self):
        steps = ("begun", "folders", "second name", "bin", "renamed")
        for was, bin, at in ((False, False, (0, 1, 4)), (True, False, (0, 1, 4)), (True, True, range(5))):
            for step in (steps[each] for each in at):
                with self.subTest(was=was, bin=bin, step=step):
                    remove(self.project / "art")
                    remove(self.bin)
                    self.bin.mkdir()
                    self.new = self.finished()
                    if was:
                        self.old()
                    place = self.at()
                    place.ask("hold")
                    place.ask("die", step)
                    self.assertEqual(place.ask("put", self.new, *([self.bin] if bin else [])), "", "it was not killed")
                    self.assertEqual(place.program.wait(20), 9)
                    there = self.files().get("art/a.png")
                    self.assertEqual(there, NEW if step == "renamed" else OLD if was else None)
                    self.assertNotEqual(self.new.exists(), there == NEW, "the finished file is lost")
                    if bin:
                        kept = [*self.files().values(), *self.files(self.bin).values()]
                        self.assertIn(OLD, kept)
                    if there != NEW:  # the next start does it again
                        place = self.at()
                        self.assertEqual(place.ask("hold"), "file" if was else "free")
                        self.assertEqual(place.ask("put", self.new, *([self.place / "outside"] if bin else [])), "ok")
                        self.assertEqual(self.files()["art/a.png"], NEW)
                        remove(self.outside)
                        self.outside.mkdir()

    def test_two_at_once(self):
        self.old()
        first, second = self.at(), self.at()
        other = self.finished("other", SAVED)
        self.assertEqual(first.ask("hold"), "file")
        self.assertTrue(second.ask("hold").startswith("open: "))
        self.assertEqual(first.ask("put", self.new), "ok")
        self.assertEqual(second.ask("hold"), "file")
        self.assertEqual(second.ask("put", other), "ok")
        self.assertEqual(self.files(), {"art/a.png": SAVED})

    def test_two_at_once_in_a_free_place(self):
        first, second = self.at(), self.at()
        other = self.finished("other", SAVED)
        self.assertEqual([first.ask("hold"), second.ask("hold")], ["free", "free"])
        self.assertEqual(first.ask("put", self.new), "ok")
        self.assertEqual(second.ask("put", other), CHANGED)
        self.assertEqual(self.files(), {"art/a.png": NEW})
        self.assertEqual(other.read_bytes(), SAVED)

    def test_two_in_the_same_moment(self):
        both = [self.at(), self.at()]
        for turn in range(100):
            files = [self.finished(f"{turn}-{each}", b"%d" % each) for each in range(2)]
            if turn % 2:
                (self.project / "art/a.png").unlink()
            held = [place.ask("hold") for place in both]
            self.assertEqual(held[0], "free" if turn % 2 else "file" if turn else "free")
            for place, file in zip(both, files, strict=True):
                place.tell("put", file)
            said = [place.hear() for place in both]
            self.assertEqual(said.count("ok"), 1, said)
            winner = said.index("ok")
            self.assertEqual(self.files(), {"art/a.png": b"%d" % winner})
            self.assertEqual([file.exists() for file in files], [winner == 1, winner == 0])

    def test_disk_with_the_older_rename_only(self):
        """As a USB stick, which has no second names of a file either."""
        if self.probe == "whole.exe":
            self.probe = build("older rename", OLDER_RENAME, ONE_NAME)
        for mode in (None, stat.S_IWRITE, stat.S_IREAD):
            if mode:
                self.old()
                os.chmod(self.project / "art/a.png", mode)
            place = self.at()
            self.assertEqual(place.ask("hold"), "file" if mode else "free")
            self.assertEqual(place.ask("put", self.finished(), *([self.bin] if mode == stat.S_IWRITE else [])), "ok")
            self.assertEqual(self.files(), {"art/a.png": NEW})
        self.assertEqual(self.files(self.bin), {"a (mine).png": OLD})
        remove(self.project / "art")
        self.finished()
        self.test_two_at_once_in_a_free_place()

    def test_removed(self):
        for mode in (stat.S_IWRITE, stat.S_IREAD):
            file = self.old()
            os.chmod(file, mode)
            place = self.at()
            self.assertEqual(place.ask("remove", self.bin), "The place is not held")
            self.assertEqual(place.ask("hold"), "file")
            for bin, problem in (("refuses", "the bin is full"), ("forgets", "The bin did not take the file")):
                self.assertEqual(place.ask("remove", bin), problem)
                self.assertNothingDone({"art/a.png": OLD})
            os.chmod(file, mode)  # the name for the bin that was taken away again made it writable
            with Opened(file, READ, SHARES_ALL):  # the name is free at once all the same
                self.assertEqual(place.ask("remove", self.bin), "ok")
                self.assertEqual(list(file.parent.iterdir()), [])
            self.assertEqual(self.files(self.bin), {"a (mine).png": OLD})
            self.assertEqual(place.ask("hold"), "free")
            self.assertEqual(place.ask("remove", self.bin), "The place is not held")
            os.chmod(self.bin / "a (mine).png", stat.S_IWRITE)
            (self.bin / "a (mine).png").unlink()

    def test_saved_before_it_is_removed(self):
        file = self.old()
        place = self.at()
        place.ask("hold")
        self.save(file)
        self.assertEqual(place.ask("remove", self.bin), CHANGED)
        self.assertNothingDone({"art/a.png": SAVED})
        file.write_bytes(OLD)
        place.ask("hold")
        place.ask("stop", "second name")
        self.assertEqual(place.ask("remove", self.bin), "at second name")
        self.save(file)
        self.assertEqual(place.ask("go"), CHANGED)
        self.assertEqual(self.files(), {"art/a.png": SAVED})
        self.assertEqual(self.files(self.bin), {"a (mine).png": OLD})

    def test_removed_from_an_older_disk(self):
        if self.probe == "whole.exe":
            self.probe = build("older delete", OLDER_DELETE, ONE_NAME)
        os.chmod(self.old(), stat.S_IREAD)
        place = self.at()
        place.ask("hold")
        self.assertEqual(place.ask("remove", self.bin), "ok")
        self.assertEqual((self.files(), self.files(self.bin)), ({}, {"a (mine).png": OLD}))

    def test_killed_while_it_is_removed(self):
        for step in ("second name", "bin", "deleted"):
            with self.subTest(step):
                remove(self.bin)
                self.bin.mkdir()
                self.old()
                place = self.at()
                place.ask("hold")
                place.ask("die", step)
                self.assertEqual(place.ask("remove", self.bin), "", "it was not killed")
                self.assertEqual(place.program.wait(20), 9)
                self.assertEqual("art/a.png" in self.files(), step != "deleted")
                self.assertEqual({*self.files().values(), *self.files(self.bin).values()}, {OLD})
                for file in (self.project / "art").iterdir():
                    file.unlink()


NO_BIN = ("FOF_ALLOWUNDO | ", "")
OLDER_RENAME = ("finished, FileRenameInfoEx,", "finished, static_cast<FILE_INFO_BY_HANDLE_CLASS>(99),")
OLDER_DELETE = ("get(), FileDispositionInfoEx,", "get(), static_cast<FILE_INFO_BY_HANDLE_CLASS>(99),")
ONE_NAME = ("if (CreateHardLinkW(", "if (SetLastError(ERROR_INVALID_FUNCTION); false && CreateHardLinkW(")
LINK_ON_THE_WAY ='if (IsLink(about)) return Refuse(Is::kRefused, std::format("The folder'
# Each guard of the library in another way, and the test that sees it
GUARDS = {
    "nobody writes": ("test_nobody_writes_while_it_is_held", ("DELETE, FILE_SHARE_READ | FILE_SHARE_DELETE)", "DELETE, kShareAll)")),
    "who writes is seen": ("test_open_in_a_program", ("DELETE, FILE_SHARE_READ | FILE_SHARE_DELETE)", "DELETE, kShareAll)")),
    "open is no refusal": ("test_open_in_a_program", ('Refuse(code == ERROR_SHARING_VIOLATION ? Is::kOpen : Is::kRefused, WithCode("The file', 'Refuse(Is::kRefused, WithCode("The file')),
    "folders stay": ("test_held_folder_stays_where_it_is", ("kShare = FILE_SHARE_READ | FILE_SHARE_WRITE;", "kShare = kShareAll;")),
    "folders stay by the access": ("test_held_folder_stays_where_it_is", ("kAccess = FILE_LIST_DIRECTORY | ", "kAccess = ")),
    "link on the way": ("test_link_on_the_way", (LINK_ON_THE_WAY, LINK_ON_THE_WAY.replace("IsLink(about)", "false"))),
    "link after hold": ("test_link_that_comes_after_hold", (LINK_ON_THE_WAY, LINK_ON_THE_WAY.replace("IsLink(about)", "false"))),
    "a held folder is looked at again": ("test_held_folder_becomes_a_link", ("if (IsLink(About(held.folders[at].get())))", "if (false)")),
    "link at the place": ("test_link_at_the_place", ('if (IsLink(about)) return Refuse(Is::kRefused, "There', 'if (false) return Refuse(Is::kRefused, "There')),
    "folder at the place": ("test_link_at_the_place", ("if (about.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) return", "if (false) return")),
    "file on the way": ("test_link_at_the_place", ("if (!(about.FileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return", "if (false) return")),
    "one at a time": ("test_two_at_once", ("&& GetLastError() == ERROR_LOCK_VIOLATION", "&& false")),
    "a free place is still free": ("test_two_at_once_in_a_free_place", ("FILE_RENAME_FLAG_POSIX_SEMANTICS | (replaces ?", "FILE_RENAME_FLAG_POSIX_SEMANTICS | (true ?")),
    "the same file": ("test_saved_after_hold", ("if (m_is == Is::kFile && !IsStillThere()) return", "if (false) return")),
    "the same file after the bin": ("test_saved_while_the_bin_works", ("if (!IsStillThere()) return m_problem = kChanged; // the bin", "// the bin")),
    "read-only": ("test_read_only", (" | kOverReadOnly : 0)", " : 0)")),
    "over an open one": ("test_who_only_reads_is_no_hindrance",("rename.Flags = FILE_RENAME_FLAG_POSIX_SEMANTICS |", "rename.Flags =")),
    "only after hold": ("test_only_what_is_held", ('if (m_is != Is::kFree && m_is != Is::kFile) return m_problem = "The place is not held";', "")),
    "a file is finished": ("test_only_what_is_held", ("IsLink(about) || (about.FileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return m_problem", "false) return m_problem")),
    "the old one stays until the end": ("test_killed_at_each_step", ("std::string problem = toBin(second);", "std::string problem = (DeleteFileW(file.c_str()), toBin(second));")),
    "no name is taken": ("test_bin_leaves_a_file_with_that_name", ("if (GetLastError() != ERROR_ALREADY_EXISTS && CopyFileW(file.c_str(), second.c_str(), TRUE)) break;", "if (CopyFileW(file.c_str(), second.c_str(), FALSE)) break;")),
    "the bin took it": ("test_bin_that_does_not_take_it", ('problem = "The bin did not take the file";', ";")),
    "no second name stays": ("test_bin_that_does_not_take_it", ("if (!problem.empty()) DeleteName(second);", "")),
    "nor of a read-only one": ("test_bin_that_does_not_take_it", ("if (isReadOnly) SetFile", "if (false) SetFile")),
    "it is in the bin": ("test_disk_without_a_bin", NO_BIN, ('return now.contains(L"\\\\$RECYCLE.BIN\\\\") ? "" :', 'return true ? "" :')),
    "a folder that is there already": ("test_folders_that_somebody_made_meanwhile", (" && GetLastError() != ERROR_ALREADY_EXISTS) return Refuse", ") return Refuse")),
    "a copy for the bin": ("test_bin", ONE_NAME, ("CopyFileW(file.c_str(), second.c_str(), TRUE)", "false")),
    "the older rename lets go": ("test_disk_with_the_older_rename_only", OLDER_RENAME, ("m_handles->file.reset();", "")),
    "the older rename of a read-only one": ("test_disk_with_the_older_rename_only", OLDER_RENAME, ("if (replaces) SetFileAttributesW(place.c_str(), FILE_ATTRIBUTE_NORMAL);", "")),
    "only what is held is removed": ("test_removed", ('if (m_is != Is::kFile) return m_problem = "The place is not held";', 'if (m_is != Is::kFile) return "";')),
    "the same file is removed": ("test_saved_before_it_is_removed", ("if (!IsStillThere()) return m_problem = kChanged;\n    if (m_problem = Give", "if (m_problem = Give")),
    "the same file is removed after the bin": ("test_saved_before_it_is_removed", ("if (!IsStillThere()) return m_problem = kChanged; // saved", "// saved")),
    "what the bin did not take stays": ("test_removed", ("if (m_problem = GiveToBin(toBin); !m_problem.empty()) return m_problem;\n    AtStep", "GiveToBin(toBin);\n    AtStep")),
    "removed while another reads": ("test_removed", ("FILE_DISPOSITION_FLAG_POSIX_SEMANTICS | ", "")),
    "a read-only one is removed": ("test_removed", (" | FILE_DISPOSITION_FLAG_IGNORE_READONLY_ATTRIBUTE", "")),
    "the older delete": ("test_removed_from_an_older_disk", OLDER_DELETE, ("if (DeleteName(m_handles->Of(m_names.back()))) return", "if (false) return")),
    "the older rename in a free place": ("test_disk_with_the_older_rename_only", OLDER_RENAME, ("replaces ? MOVEFILE_REPLACE_EXISTING : 0", "MOVEFILE_REPLACE_EXISTING")),
}


class Guards(unittest.TestCase):
    """The tests see it when a part is missing."""

    def test_each_guard_is_needed(self):
        def without(guard):
            name, (test, *changes) = guard
            case, result = Replace(test), unittest.TestResult()
            case.probe = build(name, *changes)
            case.run(result)
            return name, result

        with ThreadPoolExecutor(4) as pool:
            for name, result in pool.map(without, GUARDS.items()):
                with self.subTest(name):
                    self.assertEqual(result.errors, [], "the test itself broke")
                    self.assertTrue(result.failures, "no test sees it")
                    print(f"without '{name}': {result.failures[0][1].strip().splitlines()[-1][:110]}", flush=True)


if __name__ == "__main__":
    unittest.main()
