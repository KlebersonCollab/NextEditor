"""Checks the editor by playing steps in a hidden window and reading its state.

Build first (zig build), then: python -m unittest test_editor.py
Items are found by the name that a person reads on them; the step "names" prints all of them. Only what has no name, as a place in a
picture or a tab, is a position, for a window of 1920 x 1200 at 100 percent scale with the default layout and settings.
"""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import io
import json
from pathlib import Path
import random
import re
import shutil
import struct
import subprocess
import threading
import unittest
import zipfile

from PIL import Image, ImageChops, ImageStat

PROGRAM = Path(__file__).resolve().parent / "zig-out/bin/nexteditor.exe"
HIDDEN = ["--example", "--hidden", "--scale", "1", "--size", "1920x1200"]
WINDOW_IN_PICTURE = "460 572"
# Tabs of the documents while the scene is open. In another document they are up to 40 pixels to the side, still on the same tab.
TABS = {"DamagedHelmet.uzmat": "580 53", "orbit_preview.lua": "785 53", "MushroomMonster.uzrig": "985 53", "Mushroom_Idle.uzanim": "1200 53"}


def play(*steps, github="off", layout=None, extra=()):
    """Runs the steps and returns the state printed by each "state" step. Nothing here reaches the real GitHub."""
    command = [str(PROGRAM), *HIDDEN, "--github", github, "--step", "wait 20", *extra]
    if layout:
        command += ["--layout", str(layout)]
    for step in steps:
        command += ["--step", step]
    result = subprocess.run(command, capture_output=True, text=True, encoding="utf-8", timeout=60, check=True)
    states = [json.loads(line) for line in result.stdout.splitlines()]
    lost = [state["error"] for state in states if state.get("error", "").startswith(("nothing on the window", "never saw"))]
    if lost:
        raise AssertionError("; ".join(lost))
    return states


def middle(name, *steps):
    """Where an item is after the steps, for a check that needs the numbers."""
    for panel, item, x, y in play(*steps, "names")[0]["names"]:
        if f"{panel}/{item}" == name:
            return x, y
    raise AssertionError(f"nothing on the window is named {name}")


class SceneTest(unittest.TestCase):
    def test_click_in_the_picture_selects_the_smallest_entity(self):
        self.assertTrue(play(f"click {WINDOW_IN_PICTURE}", "state")[0]["selected"].endswith("Windows / Window_01"))

    def test_a_whole_drag_is_one_step_of_undo(self):
        x, y = middle("Details/Location", f"click {WINDOW_IN_PICTURE}")
        moved, undone, redone = play(f"click {WINDOW_IN_PICTURE}", f"drag {x} {y} {x + 100} {y}", "state", "key ctrl+z", "state", "key ctrl+y", "state")
        self.assertEqual((moved["locationX"], moved["undo"]), (360, "Change Location of Window_01"))
        self.assertEqual((undone["locationX"], undone["undo"], undone["dirty"]), (260, None, False))
        self.assertEqual(redone["locationX"], 360)

    def test_undo_back_to_the_saved_version_is_not_dirty(self):
        saved, changed, back = play("key ctrl+d", "key ctrl+s", "state", "key ctrl+d", "state", "key ctrl+z", "state")
        self.assertEqual([saved["dirty"], changed["dirty"], back["dirty"]], [False, True, False])

    def test_locked_entity_is_not_deleted(self):
        before, after = play('click "Outliner/Camera_A"', "state", "key delete", "state")
        self.assertTrue(before["selected"].endswith("Camera_A"))
        self.assertEqual(after["entities"], before["entities"])

    def test_switch_of_a_row_keeps_the_selection(self):
        state = play('click "Outliner/Lock:6"', "state")[0]  # the sixth row
        self.assertTrue(state["selected"].endswith("Sunlight"))
        self.assertEqual(state["undo"], "Lock or unlock Columns")

    def test_drop_moves_an_entity_to_a_folder(self):
        self.assertEqual(play('drag "Outliner/Arcade_North" "Outliner/Columns"', 'click "Outliner/Arcade_North"', "state")[0]["selected"],
                         "Sponza / Architecture / Columns / Arcade_North")


class BlockTest(unittest.TestCase):
    """The bar of activities, the side bar and the switches of the title."""
    ACTIVITIES = {"own": 'click "##workspace/Outliner"', "files": 'click "##workspace/Explorer"', "changes": 'click "##workspace/Source control"'}

    def test_activity_changes_the_side_bar_and_a_second_click_closes_it(self):
        files, changes, closed, own = play(self.ACTIVITIES["files"], "state", self.ACTIVITIES["changes"], "state", self.ACTIVITIES["changes"], "state", self.ACTIVITIES["own"], "state")
        self.assertEqual([files["side"], changes["side"], closed["side"], own["side"]], ["files", "changes", "none", "own"])

    def test_switches_of_the_title_hide_and_show_the_blocks(self):
        def blocks(state):
            return state["side"], state["bottom"], state["right"]
        hidden, shown = play('click "##title/Side bar"', 'click "##title/Bottom panel"', 'click "##title/Details"', "state", "key ctrl+b", "key ctrl+j", "key ctrl+alt+b", "state")
        self.assertEqual((blocks(hidden), blocks(shown)), (("none", False, False), ("own", True, True)))

    def test_document_without_panels_of_its_own_shows_the_files(self):
        code, scene = play(*open_file("orbit_preview"), "state", *open_file("sponza.uzscene"), "state")
        self.assertEqual((code["side"], code["right"]), ("files", False))
        self.assertEqual((scene["side"], scene["right"]), ("own", True))

    def test_file_of_the_explorer_opens(self):
        self.assertEqual(play(self.ACTIVITIES["files"], 'double "Explorer/sun_cycle.lua"', "wait 20", "state")[0]["document"], "sun_cycle.lua")

    def test_command_of_a_closed_panel_opens_its_block(self):
        states = play("run view.bottom", "state", "run panel.jobs", "state", "run panel.jobs", "state")
        self.assertEqual([state["bottom"] for state in states], [False, True, False], "the second time hides the panel that is in front")

    def test_click_on_a_tab_stays_on_its_document(self):
        states = play(f"click {TABS['DamagedHelmet.uzmat']}", "wait 10", "state", "wait 1", "state", "wait 1", "state", f"click {TABS['orbit_preview.lua']}", "wait 10", "state", "wait 1", "state")
        self.assertEqual([state["document"] for state in states], ["DamagedHelmet.uzmat"] * 3 + ["orbit_preview.lua"] * 2)

    def test_dragged_tab_changes_place_and_stays_open(self):
        moved, still, first = play(f"drag {TABS['DamagedHelmet.uzmat']} 390 53", "wait 10", "state", "wait 1", "state", "click 640 53", "wait 10", "state")
        self.assertEqual([moved["document"], still["document"], first["document"]], ["DamagedHelmet.uzmat", "DamagedHelmet.uzmat", "Sponza.uzscene"])

    def test_search_of_the_title_opens_a_document(self):
        self.assertEqual(play('click "Search files and commands"', "wait 3", "type orbit", "key enter", "wait 20", "state")[0]["document"], "orbit_preview.lua")


class CardTest(unittest.TestCase):
    """Cards that are dragged. The documents and the center never move and are never covered."""
    OUTLINER, DETAILS = "85 52", "1587 52"  # the first card of the side and of the right, in any document
    ON_DETAILS = "1750 600"

    def assert_center(self, state, center):
        cards = state["cards"]
        self.assertIn(center, cards, "the center is covered or gone")
        self.assertEqual(sum(card.startswith("###Documents") for card in cards), 1)
        self.assertEqual([card for card in cards if "###Documents" in card and "+" in card], [])

    def test_card_goes_into_another_card_as_a_tab(self):
        state = play(f"drag {self.OUTLINER} {self.ON_DETAILS}", "wait 10", "state")[0]
        self.assertIn("Details+Outliner", state["cards"])
        self.assert_center(state, "Viewport")

    def test_card_does_not_dock_over_the_center_or_the_documents(self):
        for place in ("900 470", "900 60", "900 300", "760 470"):
            with self.subTest(place=place):
                before, after = play("state", f"drag {self.OUTLINER} {place}", "wait 10", "state")
                self.assert_center(after, "Viewport")
                self.assertEqual(after["cards"], before["cards"], "the card did not go back")

    def test_rules_hold_after_opening_the_program_again(self):
        layout = PROGRAM.parent / "check-layout.ini"
        self.addCleanup(layout.unlink, missing_ok=True)
        moved = play(f"drag {self.OUTLINER} {self.ON_DETAILS}", "wait 400", "state", layout=layout)[0]
        again, tried = play("wait 10", "state", "drag 108 908 700 470", "wait 10", "state", layout=layout)  # the content browser
        self.assertEqual(again["cards"], moved["cards"])
        self.assert_center(tried, "Viewport")

    def test_broken_layout_is_built_again(self):
        layout = PROGRAM.parent / "check-broken.ini"
        self.addCleanup(layout.unlink, missing_ok=True)
        play(f"drag {self.OUTLINER} {self.ON_DETAILS}", "wait 400", layout=layout)
        text = layout.read_text(encoding="utf-8")
        start = text.index("[Window][DocumentsScene]")
        end = text.index("[", start + 25)
        layout.write_text(text[:start] + "[Window][DocumentsScene]\nPos=867,34\nSize=513,169\nCollapsed=0\n\n" + text[end:], encoding="utf-8")
        state = play("wait 30", "state", layout=layout)[0]
        self.assert_center(state, "Viewport")
        self.assertEqual(state["cards"][0], "Outliner")

    def test_files_open_in_the_side_bar_after_its_only_card_moved_away(self):
        state = play(f"drag {self.OUTLINER} {self.ON_DETAILS}", "wait 10", "key ctrl+shift+e", "wait 10", "state")[0]
        self.assertEqual(state["cards"][0], "Explorer###FilesScene")
        self.assert_center(state, "Viewport")

    OTHER_CARDS = {"Sponza.uzscene": ["380 908", "476 908"], "DamagedHelmet.uzmat": ["84 565", "420 968"], "orbit_preview.lua": ["82 802", "391 958"],
                   "MushroomMonster.uzrig": ["82 780", "390 908"], "Mushroom_Idle.uzanim": ["338 669", "637 961"]}

    def test_many_drags_in_every_kind_keep_the_center(self):
        centers = {"Sponza.uzscene": "Viewport", "DamagedHelmet.uzmat": "Graph###MaterialGraph", "orbit_preview.lua": "###CodeView",
                   "MushroomMonster.uzrig": "###RigView", "Mushroom_Idle.uzanim": "###AnimationView"}
        for seed, document in enumerate(centers):
            chance = random.Random(seed)
            steps = [*open_file(document)]
            for _ in range(25):
                handle = chance.choice([self.OUTLINER, self.DETAILS, *self.OTHER_CARDS[document], f"{chance.randint(60, 1900)} {chance.randint(40, 1170)}"])
                steps += [f"drag {handle} {chance.randint(10, 1910)} {chance.randint(40, 1170)}", "key escape"]
            with self.subTest(document=document):
                state = play(*steps, "wait 20", "state")[0]
                self.assert_center(state, centers[state["document"]])


class CrashTest(unittest.TestCase):
    """The report that is left when the editor itself breaks."""
    FOLDER = PROGRAM.parent / "reports-of-checks/crashes"

    def break_with(self, *steps):
        command = [str(PROGRAM), *HIDDEN, "--github", "off", "--step", "wait 20"]
        for step in steps:
            command += ["--step", step]
        process = subprocess.Popen(command, stdout=subprocess.DEVNULL)
        self.assertNotEqual(process.wait(60), 0)
        folders = list(self.FOLDER.glob(f"*_{process.pid}"))
        self.assertEqual(len(folders), 1)
        self.addCleanup(shutil.rmtree, folders[0])
        return folders[0], (folders[0] / "crash.txt").read_text(encoding="utf-8")

    def test_report_says_what_broke_and_what_the_person_did(self):
        x, y = middle("Outliner/Arch_Entrance")
        folder, text = self.break_with(f"click {x} {y}", "run scene.play", "break memory")
        self.assertIn("What:    Wrote to memory that is not there", text)
        self.assertRegex(text, r"Where:   next::CrashOnPurpose  \(crash_report.cpp:\d+\)")
        self.assertRegex(text, r"next::Driver::\w+  \(driver.cpp:\d+\)")
        self.assertIn(f"button 0 at {x} {y} in Outliner", text)
        self.assertIn("scene.play", (folder / "editor.log").read_text(encoding="utf-8"))
        self.assertEqual((folder / "crash.dmp").read_bytes()[:4], b"MDMP")

    def test_other_ways_to_break_leave_a_report_too(self):
        for kind, expected in {"exception": "nobody caught: exception on purpose", "stack": "stack overflow", "abort": "(abort)"}.items():
            with self.subTest(kind=kind):
                text = self.break_with(f"break {kind}")[1]
                self.assertIn(expected, text)
                self.assertRegex(text, r"Where:   uz::")

    def test_editor_that_opens_again_shows_the_report_once(self):
        folder = self.break_with("run editor.crash")[0]
        shown, closed = play("state", "key escape", "wait 5", "state", extra=("--after-crash", str(folder)))
        self.assertIn("CrashOnPurpose", shown["crashReport"])
        self.assertIsNone(closed["crashReport"])


class ReopenTest(unittest.TestCase):
    def test_every_document_opens_by_its_tab_with_a_saved_layout(self):
        """A panel with a saved place is drawn in the very frame of the click that opens its document."""
        layout = PROGRAM.parent / "check-reopen.ini"
        self.addCleanup(layout.unlink, missing_ok=True)
        play(*(f"click {tab}" for tab in TABS.values()), "wait 400", layout=layout)
        for document, tab in TABS.items():
            with self.subTest(document=document):
                self.assertEqual(play(f"click {tab}", "wait 10", "state", layout=layout)[0]["document"], document)


class CardOfTheComputerTest(unittest.TestCase):
    def test_window_is_the_same_after_a_reset_of_the_graphics_card(self):
        """Windows resets the card when any program hangs it. The window stayed frozen, with the editor alive behind it."""
        for name in ("damagedhelmet.uzmat", "mushroom_idle.uzanim", "sponza.uzscene"):
            with self.subTest(document=name):
                before, after = (PROGRAM.parent / f"check-card-{when}.png" for when in ("before", "after"))
                for picture in (before, after):
                    self.addCleanup(picture.unlink, missing_ok=True)
                play(*open_file(name), "wait 60", f"shot {before.as_posix()}", "wait 3", "lose-card", "wait 60", f"shot {after.as_posix()}", "wait 3")
                with Image.open(before) as first, Image.open(after) as second:
                    self.assertGreater(max(ImageStat.Stat(second.convert("RGB")).stddev), 20)
                    self.assertLess(max(ImageStat.Stat(ImageChops.difference(first.convert("RGB"), second.convert("RGB"))).mean), 0.1)


class ViewTest(unittest.TestCase):
    """The bar over the scene."""
    PICTURES = Path(__file__).resolve().parent / "example/views"

    def test_every_view_mode_has_a_command_and_a_picture(self):
        source = (self.PICTURES.parents[1] / "src/scene/viewport.cpp").read_text(encoding="utf-8")
        modes = re.findall(r'^        \{"(\w+)", "[^"]+", "[^"]+", "', source, re.M)
        self.assertGreater(len(modes), 5)
        states = play(*(step for mode in modes for step in (f"run viewmode.{mode}", "state")))
        self.assertEqual([state["view"] for state in states], modes)
        self.assertEqual([mode for mode in modes if not (self.PICTURES / f"{mode}.jpg").exists()], [])

    def test_keys_change_the_view_mode(self):
        self.assertEqual([state["view"] for state in play("key alt+3", "state", "key alt+4", "state")], ["albedo", "lit"])

    def test_quality_changes_for_everything_or_for_one_group(self):
        together, mixed = play('click "Quality of the view. The game has its own"', "wait 5", 'click "Low"', "state", 'click "Medium:2"', "state")
        self.assertEqual((together["quality"], mixed["quality"]), (0, -1))

    def test_picture_has_only_the_view(self):
        folder = PROGRAM.parent / "pictures"
        before = set(folder.glob("*.png"))
        play("run view.picture", "wait 10")
        made = set(folder.glob("*.png")) - before
        for picture in made:
            self.addCleanup(picture.unlink)
        self.assertEqual(len(made), 1)
        width, height = struct.unpack(">II", made.pop().read_bytes()[16:24])
        self.assertTrue(1000 < width < 1400 and 600 < height < 900, (width, height))

    def test_view_starts_with_the_quality_of_the_settings(self):
        self.assertEqual(play("state", extra=["--set", "scene.quality=Medium"])[0]["quality"], 1)


class BuildTest(unittest.TestCase):
    def test_steps_run_one_after_the_other_until_the_package_is_ready(self):
        steps = ["Compile C++", "Compile shaders", "Cook assets", "Pack", "Keep symbols"]
        states = play("run build.package", *(step for name in steps for step in (f'until "build":"{name}"', "state")), "until Studio for", "state")
        self.assertEqual([state["build"] for state in states], [*steps, None])
        self.assertIn("Studio for Windows is ready, Development", states[-1]["log"])

    def test_cancel_stops_the_steps_that_are_left(self):
        running, second, canceled = play("run build.all", "state", "run build.package", "run build.cancel", "wait 30", "state")
        self.assertEqual(second, {"error": "command not available: build.package"}, "a second build started over the first")
        self.assertEqual([running["build"], canceled["build"]], ["Compile C++", None])


class SettingsTest(unittest.TestCase):
    """Defaults, then the file of the editor, then the file of the project."""
    MORE = 'click "More"'  # of "Largest file", the only number of the section
    LAYER_OF_THE_EDITOR = 'click "###SettingList/Editor"'

    def setUp(self):
        self.folder = PROGRAM.parent / f"check-settings-{self._testMethodName}"
        shutil.rmtree(self.folder, ignore_errors=True)
        self.folder.mkdir()
        self.addCleanup(shutil.rmtree, self.folder, ignore_errors=True)
        self.editor, self.project = self.folder / "editor-settings.json", self.folder / "project-settings.json"

    def play(self, *steps):
        return play(*steps, extra=["--settings", str(self.folder)])

    @staticmethod
    def read(path):
        return json.loads(path.read_text(encoding="utf-8"))

    def test_project_wins_over_the_editor(self):
        self.editor.write_text('{"scene.quality": "Low"}', encoding="utf-8")
        self.assertEqual(self.play("state")[0]["quality"], 0)
        self.project.write_text('{"scene.quality": "High"}', encoding="utf-8")
        self.assertEqual(self.play("state")[0]["quality"], 2)

    def test_change_goes_to_the_file_of_its_layer_and_undo_takes_it_back(self):
        self.play("run build.settings", "wait 5", self.MORE, "wait 60")
        self.assertEqual(self.read(self.project), {"package.file-size": 550})
        self.assertFalse(self.editor.exists())
        self.play("run build.settings", "wait 5", self.LAYER_OF_THE_EDITOR, "wait 5", self.MORE, "wait 60")
        self.assertEqual(self.read(self.editor), {"package.file-size": 550})
        self.play("run build.settings", "wait 5", self.MORE, "wait 60", "key ctrl+z", "wait 60")
        self.assertEqual(self.read(self.project), {"package.file-size": 550})

    def test_reset_goes_back_to_the_layer_below(self):
        self.project.write_text('{"package.file-size": 900}', encoding="utf-8")
        self.play("run build.settings", "wait 5", 'click "Go back to the editor: 500 MB"', "wait 60")
        self.assertEqual(self.read(self.project), {})

    def test_broken_file_is_kept_as_it_is(self):
        self.project.write_text('{"package.file-size": ', encoding="utf-8")
        self.play("run build.settings", "wait 5", self.MORE, "wait 60", "state")
        self.assertEqual(self.project.read_text(encoding="utf-8"), '{"package.file-size": ')

    def test_what_this_version_does_not_know_stays_in_the_file(self):
        self.project.write_text('{"of.the-future": 7}', encoding="utf-8")
        self.play("run build.settings", "wait 5", self.MORE, "wait 60")
        self.assertEqual(self.read(self.project), {"of.the-future": 7, "package.file-size": 550})

    def test_wrong_value_is_ignored(self):
        self.project.write_text('{"scene.quality": "Best", "package.file-size": "big"}', encoding="utf-8")
        self.assertEqual(self.play("state")[0]["quality"], 3)

    def test_shortcut_can_be_changed(self):
        self.editor.write_text('{"shortcut.viewmode.depth": "F7"}', encoding="utf-8")
        self.assertEqual(self.play("key f7", "state")[0]["view"], "depth")

    def test_every_setting_is_used_and_every_used_one_is_declared(self):
        """A setting that changes nothing, or a value of the code that is in no list, is found here."""
        folder = Path(__file__).resolve().parent
        sections = json.loads((folder / "settings/editor-default.json").read_text(encoding="utf-8"))["sections"]
        declared = {setting["id"] for section in sections for setting in section["settings"]}
        of_the_engine = {setting["id"]: setting["place"] for section in sections for setting in section["settings"] if setting.get("place", "").startswith("window.")}
        code = "".join(path.read_text(encoding="utf-8") for path in (folder / "src").rglob("*") if path.is_file())
        self.assertEqual({setting for setting in declared - of_the_engine.keys() if f'"{setting}"' not in code}, set())
        engine = (folder.parent / "runtime/engine/app/project_loader.cpp").read_text(encoding="utf-8")
        self.assertEqual({place for place in of_the_engine.values() if f'"{place.split(".")[-1]}"' not in engine}, set())
        used = set(re.findall(r'(?:On|Number|Text|Choice|Find)\("([a-z0-9]+\.[a-z-]+)"\)', code))
        self.assertGreater(len(used), 20)
        self.assertEqual(used - declared, set())


class GameTest(unittest.TestCase):
    def test_stop_brings_the_scene_back(self):
        before, playing, after = play("state", f"click {WINDOW_IN_PICTURE}", "run scene.play", "key delete", "state", "run scene.stop", "state")
        self.assertEqual((playing["play"], playing["entities"]), ("playing", before["entities"] - 1))
        self.assertEqual((after["play"], after["entities"], after["dirty"]), ("editing", before["entities"], False))


class AssetTest(unittest.TestCase):
    def test_mesh_can_be_dropped_in_the_scene_and_a_texture_cannot(self):
        mesh, texture = play('drag "Content browser/DamagedHelmetHQ" "Viewport/##scene"', "state", 'drag "Content browser/DH_HQ_BaseColor" "Viewport/##scene"', "state")
        self.assertEqual((mesh["entities"], mesh["undo"]), (27, "Place DamagedHelmetHQ"))
        self.assertEqual(texture["entities"], 27)
        self.assertIn("cannot be placed", texture["log"])


class SearchTest(unittest.TestCase):
    def test_finds_entities_commands_and_files(self):
        entity, command, document = play("key ctrl+p", "type column_b_02", "key enter", "state", "key ctrl+p", "type scene.play", "key enter", "state",
                                         "run scene.stop", "key ctrl+p", "type orbit", "key enter", "state")
        self.assertTrue(entity["selected"].endswith("Column_B_02"))
        self.assertEqual(command["play"], "playing")
        self.assertEqual(document["document"], "orbit_preview.lua")

    def test_typing_does_not_trigger_tools_or_delete(self):
        state = play("key ctrl+p", "type hhh", "key delete", "key escape", "state")[0]
        self.assertEqual((state["entities"], state["undo"]), (26, None))


def open_file(name):
    """Steps that open a document through the search."""
    return "key ctrl+p", f"type {name}", "key enter", "wait 40"


def end_with(line):
    """Steps that write a line at the end of the open file and save it."""
    return "key ctrl+end", "key enter", f"type {line}", "key ctrl+s"


class GameProcessTest(unittest.TestCase):
    PLAYING = "run scene.play", 'until "hud":2'

    def test_crash_ends_only_the_game_and_names_the_line(self):
        state = play(*self.PLAYING, "run game.crash", 'until "play":"editing"', "state")[0]
        self.assertEqual(state["crash"], "Access violation (0xC0000005)")
        self.assertRegex(state["crashPlace"], r"^sun_cycle\.lua:[1-9]")
        self.assertEqual((state["entities"], state["dirty"]), (26, False))

    def test_hung_game_can_be_ended(self):
        hung, ended = play(*self.PLAYING, "run game.hang", 'until "responding":false', "state", "wait 5", 'click "End the game"', "wait 5", "state")
        self.assertEqual((hung["play"], ended["play"], ended["crash"]), ("playing", "editing", "Not responding"))
        self.assertIn("You ended the game", ended["log"])

    def test_saved_script_goes_into_the_running_game(self):
        state = play(*self.PLAYING, *open_file("sun_cycle"), *end_with("-- changed"), "until reloaded", "state")[0]
        self.assertEqual((state["play"], state["log"]), ("playing", "sun_cycle.lua reloaded"))

    def test_script_with_an_error_does_not_replace_the_good_one(self):
        state = play(*self.PLAYING, *open_file("sun_cycle"), *end_with("end end"), "until version before", "state")[0]
        self.assertEqual((state["play"], state["hud"], state["problems"]), ("playing", 2, 1))


class MaterialTest(unittest.TestCase):
    OPEN = open_file("damagedhelmet.uzmat")

    def test_moved_and_deleted_node_come_back(self):
        moved, deleted, back = play(*self.OPEN, "drag 550 364 550 400", "state", "key delete", "wait 30", "state", "key ctrl+z", "state")
        self.assertEqual((moved["undo"], moved["nodes"]), ("Move nodes", 8))
        self.assertEqual((deleted["nodes"], deleted["links"], deleted["compiled"]), (7, 8, True))
        self.assertEqual((back["nodes"], back["links"]), (8, 9))

    def test_wire_replaces_the_one_that_was_there(self):
        state = play(*self.OPEN, "drag 667 400 1276 452", "wait 30", "state")[0]
        self.assertEqual((state["undo"], state["links"], state["compiled"]), ("Change connections", 9, True))

    def test_loop_is_refused(self):
        state = play(*self.OPEN, "drag 1058 216 839 216", "state")[0]
        self.assertEqual((state["undo"], state["log"]), (None, "A node cannot read itself"))

    def test_node_is_added_by_name(self):
        state = play(*self.OPEN, "right 1330 700", "type power", "wait 10", "key enter", "wait 30", "state")[0]
        self.assertEqual((state["undo"], state["nodes"], state["compiled"]), ("Add Power", 9, True))


class CodeTest(unittest.TestCase):
    OPEN = open_file("orbit_preview")

    @staticmethod
    def to_line(line):
        return ["key downarrow"] * (line - 1)

    def test_completion_writes_the_word(self):
        state = play(*self.OPEN, *self.to_line(10), "key end", "key enter", "type self.radius = math.c", "wait 10", "key enter", "state")[0]
        self.assertEqual((state["lineText"], state["undo"]), ("    self.radius = math.cos", "Complete math.cos"))

    def test_mistake_is_shown_while_typing(self):
        state = play(*self.OPEN, "key ctrl+end", "type end", 'until "problems":1', "state")[0]
        self.assertIn("'<eof>' expected", state["firstProblem"])

    def test_find_goes_to_the_next_match(self):
        state = play(*self.OPEN, "key ctrl+f", "type angle", "wait 10", "key enter", "state")[0]
        self.assertEqual((state["line"], state["dirty"]), (11, False))

    def test_go_to_line_changes_nothing(self):
        state = play(*self.OPEN, "key ctrl+g", "wait 5", "key ctrl+a", "type 12", "key enter", "wait 5", "state")[0]
        self.assertEqual((state["line"], state["lines"], state["dirty"]), (12, 38, False))

    def test_run_shows_the_result_and_the_failure(self):
        good = play(*self.OPEN, "key ctrl+enter", "until Done in", "state")[0]
        bad = play(*self.OPEN, *self.to_line(12), "key end", "key enter", "type error('boom')", "key ctrl+enter", "until Ended with", "state")[0]
        self.assertEqual((good["lines"], good["dirty"]), (38, False))
        self.assertIn("code 1", bad["terminal"])
        self.assertEqual((bad["line"], bad["problems"]), (13, 0), "it has to fail while it runs, not before")


class PoseTest(unittest.TestCase):
    def test_foot_moves_with_the_arrow_and_comes_back(self):
        moved, back = play(*open_file("mushroommonster.uzrig"), "click 1006 657", "drag 1006 610 1006 510", "wait 10", "state", "key ctrl+z", "state")
        self.assertEqual((moved["control"], moved["undo"]), ("leg_1_foot", "Move leg_1_foot"))
        self.assertGreater(moved["bone"][2] - back["bone"][2], 40)
        self.assertLess(moved["furthest"], 0.1)
        self.assertEqual(back["movedControls"], 0)

    def test_pose_makes_a_key_and_the_clip_plays(self):
        posed, playing = play(*open_file("mushroom_idle"), "click 704 736", "drag 958 265 958 200", "wait 5", "state", "key space", "wait 30", "state")
        self.assertEqual((posed["frame"], posed["keys"], posed["undo"]), (20, 9, "Key cap"))
        self.assertTrue(playing["playingClip"])

    def test_key_is_moved_and_deleted(self):
        moved, deleted, back = play(*open_file("mushroom_idle"), "drag 872 813 704 813", "state", "key delete", "state", "key ctrl+z", "state")
        self.assertEqual([moved["undo"], deleted["undo"]], ["Move key", "Delete key"])
        self.assertEqual([moved["keys"], deleted["keys"], back["keys"]], [8, 7, 8])


class PluginTest(unittest.TestCase):
    def test_lua_command_is_one_step_of_undo(self):
        done, undone = play('until align_tools.lua":"running', f"click {WINDOW_IN_PICTURE}", "run align.grid", "until Snap to a grid", "state", "key ctrl+z", "state")
        self.assertEqual((done["locationX"], done["undo"]), (250, "Snap to a grid of 50 cm"))
        self.assertEqual((undone["locationX"], undone["dirty"]), (260, False))

    def test_panel_adds_entities_and_python_numbers_their_names(self):
        add = 'click "Lamp row/Add lamps"', "wait 60"
        added, numbered = play('until lamp_row.lua":"running', 'until scene_report.py":"running', "run tools.plugins", "wait 10", 'click "Plugins/##row:4"', "wait 10",
                               'click "Panel: Lamp row"', "wait 60", *add, *add, *open_file("sponza.uzscene"), "state", "run report.names", "until Number repeated", "state")
        self.assertEqual((added["entities"], added["undo"]), (34, "Lamp row"))
        self.assertEqual((numbered["entities"], numbered["undo"]), (34, "Number repeated names"))

    def test_broken_plugin_stops_alone(self):
        state = play('until align_tools.lua":"running', 'until scene_report.py":"running', *open_file("align_tools"), *end_with("end end"), 'until align_tools.lua":"failed', "state")[0]
        self.assertEqual(state["plugins"], {"align_tools.lua": "failed", "lamp_row.lua": "running", "scene_report.py": "running", "turn_tools.lua": "available"})
        self.assertEqual(state["line"], 40)


def plugin_zip(id, folder="", manifest=None, entry="main.lua", code="editor.plugin { name = 'Test' }\neditor.log('it runs')\n"):
    """A plugin as the .zip that a person makes, or with everything in one folder as GitHub sends it."""
    about = {"id": id, "name": id.title(), "description": "Made by a check", "version": "2.1.0", "entry": entry} if manifest is None else manifest
    data = io.BytesIO()
    with zipfile.ZipFile(data, "w", zipfile.ZIP_DEFLATED) as file:
        file.writestr(folder + "uzplugin.json", json.dumps(about))
        file.writestr(folder + entry, code)
    return data.getvalue()


class FakeGitHub(BaseHTTPRequestHandler):
    """One official plugin among three repositories, and one repository of another person."""
    MANIFEST = json.dumps({"id": "fog-tools", "name": "Fog tools", "description": "Test", "version": "1.2.0", "entry": "fog.lua"})
    ANSWERS = {
        "/users/uzmigames/repos?per_page=100&page=1": json.dumps([{"name": "uzvfx"}, {"name": "uz-fog-tools"}, {"name": "netc"}]).encode(),
        "/uzmigames/uz-fog-tools/HEAD/uzplugin.json": MANIFEST.encode(),
        "/uzmigames/uz-fog-tools/zip/HEAD": plugin_zip("fog-tools", "uz-fog-tools-main/", entry="fog.lua"),
        "/someone/my-plugin/HEAD/uzplugin.json": b"{}",
        "/someone/my-plugin/zip/HEAD": plugin_zip("my-plugin", "my-plugin-main/"),
        "/someone/huge/HEAD/uzplugin.json": b"{}",
        "/someone/huge/zip/HEAD": bytes(17 << 20),
    }

    def do_GET(self):
        body = self.ANSWERS.get(self.path)
        self.send_response(200 if body else 404)
        self.send_header("Content-Length", str(len(body or b"")))
        self.end_headers()
        self.wfile.write(body or b"")

    def log_message(self, *_):
        pass


class PluginSourceTest(unittest.TestCase):
    OPEN = "run tools.plugins", 'until "repositories"', "wait 5"

    @classmethod
    def setUpClass(cls):
        cls.server = ThreadingHTTPServer(("127.0.0.1", 0), FakeGitHub)
        cls.address = f"http://127.0.0.1:{cls.server.server_port}"
        threading.Thread(target=cls.server.serve_forever, daemon=True).start()

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()
        cls.server.server_close()

    def add(self, source, *steps):
        return play(*self.OPEN, 'click "Plugins/Add your plugin"', "wait 5", f"type {source}", "key enter", *steps, github=self.address)

    def zip(self, name, data):
        """Puts a .zip in the folder of the build and takes it away after the check."""
        file = PROGRAM.parent / f"check-{name}.zip"
        file.write_bytes(data)
        self.addCleanup(file.unlink)
        return str(file)

    def test_official_plugin_is_found_and_installed(self):
        found, running = play(*self.OPEN, "state", 'click "Plugins/Install"', 'until "fog.lua":"running"', "state", github=self.address)
        self.assertEqual((found["repositories"], found["officialProblem"], found["plugins"]["fog.lua"]), (3, "", "available"))
        self.assertEqual(running["plugins"]["fog.lua"], "running")

    def test_without_network_the_installed_ones_stay(self):
        state = play(*self.OPEN, "state")[0]
        self.assertIn("did not answer", state["officialProblem"])
        self.assertEqual(state["plugins"]["align_tools.lua"], "running")

    def test_repository_of_the_person_runs_only_after_the_confirmation(self):
        review, running = self.add("https://github.com/someone/my-plugin", "until review", "wait 5", "state", 'click "Add your plugin/Add"', 'until "main.lua":"running"', "state")
        self.assertNotIn("main.lua", review["plugins"])
        self.assertEqual((running["plugins"]["main.lua"], running["add"]), ("running", "closed"))

    def test_zip_runs_after_the_confirmation(self):
        path = self.zip("good", plugin_zip("from-zip"))
        self.assertEqual(self.add(path, "until review", "wait 5", 'click "Add your plugin/Add"', 'until "main.lua":"running"', "state")[0]["plugins"]["main.lua"], "running")

    def test_what_is_not_a_plugin_is_refused_with_the_reason(self):
        no_entry = {"id": "a", "name": "A", "version": "1"}
        cases = [("someone/huge", "too large"), ("someone/nothing", "no public repository"), (self.zip("deep", plugin_zip("x", "deep/inside/")), "no uzplugin.json"), ("hello", "Write the address"),
                 (self.zip("broken", b"PK not a zip" * 20), "damaged"), (self.zip("cut", plugin_zip("cut")[40:]), "damaged"),
                 (self.zip("manifest", plugin_zip("a", manifest=no_entry)), "entry")]
        for source, reason in cases:
            with self.subTest(source=source):
                state = self.add(source, "until " + reason, "state")[0]
                self.assertEqual(state["add"], "ask")
                self.assertIn(reason, state["addProblem"])

    def test_own_plugin_cannot_take_the_place_of_an_official_one(self):
        path = self.zip("copy", plugin_zip("align-tools"))
        state = self.add(path, "until review", "wait 5", 'click "Replace version 1.0.0"', "wait 10", "state")[0]
        self.assertEqual((state["add"], state["plugins"]["align_tools.lua"]), ("review", "running"))
        self.assertNotIn("main.lua", state["plugins"])

    def test_removed_official_plugin_can_be_installed_again(self):
        removed, back = play(*self.OPEN, 'click "Plugin/Remove"', "wait 5", "state", 'click "Plugin/Install"', 'until "align_tools.lua":"running"', "state")
        self.assertEqual((removed["plugins"]["align_tools.lua"], back["plugins"]["align_tools.lua"]), ("available", "running"))


class AgentTest(unittest.TestCase):
    def test_proposal_changes_nothing_until_accepted_and_can_be_undone(self):
        asked, accepted, undone = play("run tools.agent", "wait 5", 'click "Make it a late afternoon"', "wait 5", 'until "agentAnswering":false', "wait 10", "state",
                                       'click "##agent/Accept"', "state", "key ctrl+z", "state")
        self.assertEqual((asked["agentWaiting"], asked["dirty"]), (1, False))
        self.assertEqual((accepted["agentWaiting"], accepted["undo"]), (0, "Agent: late afternoon"))
        self.assertFalse(undone["dirty"])


class CatalogueTest(unittest.TestCase):
    def test_item_is_added_and_placed(self):
        added, placed = play("run tools.catalogue", "wait 60", 'click "Catalogue/##tile:2"', 'click "Add to project"', 'until "assets":13', "wait 5", "state", 'click "Place in the scene"', "wait 20", "state")
        self.assertEqual((added["item"], added["entities"]), ("Sci-fi helmet", 26))
        self.assertEqual((placed["document"], placed["entities"], placed["undo"]), ("Sponza.uzscene", 27, "Place Sci-fi helmet"))


if __name__ == "__main__":
    unittest.main()
