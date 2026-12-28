"""Checks the pictures in their tab: which files, the zoom, what follows the disk, and what is wrong with a file.

Build first (zig build), then: python -m unittest test_pictures.py
"""
import base64
import ctypes
from ctypes import wintypes
import os
import struct
import threading
import time
import unittest
import zlib

from editor import FolderTest, wait_until

GIF = base64.b64decode("R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7")
WEBP = base64.b64decode("UklGRhoAAABXRUJQVlA4TA0AAAAvAAAAEAcQERGIiP4HAA==")
SVG = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 40 20"><rect width="20" height="20" fill="#c33"/></svg>'
READY = 'until "versions":1'
SLOWEST = 250  # milliseconds for one frame, also on a busy computer


def png(width, height, color=(200, 60, 60), bits=8):
    """All of one color, transparent when the color has a fourth number that says so. With 1 bit it is black."""
    def part(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    kind = 0 if bits == 1 else {3: 2, 4: 6}[len(color)]
    row = b"\0" + (bytes((width + 7) // 8) if bits == 1 else bytes(color) * width)
    return b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", width, height, bits, kind, 0, 0, 0)) + part(b"IDAT", zlib.compress(row * height, 1)) + part(b"IEND", b"")


def jpeg(width, height, turn=1):
    """A grey one, whose blocks have two bits each. `turn` is how the camera was held."""
    def part(mark, data):
        return b"\xff" + bytes([mark]) + struct.pack(">H", len(data) + 2) + data
    exif = b"Exif\0\0II*\0" + struct.pack("<IHHHIII", 8, 1, 0x112, 3, 1, turn, 0)
    blocks = ((width + 7) // 8) * ((height + 7) // 8)
    bits = "00" * blocks
    bits += "1" * (-len(bits) % 8)
    one_code = bytes([1] + [0] * 15 + [0])  # one code of one bit, for nothing
    return (b"\xff\xd8" + part(0xE1, exif) + part(0xDB, b"\0" + b"\1" * 64) + part(0xC0, struct.pack(">BHHBBBB", 8, height, width, 1, 1, 0x11, 0)) + part(0xC4, b"\0" + one_code)
            + part(0xC4, b"\x10" + one_code) + part(0xDA, b"\1\1\0\0\x3f\0") + int(bits, 2).to_bytes(len(bits) // 8, "big") + b"\xff\xd9")


def bmp(width, height):
    rows = bytes((width * 3 + 3) // 4 * 4 * height)
    return b"BM" + struct.pack("<IHHI", 54 + len(rows), 0, 0, 54) + struct.pack("<IiiHHIIiiII", 40, width, height, 1, 24, 0, len(rows), 0, 0, 0, 0) + rows


def tiff(width, height):
    tags = [(256, width), (257, height), (258, 8), (259, 1), (262, 1), (273, 8 + 2 + 9 * 12 + 4), (277, 1), (278, height), (279, width * height)]
    return b"II*\0" + struct.pack("<IH", 8, len(tags)) + b"".join(struct.pack("<HHII", tag, 4, 1, value) for tag, value in tags) + bytes(4) + bytes(width * height)


def ico(*sides):
    pictures = [png(side, side, (60, 120, 200, 255)) for side in sides]
    at, head = 6 + 16 * len(sides), struct.pack("<HHH", 0, 1, len(sides))
    for side, picture in zip(sides, pictures, strict=True):
        head += struct.pack("<BBBBHHII", side % 256, side % 256, 0, 0, 1, 32, len(picture), at)
        at += len(picture)
    return head + b"".join(pictures)


class PictureTest(FolderTest):
    def put(self, name, content):
        file = self.folder / name
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_bytes(content if isinstance(content, bytes) else content.encode())
        return file

    def show(self, content, *steps, name="one.png"):
        """The last state after the steps with this picture open."""
        self.put(name, content)
        return self.play(f"open {name}", READY, "wait 3", *steps, "wait 3", "state")[-1]

    def refusal(self, name, content):
        self.put(name, content)
        state = self.play(f"open {name}", 'until "pictureProblem":"This', "state")[0]
        self.assertLess(state["slowest"], SLOWEST)
        self.assertEqual((state["versions"], state["textureSize"]), (0, [0, 0]))
        return state["pictureProblem"], state["pictureDetail"]


class KindTest(PictureTest):
    def test_all_the_kinds_open_as_a_picture(self):
        for name, content, size in (("a.png", png(30, 20), [30, 20]), ("a.JPG", jpeg(40, 24), [40, 24]), ("a.jpeg", jpeg(24, 40), [24, 40]), ("a.gif", GIF, [1, 1]), ("a.bmp", bmp(30, 20), [30, 20]),
                                    ("a.webp", WEBP, [1, 1]), ("a.ico", ico(16, 48, 32), [48, 48]), ("a.tif", tiff(30, 20), [30, 20]), ("a.tiff", tiff(20, 30), [20, 30]), ("a.svg", SVG, [40, 20])):
            with self.subTest(name):
                state = self.show(content, name=name)
                self.assertEqual((state["picture"], state["pictureSize"], state["pictureProblem"]), (name, size, ""))

    def test_photo_is_as_the_camera_was_held(self):
        self.assertEqual(self.show(jpeg(40, 24, turn=6), name="a.jpg")["pictureSize"], [24, 40])

    def test_drawing_shows_its_text_and_goes_back(self):
        self.put("a.svg", SVG)
        shown, text, back = self.play("open a.svg", READY, "state", "key ctrl+shift+v", "wait 10", "state", "key ctrl+shift+v", READY, "state")
        self.assertEqual((shown["document"], shown["transparent"]), ("preview:a.svg", True))
        self.assertEqual((text["document"], text["lineText"]), ("a.svg", SVG))
        self.assertEqual(back["document"], "preview:a.svg")

    def test_drawing_with_the_head_that_programs_write(self):
        head = '<?xml version="1.0"?>\n<!DOCTYPE svg PUBLIC "-//W3C//DTD SVG 1.1//EN" "http://www.w3.org/Graphics/SVG/1.1/DTD/svg11.dtd">\n'
        state = self.show(head + '<svg xmlns="http://www.w3.org/2000/svg" width="24px" height="12px"><circle r="5"/><text>Hi</text></svg>', name="a.svg")
        self.assertEqual(state["pictureSize"], [24, 12])
        self.assertIn("Shown without its text", state["pictureStatus"])

    def test_it_opens_from_everywhere(self):
        self.put("art/icon.png", png(30, 20))
        for steps in (["see side/art", 'click "side/art"', "see side/icon.png", 'click "side/icon.png"'], ["key ctrl+p", "wait 5", "type icon.png", "see icon.png", "key enter"]):
            with self.subTest(steps[0]):
                self.assertEqual(self.play(*steps, READY, "state")[-1]["document"], "art/icon.png")

    def test_an_agent_opens_it_and_reads_no_text(self):
        self.put("one.png", png(30, 20))
        editor = self.start()
        editor.open(path="one.png")
        with self.assertRaisesRegex(Exception, "is a picture"):
            editor.code(path="one.png")


class ZoomTest(PictureTest):
    def test_large_one_fits_and_small_one_keeps_its_size(self):
        large, small = self.show(png(4000, 1000)), self.show(png(16, 16))
        self.assertTrue(large["fits"] and small["fits"])
        self.assertLess(large["zoom"], 0.5)
        self.assertEqual(small["zoom"], 1)
        self.assertRegex(large["pictureStatus"], r"^4000 x 1000    [\d.]+ KB    [\d.]+%$")

    def test_click_goes_between_all_of_it_and_its_own_size(self):
        self.put("one.png", png(4000, 3000))
        own, all_of_it = self.play("open one.png", READY, "wait 3", 'click "Picture"', "wait 3", "state", 'click "Picture"', "wait 3", "state")
        self.assertEqual((own["zoom"], own["fits"]), (1, False))
        self.assertTrue(all_of_it["fits"])

    def test_click_on_a_small_one_makes_it_as_large_as_the_tab(self):
        state = self.show(png(16, 16), 'click "Picture"')
        self.assertGreaterEqual(state["zoom"], 16)

    def test_dragging_moves_it_and_is_no_click(self):
        state = self.show(png(4000, 3000), 'click "Picture"', "wait 3", 'drag "Picture" 700 300')
        self.assertEqual(state["zoom"], 1)
        self.assertNotEqual(state["place"], [0.5, 0.5])

    def test_wheel_with_ctrl_keeps_what_is_under_the_mouse(self):
        steps = ['click "Picture"', "wait 3", "move 700 400", "hold ctrl", "wheel 1", "wait 3", "wheel 1", "wait 3", "release ctrl"]
        own, larger = self.show(png(4000, 3000), 'click "Picture"', "move 700 400"), self.show(png(4000, 3000), *steps)
        self.assertEqual(larger["zoom"], 2)
        moved = [(a - b) * side for a, b, side in zip(larger["place"], own["place"], (4000, 3000), strict=True)]
        middle = [self.middle[0] - 700, self.middle[1] - 400]
        for by, away in zip(moved, middle, strict=True):
            self.assertAlmostEqual(by, -away * (1 - 1 / 2), delta=2)

    @property
    def middle(self):
        names = self.play("open one.png", READY, "names")[0]["names"]
        return next(each[2:] for each in names if each[1] == "Picture")

    def test_keys_are_for_the_picture_only_under_the_mouse(self):
        keys = ["key ctrl+=", "wait 3", "key ctrl+=", "wait 3"]
        over = self.show(png(16, 16), 'move "Picture"', "wait 3", *keys)
        self.assertEqual((over["zoom"], over["settings"].get("appearance.scale")), (2, None))
        beside = self.show(png(16, 16), "move 100 990", "wait 3", *keys)
        self.assertEqual(beside["zoom"], 1)
        self.assertGreater(beside["settings"]["appearance.scale"], 100)
        back = self.show(png(16, 16), 'move "Picture"', "wait 3", *keys, "key ctrl+-", "wait 3", "key ctrl+0", "wait 3")
        self.assertEqual((back["fits"], back["settings"].get("appearance.scale")), (True, None))

    def test_zoom_and_place_come_back_after_a_restart(self):
        self.put("one.png", png(4000, 3000))
        before = self.play_remembering("open one.png", READY, 'click "Picture"', "wait 3", 'drag "Picture" 700 300', "wait 5", "state")[0]
        after = self.play_remembering(READY, "wait 3", "state")[0]
        self.assertEqual((after["document"], after["zoom"]), ("one.png", 1))
        for now, then in zip(after["place"], before["place"], strict=True):
            self.assertAlmostEqual(now, then, delta=0.002)


class DiskTest(PictureTest):
    """An editor that stays open while somebody else writes the file. What it shows is read in its status bar."""

    def open(self, content):
        self.file = self.put("one.png", content)
        self.editor = self.start()
        self.editor.open(path="one.png")

    def wait_status(self, start):
        def look():
            names = [item[0] for panel in self.editor.window()["panels"].values() for item in panel]
            return next((name for name in names if name.startswith(start)), None)
        return wait_until(look, 30, f"the status bar never said {start}")

    def test_it_changes_with_the_file_at_the_same_zoom(self):
        file = self.put("one.png", png(2000, 2000))
        writer = threading.Timer(6, lambda: file.write_bytes(png(3000, 2000, (60, 200, 60))))
        writer.start()
        self.addCleanup(writer.join)
        before, after = self.play("open one.png", READY, 'click "Picture"', "wait 3", "state", 'until "versions":2', "state")
        self.assertEqual((before["pictureSize"], before["zoom"]), ([2000, 2000], 1))
        self.assertEqual((after["pictureSize"], after["zoom"], after["place"]), ([3000, 2000], 1, before["place"]))

    def test_the_old_one_stays_while_the_new_one_is_written(self):
        self.open(png(300, 200))
        self.wait_status("300 x 200")
        whole = png(500, 400, (60, 200, 60, 128))
        with self.file.open("wb") as file:
            file.write(whole[:60])
            file.flush()
            time.sleep(1.2)
            self.assertTrue(self.wait_status("300 x 200"))
            file.write(whole[60:])
        self.wait_status("500 x 400")

    def test_who_writes_the_file_is_not_held(self):
        self.open(png(4000, 4000))
        for side in range(3000, 3010):
            new = self.put("new.png", png(side, side))
            wait_until(lambda new=new: self.replace(new), 2, "the editor held the file")
        self.wait_status("3009 x 3009")

    def replace(self, new):
        try:
            os.replace(new, self.file)
        except PermissionError:
            return False
        return True

    def test_memory_goes_back_with_the_tab(self):
        self.put("two.txt", "two")
        self.open(png(8000, 6000))  # 192 MB of pixels
        self.wait_status("8000 x 6000")
        self.editor.close_document(path="one.png")
        self.editor.open(path="two.txt")
        wait_until(lambda: self.memory() < 192 << 20, 20, "the memory of the picture never went back")

    def memory(self):
        """Memory that only this editor has, in bytes."""
        class Counters(ctypes.Structure):
            _fields_ = [("size", wintypes.DWORD), ("faults", wintypes.DWORD), *((name, ctypes.c_size_t) for name in ("peak", "working", "a", "b", "c", "d", "paged", "peakPaged"))]
        kernel = ctypes.WinDLL("kernel32")
        kernel.OpenProcess.restype = wintypes.HANDLE
        handle = wintypes.HANDLE(kernel.OpenProcess(0x1000, False, self.editor.process))
        counters = Counters(ctypes.sizeof(Counters))
        self.assertTrue(kernel.K32GetProcessMemoryInfo(handle, ctypes.byref(counters), counters.size))
        kernel.CloseHandle(handle)
        return counters.paged


class BrokenTest(PictureTest):
    def test_what_is_no_picture_says_so(self):
        for name, content, problem in (("empty.png", b"", "This file is empty"), ("words.png", b"Some words", "This file is not a picture"), ("words.svg", b"Some words", "This file is not a picture"),
                                       ("half.png", png(300, 200)[:60], "This picture is not complete"), ("half.jpg", jpeg(400, 200)[:200], "This picture is not complete"),
                                       ("odd.png", png(300, 200).replace(b"IHDR", b"IHDX"), "This picture is damaged"), ("open.svg", SVG[:70].encode() + b">", "This drawing is damaged")):
            with self.subTest(name):
                self.assertEqual(self.refusal(name, content)[0], problem)

    def test_picture_with_the_name_of_another_kind_is_shown(self):
        self.assertEqual(self.show(png(30, 20), name="one.jpg")["pictureSize"], [30, 20])

    def test_one_of_200_megapixels_is_refused_before_it_is_read(self):
        problem, detail = self.refusal("huge.png", png(20000, 10000, bits=1))
        self.assertEqual(problem, "This picture is too large to show")
        self.assertIn("20000 x 10000", detail)

    def test_one_that_is_longer_than_the_card_takes(self):
        state = self.show(png(400, 20000))
        self.assertEqual((state["pictureSize"], state["textureSize"]), ([400, 20000], [327, 16384]))

    def test_drawing_with_too_many_parts_inside_of_each_other(self):
        self.assertEqual(self.refusal("deep.svg", '<svg xmlns="http://www.w3.org/2000/svg">' + "<g>" * 100000 + "</g>" * 100000 + "</svg>")[0], "This drawing cannot be shown")


if __name__ == "__main__":
    unittest.main()
