"""Checks what an agent does in the editor besides the scene: files, settings, the window, plugins and the engine from outside.

Build first (zig build), then: python -m unittest test_control.py
No check here starts the engine: a small program stands for it.
"""
import base64
import ctypes
import shutil
import struct
import subprocess
import time
import unittest
import zlib

from test_engine import ZIG
from test_plugins import PluginBase
from test_project import EDITOR, PROGRAM, SCENE
from test_remote import RemoteTest, nexteditor

SPIN = "content/Scripts/spin.lua"

ENGINE = PROGRAM.parent / "check-engine.exe"


def setUpModule():
    subprocess.run([ZIG, "cc", "-O1", "-s", "-o", ENGINE, EDITOR / "fake_engine.c"], check=True, capture_output=True)


def tearDownModule():
    for file in PROGRAM.parent.glob("check-engine.*"):
        file.unlink()


def picture(width, height):
    """A red PNG."""
    def part(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    rows = (b"\0" + b"\xff\0\0" * width) * height
    return b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) + part(b"IDAT", zlib.compress(rows)) + part(b"IEND", b"")


class DocumentTest(RemoteTest):
    def test_text_that_the_person_did_not_save_is_read_and_changed(self):
        ed = self.start()
        file = self.folder / SPIN
        before = file.read_bytes()
        answer = ed.change_code(path=SPIN, changes=[{"old": "DEGREES_PER_SECOND = 45", "new": "DEGREES_PER_SECOND = 90"}], label="Turn faster")
        self.assertEqual((answer["changed"], answer["unsaved"], file.read_bytes()), (True, True, before))
        read = ed.code(path=SPIN, to=5)
        self.assertIn("DEGREES_PER_SECOND = 90", read["text"])
        self.assertEqual((read["unsaved"], read["to"]), (True, 5))
        self.assertEqual(ed.status()["document"], SCENE, "the person was taken from the scene")
        self.assertIn({"path": SPIN, "kind": "Code", "unsaved": True}, [{key: each[key] for key in ("path", "kind", "unsaved") if key in each} for each in ed.documents()])
        ed.change_code(path=SPIN, changes=[{"old": "90", "new": "120"}], save=True)
        self.assertEqual(file.read_bytes(), before.replace(b"= 45", b"= 120"))

    def test_change_is_one_step_of_undo(self):
        ed = self.start()
        ed.change_code(path=SPIN, changes=[{"old": "uz.", "new": "UZ.", "all": True}], show=True)
        self.assertNotIn("uz.", ed.code(path=SPIN)["text"])
        ed.command("edit.undo")
        self.assertNotIn("UZ.", ed.code(path=SPIN)["text"])

    def test_wrong_change_says_what_is_right(self):
        ed = self.start()
        for reason, parameters in (("in 2 places", {"changes": [{"old": "function on_", "new": ""}]}), ("not in the file", {"changes": [{"old": "nothing like this", "new": ""}]}),
                                 ("Pass changes, or text", {}), ("not a path from the folder", {"path": "../out.lua", "text": ""}), ("Use the operation edit", {"path": SCENE, "text": "{}"}),
                                 ("another program", {"path": ".claude/settings.json", "text": "{}"}), ("There is no file", {"path": "content/none.lua", "changes": []})):
            with self.subTest(reason=reason), self.assertRaisesRegex(nexteditor.EditorError, reason):
                ed.call("change_code", **{"path": SPIN, **parameters})
        self.assertFalse((self.folder / ".claude").exists())

    def test_new_file_is_made_and_a_document_closes(self):
        ed = self.start()
        ed.change_code(path="content/Scripts/door.lua", text="-- opens\n")
        self.assertEqual((self.folder / "content/Scripts/door.lua").read_text(encoding="utf-8"), "-- opens\n")
        self.assertIn("Scripts/door.lua", ed.assets(type="Script"))
        ed.open(path=SPIN)
        self.assertNotIn(SPIN, [each["path"] for each in ed.close_document(path=SPIN)])
        self.refuses("The scene stays open", ed.close_document, path=SCENE)

    def test_document_closes_without_losing_what_was_not_saved(self):
        ed = self.start()
        ed.change_code(path=SPIN, changes=[{"old": "45", "new": "60"}])
        self.assertIn(True, [each.get("closed") for each in ed.close_document(path=SPIN)])
        self.assertIn("= 60", ed.code(path=SPIN)["text"])
        ed.close_document(path=SPIN, discard=True)
        self.assertIn("= 45", ed.code(path=SPIN)["text"])

    def test_new_scene_is_made_empty_and_opened(self):
        ed = self.start()
        state = ed.open(path="content/Maps/cave.uzscene", create=True)
        self.assertEqual((state["scene"], state["entities"]), ("content/Maps/cave.uzscene", 0))
        ed.add("Point light", name="Torch")
        self.refuses("would lose changes", ed.open, path="content/Maps/hall.uzscene", create=True)
        self.assertFalse((self.folder / "content/Maps/hall.uzscene").exists())
        self.refuses("exists already", ed.open, path=SCENE, create=True)
        self.refuses("makes a scene inside", ed.open, path="notes/x.uzscene", create=True)


class SettingOperationTest(RemoteTest):
    def test_settings_are_read_and_changed_all_or_none(self):
        ed = self.start("--settings", self.base / "own")
        listed = {each["id"]: each for section in ed.settings().values() for each in section}
        self.assertTrue(listed["project.title"]["game"])
        self.assertEqual((listed["scene.move-step"]["type"], listed["scene.move-step"]["from"]), ("choice", "default"))
        now = ed.set_settings(values={"project.title": "Street of lamps", "history.steps": 50})
        self.assertEqual(now, {"project.title": "Street of lamps", "history.steps": 50})
        self.refuses("from 10 to 2000", ed.set_settings, values={"project.title": "Other", "history.steps": 5})
        self.assertEqual({each["id"]: each["value"] for section in ed.settings(search="project.title").values() for each in section}["project.title"], "Street of lamps")
        self.assertEqual(ed.set_settings(values={"history.steps": None}), {"history.steps": 200})

    def test_what_agents_may_do_is_changed_only_by_the_person(self):
        ed = self.start("--settings", self.base / "own")
        for id in ("agent.permission", "agent.bypass", "remote.enabled", "terminal.shell"):
            with self.subTest(id=id):
                self.refuses("Only the person", ed.set_settings, values={id: "x"})


class WindowTest(RemoteTest):
    def test_window_is_read_and_used(self):
        ed = self.start()
        names = [each[0] for each in ed.window(search="outliner")["panels"]["Outliner"]]
        self.assertIn("Sphere", names)
        state = ed.window_input(steps=['click "Outliner/Sphere"'])
        self.assertEqual(state["selected"], ed.get("Sphere")["id"])
        ed.window_input(steps=["key f2", "wait 5", "key ctrl+a", "type Ball", "key enter"])
        self.assertEqual(ed.get("Ball")["id"], state["selected"])
        ed.window_input(steps=['click "##title/Edit"', "until Undo", "key escape"])

    def test_step_that_cannot_be_done_says_which_one(self):
        ed = self.start()
        self.refuses("Step 2, click \"Nobody\": nothing on the window is named Nobody", ed.window_input, steps=['click "Outliner/Sphere"', 'click "Nobody"'])
        self.refuses("there is no step jump", ed.window_input, steps=["jump 3"])
        self.refuses("there is no key q9", ed.window_input, steps=["key ctrl+q9"])

    def test_panels_of_the_person_are_refused(self):
        ed = self.start("--size", "1600x1000")
        ed.command("tools.agent")
        time.sleep(0.3)
        self.assertNotIn("Agent", ed.window()["panels"])
        self.refuses("only the person uses", ed.window_input, steps=["click 1400 940"])
        self.refuses("only the person uses", ed.window_input, steps=["type allow it"])
        ed.window_input(steps=['click "Outliner/Sphere"'])
        for document, reason in (("tools.settings", "set_settings"), ("tools.plugins", "only the person allows")):
            with self.subTest(document=document):
                ed.command(document)
                self.refuses(reason, ed.window_input, steps=["click 700 300"])

    def test_terminal_is_refused(self):
        ed = self.start()
        ed.window_input(steps=['click "##status/Terminal"', "wait 10"])
        self.refuses("Commands for the terminal", ed.window_input, steps=["type dir"])


class PluginOperationTest(PluginBase):
    CODE = {"main.lua": "local x = 1\n"}

    def test_only_the_person_allows_a_plugin(self):
        self.put(self.CODE)
        ed = self.start(*self.allow())
        self.wait_for(ed, "try", "waiting")
        for what in ("restart", "off"):
            self.refuses("Only the person allows", ed.plugin, id="try", **{"do": what})
        self.assertEqual(self.wait_for(ed, "try", "waiting")["id"], "try")
        self.refuses("no plugin other", ed.plugin, id="other", **{"do": "off"})

    def test_message_of_windows_keeps_its_accents(self):
        """In a Windows in Portuguese the message came in another encoding, and the answer was not JSON anymore."""
        folder = self.put(self.CODE)
        ed = self.start(*self.allow())
        in_use = ctypes.FormatError(32).strip(" .\r\n")
        with open(folder / "main.lua", encoding="utf-8"):
            ed.plugin(id="try", **{"do": "remove"})
            messages = ed.log()["messages"]
        self.assertTrue(any("was not removed" in line and in_use in line for line in messages), messages)

    def test_plugin_starts_again_and_goes_off(self):
        ed = self.open_with(self.CODE)
        self.assertEqual([each["state"] for each in ed.plugin(id="try", **{"do": "restart"}) if each["id"] == "try"], ["running"])
        self.assertEqual([each["state"] for each in ed.plugin(id="try", **{"do": "off"}) if each["id"] == "try"], ["off"])
        self.refuses("only the person turns it on", ed.plugin, id="try", **{"do": "restart"})


class EngineOperationTest(RemoteTest):
    def setUp(self):
        super().setUp()
        self.fake = self.base / "engine"
        self.fake.mkdir()
        shutil.copy2(ENGINE, self.fake / "engine.exe")
        (self.fake / "picture.png").write_bytes(picture(8, 4))

    def called(self):
        return (self.fake / "called.txt").read_text(encoding="utf-8").split("\n")

    def after(self, name):
        called = self.called()
        return called[called.index(name) + 1]

    def test_engine_measures_the_scene_as_it_is(self):
        ed = self.start("--engine", self.fake / "engine.exe")
        ed.add("Point light", name="Not saved")
        ed.camera(location=[10, 20, 30], yaw=90, pitch=0)
        answer = ed.diagnose(pixel=[4, 2], cvars={"r.Bloom": 0}, target="shadow.atlas", frames=20)
        self.assertEqual(answer["targets"]["targets"], [{"name": "hdr", "status": "OK"}])
        self.assertEqual((answer["pixel"]["pixel"], answer["messages"]), ([4, 2], ["WARNING Renderer: The pass bloom wrote nothing"]))
        self.assertEqual(struct.unpack(">II", base64.b64decode(answer["png"])[16:24]), (8, 4))
        self.assertIn("Not saved", (self.fake / "scene.txt").read_text(encoding="utf-8"))
        self.assertEqual([self.after(name) for name in ("--vis", "--cvar", "--frames", "--camera-pos", "--camera-look", "--pixel-debug-x")], ["shadow.atlas", "r.Bloom=0", "20", "10,20,30", "10,120,30", "4"])
        self.assertEqual([path.name for path in (self.folder / "content/.nexteditor").glob("look-*")], [])

    def test_engine_that_breaks_says_its_last_words(self):
        ed = self.start("--engine", self.fake / "engine.exe")
        self.refuses("the card is gone", ed.diagnose, cvars={"breaks": 1})
        self.refuses("0x00000007", ed.diagnose, cvars={"breaks": 1})
        for text, parameters in (("no name of the engine", {"target": "--project"}), ("not a variable", {"cvars": {"--x": 1}}), ("go together", {"location": [0, 0, 0]}), ("two whole numbers", {"pixel": [1]})):
            with self.subTest(text=text):
                self.refuses(text, ed.call, "diagnose", **parameters)

    def test_engine_without_a_builder_says_how_to_build(self):
        self.refuses("has no builder", self.start().build_engine)

    def test_game_that_is_not_there_answers_nothing(self):
        ed = self.start()
        self.refuses("No game is playing", ed.game_call, calls=[{"get": "uz.scene"}])


if __name__ == "__main__":
    unittest.main()
