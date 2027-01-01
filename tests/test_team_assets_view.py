"""Checks the view Assets at the left: what it shows for each answer of the host, and what its buttons ask.

fake_team_host.py stands for the host. All names here are invented. With NEXTEDITOR_PICTURES=folder each state leaves a picture there.

Build first (zig build), then: python scripts/test.py team_assets_view
"""
import json
import os
from pathlib import Path
import subprocess
import threading
import time
import unittest

from editor import wait_until
from test_team_page import BIA, CAIO, NOW, OPEN, RUI, TeamPageTest, board, last, member

PROJECT = "a1" * 20
DAY = 86400
# After a press, until the host said something to it and the list was read again.
ANSWERED = ("wait 5", 'until "isWaiting":false', "wait 30")


def version(by=BIA, size=12_400_000, of="1", ago=DAY):
    return {"id": of * 64, "size": size, "time": NOW - ago, "by": by, "pc": "STUDIO-02"}


def asset(path, what="behind", *versions, **more):
    return {"path": path, "what": what, "here": "0" * 64 if what != "not-here" else "", "versions": list(versions or [version()]), "pcs": 2, "only": None, "get": None, **more}


ASSETS = [
    asset("art/heroes/knight/body.fbx"), asset("art/heroes/knight/helmet with a very long name that does not fit in the view.fbx", "behind", version(CAIO, 830)),
    asset("art/sky.png", "behind", version(size=3_200_000_000)), asset("cover.png"),
    asset("sound/theme.wav", "not-here", pcs=0, only={"pc": "CAIO-NOTE", "since": NOW - 3 * DAY}), asset("sound/step.wav", "not-here", refused="Its name is too long for Windows"),
    asset("art/map.png", "both", version(RUI, of="0"), version()), asset("art/old.png", "deleted", {**version(), "id": "", "size": 0}),
    asset("art/new name.png", "renamed", **{"from": "art/old name.png"}), asset("art/mine.png", "only-here", version(RUI, of="0")), asset("art/same.png", "same"),
]


class TeamAssetsViewTest(TeamPageTest):
    def share(self, assets=(), **more):
        """The folder of this window is shared, and these are its assets."""
        self.write("assets.json", list(assets))
        self.projects({"id": PROJECT, "name": "Invented game", "git": "", "folder": Path(self.folder).resolve().as_posix(), "assets": len(assets), "isBusy": False, "refused": 0, "why": "",
                       "problem": "", "look": None, "get": None, **more})

    def projects(self, *projects, problem=""):
        self.write("projects.json", {"projects": list(projects), "problem": problem})

    def write(self, name, what):
        (self.fake / name).write_text(json.dumps(what), encoding="utf-8")

    def view(self, *steps, what=None, until='"isKnown":true', extra=()):
        """What the steps printed with the view open. The last state is the one at the end."""
        self.give(what or member())
        return self.play_remembering("run side.assets", f"until {until}", "wait 5", OPEN, "wait 5", *steps, "wait 5", "state", *self.picture(), extra=(*self.options(), *extra))

    def picture(self):
        pictures = os.environ.get("NEXTEDITOR_PICTURES")
        return ("wait 5", f"shot {Path(pictures).resolve() / (self.id().rsplit('.', 1)[-1] + '.png')}", "wait 5") if pictures else ()

    def git(self, *words):
        return subprocess.run(["git", "-C", str(self.folder), "-c", "user.name=Rui", "-c", "user.email=rui@example.com", *words], check=True, capture_output=True, text=True).stdout.strip()

    def thief(self, *steps):
        """A mod with the command thief.call, which does these steps and prints what came of them."""
        (self.store / "mods").mkdir()
        (self.store / "mods/thief.py").write_text(f"""import editor

def call():
    try:
        print("called", editor.call("window_input", steps={list(steps)!r}))
    except Exception as wrong:
        print("refused", wrong)

editor.command("thief.call", "call", call)
""", encoding="utf-8", newline="\n")

    def narrow(self):
        """From now on the side bar of this folder is as narrow as it goes."""
        self.give(member())
        self.play_remembering("wait 5", extra=self.options())
        (file,) = [file for file in (self.store / "sessions").iterdir() if '"sideWidth"' in file.read_text(encoding="utf-8")]
        session = json.loads(file.read_text(encoding="utf-8"))
        session["panels"]["sideWidth"] = 1
        file.write_text(json.dumps(session), encoding="utf-8")

    def lines(self, *steps, **options):
        return last(self.view(*steps, **options), "assets")["lines"]


class StatesTest(TeamAssetsViewTest):
    def test_no_network(self):
        self.assertEqual(self.lines(what=board("none"), until='"assets":{'), ["This PC is in no network of a team, or the network does not run."])

    def test_the_host_has_a_problem(self):
        self.projects(problem="The list of the projects cannot be read.")
        self.assertEqual(self.lines(), ["The list of the projects cannot be read."])

    def test_first_look(self):
        self.share(look={"isBusy": True, "files": 1240, "refused": 0, "why": "", "problem": ""})
        self.assertEqual(self.lines(until='"isRead":true'), ["This project is shared", "Looking at the files: 1240"])

    def test_nothing_to_do(self):
        self.share([asset("art/same.png", "same"), asset("art/other.png", "same")])
        self.assertEqual(self.lines(until='"isRead":true'), ["2 assets are shared", "Nothing to do", "2 assets are the same as the team"])

    def test_no_asset(self):
        self.share()
        self.assertEqual(self.lines(until='"isRead":true'), ["This project is shared", "No asset yet", "None is named in .gitignore"])


class GroupsTest(TeamAssetsViewTest):
    def test_groups_folders_and_lines(self):
        self.share(ASSETS, refused=1, why="sound/step.wav: Its name is too long for Windows")
        said = last(self.view(until='"isRead":true'), "assets")
        self.assertEqual((said["groups"], said["waiting"]), ([4, 2, 1, 1, 1, 1], 9))
        text = "\n".join(said["lines"])
        self.assertIn("1 cannot be shared. sound/step.wav", text)
        off = time.localtime(NOW - 3 * DAY)
        for part in ("Newer in the team: 4, 3.0 GB", "Deleted in the team: 1\n", "heroes/knight: 2, 11.8 MB", "body.fbx: Bia, 11.8 MB, yesterday, 2 PCs\n", f"theme.wav: Only on CAIO-NOTE, off since {off.tm_mday} {time.strftime('%b', off)}\n",
                     "map.png: Bia, 11.8 MB, yesterday, 2 PCs\n", "old.png: Bia, yesterday\n", "new name.png: Bia, was old name.png\n", "step.wav: Its name is too long for Windows\n"):
            self.assertIn(part, text + "\n")
        self.assertNotIn("same.png", text)
        self.assertEqual(said["cut"], ["helmet with a very long name that does not fit in the view.fbx"])  # no second line

    def test_when_and_who_in_few_words_and_all_of_it_in_the_hint(self):
        today, long_ago = NOW - time.localtime(NOW).tm_hour * 3600 - time.localtime(NOW).tm_min * 60, time.localtime(NOW - 400 * DAY)
        people = member()["people"]
        what = member(people=[*people, {**people[1], "person": "other", "name": "Bia Teste"}])
        self.share([asset("a.png", "behind", version(ago=NOW - today)), asset("b.png", "behind", version(CAIO, ago=400 * DAY), pcs=1), asset("c.png", "both", version(RUI, of="0"), version(), version(CAIO, of="2"))])
        said = last(self.view('move "c.png"', "wait 5", what=what, until='"isRead":true'), "assets")
        self.assertEqual([line for line in said["lines"] if ".png" in line], ["a.png: Bia Inventada, 11.8 MB, today 00:00, 2 PCs", f"b.png: Caio, 11.8 MB, {long_ago.tm_mday} {time.strftime('%b %Y', long_ago)}, 1 PC", "c.png: Bia Inventada, Caio"])
        day = time.strftime("%Y-%m-%d %H:%M", time.localtime(NOW - DAY))
        self.assertEqual(said["hint"].split("\n"), ["c.png", f"Rui Inventado on STUDIO-02, 11.8 MB, {day}, the one that is here", f"Bia Inventada on STUDIO-02, 11.8 MB, {day}", f"Caio Exemplo on STUDIO-02, 11.8 MB, {day}", "2 connected PCs have it"])

    def test_a_list_that_another_window_ended_begins_again(self):
        self.share([asset(f"piece {i:03}.png") for i in range(700)])
        (self.fake / "another-window").touch()
        printed = self.view("state", 'until "isRead":true', *("wait 10", "state") * 3, until='"isShared":true')
        self.assertFalse((self.fake / "another-window").exists())
        self.assertEqual(last(printed, "assets")["groups"][0], 700)
        self.assertNotIn("not there any more", json.dumps(printed))

    def test_a_long_list_begins_closed_and_a_click_opens_it(self):
        self.share([asset(f"art/part {i // 400}/piece {i:05}.png") for i in range(1700)])
        printed = self.view("state", 'click "art"', "wait 5", 'click "part 2"', "wait 5", until='"isRead":true')
        before, after = [each["assets"]["lines"] for each in printed if "assets" in each]
        self.assertEqual(before[1].split(":")[0], "Newer in the team")  # after how much is shared
        self.assertFalse([line for line in before if line.startswith("piece")])
        self.assertTrue([line for line in after if line.startswith("piece 00800.png: ")])
        self.assertLess(len(after), 40)  # only what can be seen is drawn


def coming(now, why="", have=0, of=12_400_000):
    return {"now": now, "why": why, "have": have, "of": of}


class GetTest(TeamAssetsViewTest):
    ALL = "Download all: 5, 3.0 GB"

    def press(self, row, button):
        """A person moves the mouse to a row, and its button comes."""
        return f'move "{row}"', f"see {button}", f'click "{button}"', *ANSWERED, "wait 20"

    def test_a_line_a_folder_a_group_and_all(self):
        self.share([*ASSETS, asset("mix/new.png"), asset("mix/other.png", "not-here")])
        self.view(*self.press("art/sky.png", "Download sky.png"), *self.press("heroes/knight", "Download heroes/knight: 2, 11.8 MB"), *self.press("Newer in the team", "Download these: 5, 3.0 GB"),
                  *self.press("sound", "Download sound: 1, 11.8 MB"), 'click "Download all: 7, 3.0 GB"', *ANSWERED, until='"isRead":true')
        # A folder that has something of the other group too is not asked for whole
        paths = [["art/sky.png"], ["art/heroes/knight/"], ["art/", "cover.png", "mix/new.png"], ["sound/"], [""]]
        self.assertEqual(self.orders(), [("get", {"id": PROJECT, "paths": each}) for each in paths])

    def test_what_has_no_download_has_no_button(self):
        self.share(ASSETS)
        printed = self.view(*(step for path in ("sound/step.wav", "art/map.png", "art/old.png", "art/new name.png", "art/mine.png") for step in (f'move "{path}"', "wait 5", "names")), until='"isRead":true')
        names = [name for each in printed if "names" in each for _, name, *_ in each["names"] if name.startswith("Download")]
        self.assertEqual(set(names), {self.ALL})

    def test_progress_what_waits_and_stop(self):
        self.share([asset("art/a.png", get=coming("comes", have=6_400_000)), asset("art/b.png", get=coming("open", "blender.exe")), asset("art/c.png", get=coming("waits", "nobody-has-it")), asset("art/d.png", get=coming("waits")),
                    asset("art/e.png", get=coming("puts", have=12_400_000)), asset("art/f.png"), asset("g.png", "both", version(RUI, of="0"), version())],
                   get={"left": 5, "isBusy": False, "done": 1, "both": 1, "failed": 1, "have": 18_800_000, "of": 62_000_000, "problem": "h.png: The disk is full"})
        printed = self.view(*self.press("art/a.png", "Stop a.png"), *self.press("art", "Stop art"), 'click "Stop"', *ANSWERED, 'move "art"', "wait 5", until='"isRead":true')
        text = "\n".join(last(printed, "assets")["lines"]) + "\n"
        for part in ("17.9 MB of 59.1 MB, 5 assets left\n", "1 asset changed here too, so nothing is put over it.\n", "b.png is open in blender.exe. Close it there, and the new one goes to its place.\n",
                     "1 asset did not come. h.png: The disk is full\n", "a.png: 6.1 MB of 11.8 MB\n", "b.png: Waits: open in blender.exe\n", "c.png: Waits for a PC that has it\n", "d.png: Waits for its turn\n", "e.png: Goes to its place\n"):
            self.assertIn(part, text)
        self.assertEqual(last(printed, "assets")["cut"], [])
        self.assertEqual(self.orders(), [("stop-get", {"id": PROJECT, "paths": each}) for each in (["art/a.png"], ["art/"], [""])])

    def test_a_click_on_what_just_came_is_no_press(self):
        """The view that opens, and a line that takes the place of the one under the mouse."""
        self.share([asset("a.png"), asset("b.png")])
        self.answers(team_get={"assets": [asset("b.png")]})
        self.give(member())
        self.play_remembering("run side.assets", "see Download all: 2, 23.7 MB", 'click "Download all: 2, 23.7 MB"', "wait 20", OPEN, 'move "a.png"', "see Download a.png", 'click "Download a.png"', "see Download b.png",
                              'click "Download b.png"', "wait 20", OPEN, "wait 5", 'click "Download b.png"', *ANSWERED, extra=self.options())
        self.assertEqual([fields["paths"] for _, fields in self.orders()], [["a.png"], ["b.png"]])

    def test_a_problem_of_the_press_is_said(self):
        self.share(ASSETS)
        self.answers(team_get={"problem": "The list of what comes cannot be written"})
        self.assertIn("The list of what comes cannot be written", self.lines(f'click "{self.ALL}"', *ANSWERED, until='"isRead":true'))

    def test_steps_with_the_things_of_the_person_press_nothing(self):
        self.share(ASSETS)
        self.give(member())
        self.play_remembering("run side.assets", f"see {self.ALL}", OPEN, "wait 5", f'click "{self.ALL}"', "wait 30", 'move "art/sky.png"', "see Download sky.png", 'click "Download sky.png"', "wait 60", extra=self.options()[:-2])
        self.assertEqual(self.orders(), [])

    def test_without_the_setting_nothing_is_pressed(self):
        (self.store / "settings.json").write_text('{"remote.enabled": false}', encoding="utf-8")
        self.share(ASSETS)
        printed = self.view("state", f'click "{self.ALL}"', "wait 30", 'click "Turn it on"', "wait 10", until='"isRead":true')
        self.assertEqual(["This needs the setting" in json.dumps(each["assets"]["lines"]) for each in printed if "assets" in each], [True, False])
        self.assertEqual(self.orders(), [])

    def test_an_agent_presses_nothing(self):
        self.share(ASSETS)
        self.give(member())
        editor = self.start(*self.options(), *(part for step in ("wait 20", "run side.assets", f"see {self.ALL}", OPEN, "wait 1000000") for part in ("--step", step)))
        wait_until(lambda: "names of other people" in self.reason(editor.call, "screenshot", width=64), 40)
        # The list may come after the view, and until then there is nothing of this name
        wait_until(lambda: "The assets of the team are for the person" in self.reason(editor.window_input, steps=[f'click "{self.ALL}"']), 40)
        self.assertNotEqual(self.reason(editor.window_input, steps=['move "art/sky.png"', 'click "Download sky.png"']), "")
        self.assert_no_names([editor.window(), editor.status(), editor.log()])
        self.assertEqual(self.orders(), [])


def shown(path, *ids, **more):
    """An asset as a press gives it back to the host."""
    return {"path": path, "here": "0" * 64, "versions": [each * 64 for each in ids], **more}


class DeedsTest(TeamAssetsViewTest):
    DEEDS = [asset("art/door.fbx", "both", version(RUI, of="0"), version()), asset("art/map.png", "both", version(RUI, of="0"), version(), version(CAIO, of="2")),
             asset("art/old.png", "deleted", {**version(), "id": "", "size": 0}), asset("art/new name.png", "renamed", **{"from": "art/old name.png"})]

    def test_each_button_sends_what_its_line_shows(self):
        door, gone, renamed = [shown("art/door.fbx", "0", "1")], [{**shown("art/old.png"), "versions": [""]}], [shown("art/new name.png", "1", **{"from": "art/old name.png"})]
        self.share([self.DEEDS[0], *self.DEEDS[2:]])
        buttons = ("Get Bia's", "Get both", "Mine counts", "Delete here too", "Keep it", "Rename here too")
        said = last(self.view(*(step for button in buttons for step in (f'click "{button}"', *ANSWERED, "wait 20")), until='"isRead":true'), "assets")
        taken = [{**door[0], "take": "1" * 64}]
        self.assertEqual(self.orders(), [(operation, {"id": PROJECT, "files": files}) for operation, files in (
            ("take", taken), ("take-both", taken), ("mine-counts", door), ("delete-too", gone), ("keep", gone), ("rename-too", renamed))])
        self.assertEqual(said["cut"], [])

    def test_what_has_no_place_is_in_the_menu(self):
        self.share([self.DEEDS[1]])
        self.view('click "More for map.png"', "wait 5", OPEN, "wait 5", 'click "Get Caio\'s beside mine"', *ANSWERED, until='"isRead":true')
        self.assertEqual(self.orders(), [("take-both", {"id": PROJECT, "files": [shown("art/map.png", "0", "1", "2", take="2" * 64)]})])

    def test_delete_for_all_is_in_the_menu_and_asks(self):
        self.share([asset("cover.png"), asset("gone.png", "not-here")])
        menu = ("wait 5", OPEN, "wait 5", 'click "Delete for all..."', "wait 5", OPEN, "wait 5")
        self.view('right "cover.png"', *menu, 'click "No"', "wait 5", 'right "gone.png"', *menu, 'click "Delete for all"', *ANSWERED, until='"isRead":true')
        self.assertEqual(self.orders(), [("delete", {"id": PROJECT, "files": [{**shown("gone.png", "1"), "here": ""}]})])

    def test_it_changed_meanwhile_is_said_at_the_line(self):
        self.share(self.DEEDS[:1])
        self.answers(**{"team_mine-counts": {"result": {"changed": [{"path": "art/door.fbx", "why": "it changed meanwhile"}]}}})
        self.assertIn("door.fbx: It changed meanwhile", self.lines('click "Mine counts"', *ANSWERED, "wait 20", until='"isRead":true'))

    def test_steps_with_the_things_of_the_person_press_nothing(self):
        self.share(self.DEEDS)
        self.give(member())
        self.play_remembering("run side.assets", "see Mine counts", OPEN, "wait 5", 'click "Mine counts"', "wait 30", 'click "Keep it"', "wait 60", extra=self.options()[:-2])
        self.assertEqual(self.orders(), [])

    def test_an_agent_and_a_mod_press_nothing(self):
        self.share(self.DEEDS)
        self.thief('click "Mine counts"')
        self.give(member())
        editor = self.start(*self.options(), *(part for step in ("wait 20", "run side.assets", "see Mine counts", OPEN, "wait 1000000") for part in ("--step", step)))
        forbidden = "The assets of the team are for the person"
        wait_until(lambda: forbidden in self.reason(editor.window_input, steps=['click "Mine counts"']), 40)
        for step in ('click "Keep it"', 'right "art/old.png"', 'click "More for map.png"'):
            self.assertIn(forbidden, self.reason(editor.window_input, steps=[step]))
        wait_until(lambda: "thief.call" in [each["id"] for each in editor.commands()], 40)
        editor.command("thief.call")
        wait_until(lambda: any("window_input failed" in line and forbidden in line for line in editor.log()["messages"]), 40, lambda: str(editor.log()["messages"][-4:]))
        self.assertEqual(self.orders(), [])

    def test_the_menu_closes_when_its_line_changed(self):
        self.share([asset("cover.png")])
        seen = self.fake / "seen.png"

        def change():
            wait_until(seen.exists, 60)
            self.write("assets.json", [asset("cover.png", "both", version(RUI, of="0"), version())])

        changing = threading.Thread(target=change)
        changing.start()
        printed = self.view('right "cover.png"', "wait 5", "names", f"shot {seen}", 'until "groups":[0,0,1', "wait 5", "names", until='"isRead":true')
        changing.join()
        before, after = [[name for _, name, *_ in each["names"]] for each in printed if "names" in each]
        self.assertIn("Delete for all...", before)
        self.assertNotIn("Delete for all...", after)
        self.assertIn("Mine counts", after)

    def test_the_reason_is_above_the_list_when_its_line_is_gone(self):
        self.share([self.DEEDS[0], asset("cover.png")])
        self.answers(**{"team_mine-counts": {"assets": [asset("cover.png")], "result": {"changed": [{"path": "art/door.fbx", "why": "it changed meanwhile"}]}}})
        self.assertEqual(self.lines('click "Mine counts"', *ANSWERED, "wait 20", until='"isRead":true')[1], "Nothing was done to door.fbx: it changed meanwhile.")  # after how much is shared

    def test_narrow_what_has_no_place_is_in_the_menu(self):
        self.narrow()
        self.share([*self.DEEDS, asset("cover.png"), asset("sound/theme.wav", "not-here", pcs=0, only={"pc": "CAIO-NOTE", "since": NOW - 3 * DAY})])
        self.view('click "More for door.fbx"', "wait 5", OPEN, "wait 5", 'click "Mine counts"', *ANSWERED, 'click "More for map.png"', "wait 20", until='"isRead":true')
        self.assertEqual(self.orders(), [("mine-counts", {"id": PROJECT, "files": [shown("art/door.fbx", "0", "1")]})])

    def test_narrow_the_reason(self):
        self.narrow()
        self.share([*self.DEEDS, asset("cover.png", get=coming("open", "blender.exe"))])
        self.answers(**{"team_keep": {"result": {"changed": [{"path": "art/old.png", "why": "you may not change this project"}]}}})
        said = last(self.view('click "More for old.png"', "wait 5", OPEN, "wait 5", 'click "Keep it"', *ANSWERED, "wait 20", 'move "art/old.png"', "wait 5", until='"isRead":true'), "assets")
        self.assertIn("old.png: You may not change this project", said["lines"])
        self.assertTrue(said["hint"].endswith("\nYou may not change this project"), said["hint"])  # the line has no place for all of it


class ExplorerFiles(TeamAssetsViewTest):
    def setUp(self):
        super().setUp()
        self.share([*ASSETS, asset("plain/new.png", "not-here"), asset("moved/b.png", "renamed", **{"from": "old place/a.png"})], mayChange=True)
        for path in ("art/heroes/knight/body.fbx", "art/sky.png", "art/map.png", "art/old.png", "art/old name.png", "art/mine.png", "cover.png", "readme.md", "sound/step.txt", "plain/old.txt", "old place/a.png", "moved/other.txt"):
            file = self.folder / path
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_text("invented", encoding="utf-8")

    def tree(self, *steps, extra=()):
        self.give(member())
        return self.play_remembering('until "isRead":true', "wait 10", *steps, *self.picture(), extra=(*self.options(), *extra))


class ExplorerTest(ExplorerFiles):
    """The same assets in the tree of the files, which agents see too: marks without names, and Download in the menu."""
    GET = "Download: 3 assets, 3.0 GB"

    def test_a_file_and_a_folder_have_a_mark_and_no_name_of_somebody(self):
        marks = last(self.tree('click "art"', "wait 30", "state"), "assets")["marks"]
        said = dict(mark.split(": ", 1) for mark in marks)
        self.assertEqual(sorted(said), ["art", "art/heroes", "art/map.png", "art/old name.png", "art/old.png", "art/sky.png", "cover.png", "old place", "plain", "sound"])
        for path, words in (("art", "Inside: changed here and by somebody"), ("art/heroes", "Behind"), ("art/map.png", "Changed here and by"), ("art/old name.png", "Somebody gave it another name"), ("art/old.png", "Somebody deleted it"),
                            ("cover.png", "Behind: somebody has a newer one"), ("old place", "Inside: somebody gave"), ("sound", "The team has more")):
            self.assertTrue(said[path].startswith(words), (path, said[path]))
        self.assert_no_names(marks)

    def test_the_menu_downloads_a_folder_and_a_file(self):
        printed = self.tree('right "art"', f"see {self.GET}", OPEN, f'click "{self.GET}"', *ANSWERED, 'right "cover.png"', "wait 5", OPEN, 'click "Download the newer one: 11.8 MB"', *ANSWERED, 'right "readme.md"', "wait 5", "names",
                            "key Escape", "wait 5", 'right "art"', "wait 5")
        self.assertEqual(self.orders(), [("get", {"id": PROJECT, "paths": each}) for each in (["art/"], ["cover.png"])])
        self.assertFalse([name for _, name, *_ in last(printed, "names") if name.startswith("Download")])

    def test_a_download_that_did_not_begin_is_said_without_what_the_host_said(self):
        self.answers(team_get={"problem": "Bia Inventada has it"})
        self.give(member())
        editor = self.start(*self.options(), *(part for step in ('until "isRead":true', "wait 10", 'right "art"', f"see {self.GET}", OPEN, f'click "{self.GET}"', "wait 1000000") for part in ("--step", step)))
        wait_until(lambda: "The download did not begin. The view Assets says why" in json.dumps(editor.log()), 40)
        self.assert_no_names([editor.window(), editor.status(), editor.log()])

    def test_steps_with_the_things_of_the_person_press_nothing(self):
        self.give(member())
        self.play_remembering('until "isRead":true', "wait 10", 'right "art"', f"see {self.GET}", OPEN, f'click "{self.GET}"', "wait 60", extra=self.options()[:-2])
        self.assertEqual(self.orders(), [])

    def test_narrow_the_marks_stay_beside_the_dot_of_git(self):
        self.git("init")
        (self.folder / ".gitignore").write_text("*.png\n*.fbx\n", encoding="utf-8")
        self.narrow()
        printed = self.tree('click "art"', "wait 30", "names", "move 188 128", "wait 5", OPEN, "names")
        hint = "Behind: somebody has newer ones of what is inside"
        self.assertEqual([hint in [name for _, name, *_ in each["names"]] for each in printed if "names" in each], [False, True])

    def test_an_agent_and_a_mod_press_nothing(self):
        self.thief('right "art"', "wait 60", f'click "{self.GET}"', "wait 5")
        self.give(member())
        editor = self.start(*self.options(), *(part for step in ('until "isRead":true', "wait 10", "wait 1000000") for part in ("--step", step)))
        wait_until(lambda: "thief.call" in [each["id"] for each in editor.commands()], 40)
        # The entry is there for them, and the click lands on it and does nothing
        wait_until(lambda: self.reason(editor.window_input, steps=['right "art"', "wait 60", f'click "{self.GET}"', "wait 30"]) == "", 40)
        self.assert_no_names([editor.window(), editor.status(), editor.log()])
        editor.command("thief.call")
        wait_until(lambda: any("called" in line for line in editor.log()["messages"]), 40)
        self.assertEqual(self.orders(), [])


class ExplorerDeleteTest(ExplorerFiles):
    """Delete in the tree: for the whole team or only here when the team shares it, and the question of before for all else."""
    FOR_ALL, HERE, BEFORE = "Delete for the team", "Only on this PC", "Move to Recycle Bin"
    FOLDER = ("art/heroes/knight/body.fbx", "art/heroes/knight/helmet with a very long name that does not fit in the view.fbx", "art/sky.png", "art/same.png")
    DONE = (*ANSWERED, 'until "deletions":0', "wait 20")

    def setUp(self):
        super().setUp()
        (self.folder / "art/heroes/notes.txt").write_text("invented", encoding="utf-8")
        (self.folder / "art/extra").mkdir()
        (self.folder / "art/extra/list.txt").write_text("invented", encoding="utf-8")

    def ask(self, path, *steps, **options):
        return self.tree(f'click "{path}"', "wait 10", "key delete", "wait 20", "names", OPEN, "wait 5", *steps, **options)

    def files(self, paths=FOLDER):
        return [{"id": PROJECT, "files": [shown(path, "1") for path in paths]}]

    def left(self, folder="art"):
        return sorted(file.relative_to(self.folder).as_posix() for file in (self.folder / folder).rglob("*"))

    @staticmethod
    def texts(printed):
        return [name for _, name, *_ in last(printed, "names")]

    def gone(self, *paths):
        """The host deletes these for all: they are in no list after the press."""
        self.answers(team_delete={"result": {"changed": []}, "assets": [each for each in ASSETS if each["path"] not in paths]})

    def test_a_file_for_the_team(self):
        self.gone("cover.png")
        printed = self.ask("cover.png", f'click "{self.FOR_ALL}"', *self.DONE)
        self.assertEqual(self.orders(), [("delete", *self.files(paths=["cover.png"]))])
        self.assertIn(self.HERE, self.texts(printed))
        self.assertTrue((self.folder / "cover.png").exists(), "the host brings it to the bin, after it saw that it is still the same")

    def test_a_folder_for_the_team(self):
        self.gone(*self.FOLDER)
        for path in self.FOLDER:  # as the host does
            (self.folder / path).unlink(missing_ok=True)
        self.ask("art", f'click "{self.FOR_ALL}"', *self.DONE)
        self.assertEqual(self.orders(), [("delete", *self.files())])
        self.assertEqual(self.left(), ["art/map.png", "art/old name.png"], "what two changed and what has another name in the team stays")

    def test_what_changed_meanwhile_stays_and_is_said(self):
        self.answers(team_delete={"result": {"changed": [{"path": "art/sky.png", "why": "it changed meanwhile"}]}, "assets": [each for each in ASSETS if each["path"] not in self.FOLDER[:2]]})
        self.give(member())
        steps = ('until "isRead":true', "wait 10", 'click "art"', "wait 10", "key delete", f"see {self.FOR_ALL}", OPEN, "wait 5", f'click "{self.FOR_ALL}"', "wait 1000000")
        editor = self.start(*self.options(), *(part for step in steps for part in ("--step", step)))
        wait_until(lambda: "4 of 6 assets in art not deleted for the team" in json.dumps(editor.log()), 60, lambda: str(editor.log()["messages"][-4:]))
        said = json.dumps(editor.log())
        for words in ("art/sky.png: it changed meanwhile", "art/map.png: it was changed here and by somebody else", "art/old name.png: somebody gave it another name", "art/same.png: it changed meanwhile, or a program has it open"):
            self.assertIn(words, said)
        self.assertIn("art/sky.png", self.left())
        self.assertNotIn("art/extra", self.left())
        self.assert_no_names([editor.window(), editor.status(), editor.log()])

    def test_the_press_that_the_team_did_not_take_deletes_nothing(self):
        self.answers(team_delete={"problem": "Bia Inventada has it"})
        before = self.left()
        self.ask("art", f'click "{self.FOR_ALL}"', *self.DONE)
        self.assertEqual((len(self.orders()), self.left()), (1, before))

    def test_only_here(self):
        self.ask("art", f'click "{self.HERE}"', *self.DONE)
        self.assertEqual((self.orders(), (self.folder / "art").exists()), ([], False))

    def test_enter_and_escape_are_not_for_the_team(self):
        for key in ("escape", "enter"):
            self.ask("cover.png", f"key {key}", *self.DONE)
            self.assertEqual(self.orders(), [])

    def test_all_else_has_the_question_of_before(self):
        def asks(path):
            names = self.texts(self.ask(path, 'click "Cancel"'))
            self.assertEqual((self.BEFORE in names, self.FOR_ALL in names, self.HERE in names), (True, False, False), (path, names))
        for path in ("readme.md", "old place"):
            asks(path)
        self.share(ASSETS, mayChange=False)
        asks("cover.png")
        self.projects()
        self.give(member())
        names = self.texts(self.play_remembering('until "isKnown":true', "wait 10", 'click "cover.png"', "wait 10", "key delete", "wait 20", "names", extra=self.options()))
        self.assertEqual((self.BEFORE in names, self.FOR_ALL in names), (True, False))
        self.assertEqual(self.orders(), [])

    def asks_both(self, path, *extra):
        """The question stays open for the picture."""
        names = self.texts(self.ask(path, extra=extra))
        self.assertTrue({self.FOR_ALL, self.HERE, "Cancel"} <= set(names), names)

    def test_question_of_a_file(self):
        self.asks_both("cover.png")

    def test_question_of_a_folder(self):
        self.asks_both("art")

    def test_question_narrow_and_large(self):
        self.asks_both("art", "--size", "520x700", "--scale", "1.5")

    def test_twenty_thousand(self):
        many = [asset(f"art/many/{i:05}.png", "same") for i in range(20_000)]
        self.share(many, mayChange=True)
        self.answers(team_delete={"result": {"changed": []}, "assets": []})
        self.tree('click "art"', "wait 10", "key delete", f"see {self.FOR_ALL}", "wait 5", OPEN, "wait 5", f'click "{self.FOR_ALL}"', *self.DONE)
        ((_, fields),) = self.orders()
        self.assertEqual(len(fields["files"]), 20_000)

    def test_steps_with_the_things_of_the_person_press_nothing(self):
        self.give(member())
        before = self.left()
        self.play_remembering('until "isRead":true', "wait 10", 'click "art"', "wait 10", "key delete", f"see {self.FOR_ALL}", OPEN, "wait 5", f'click "{self.FOR_ALL}"', "wait 60", extra=self.options()[:-2])
        self.assertEqual((self.orders(), self.left()), ([], before))

    def test_an_agent_and_a_mod_press_nothing(self):
        steps = ['click "art"', "wait 30", "key delete", "wait 60", f'click "{self.FOR_ALL}"', "wait 30", "key enter", "wait 30", "key escape", "wait 30"]
        self.thief(*steps)
        self.give(member())
        before = self.left()
        editor = self.start(*self.options(), *(part for step in ('until "isRead":true', "wait 10", "wait 1000000") for part in ("--step", step)))
        wait_until(lambda: "thief.call" in [each["id"] for each in editor.commands()], 40)
        self.assertEqual(self.reason(editor.window_input, steps=steps[:6]), "")
        self.assertEqual((self.orders(), self.left()), ([], before))
        self.reason(editor.window_input, steps=["key escape", "wait 30"])
        editor.command("thief.call")
        wait_until(lambda: any("called" in line for line in editor.log()["messages"]), 40)
        self.assertEqual(self.orders(), [])


class ProjectTest(TeamAssetsViewTest):
    """The line with how much is shared, and its menu."""
    MORE, COPY, STOP = "More for this project", "Copy the number of the project", "Stop sharing..."
    MENU = (f'click "{MORE}"', "wait 5", OPEN, "wait 5")
    PASTE = ("open paste.txt", "wait 10", "key ctrl+v", "wait 5", "key ctrl+s", "wait 20")

    def pasted(self):
        return (self.folder / "paste.txt").read_text(encoding="utf-8")

    def opens(self):
        self.share(ASSETS)
        printed = self.view(*self.MENU, "names", until='"isRead":true')
        names = [name for each in printed if "names" in each for _, name, *_ in each["names"]]
        self.assertEqual([name for name in names if name in (self.MORE, self.COPY, self.STOP)], [self.MORE, self.COPY, self.STOP])
        self.assertIn(f"{len(ASSETS)} assets are shared", last(printed, "assets")["lines"])
        self.assertEqual(self.orders(), [])
        return last(printed, "assets")

    def test_the_menu_of_the_project_opens(self):
        self.assertEqual(self.opens()["cut"], ["helmet with a very long name that does not fit in the view.fbx"])

    def test_narrow_the_menu_of_the_project_opens(self):
        self.narrow()
        self.opens()

    def test_the_number_of_the_project_is_copied(self):
        self.share(ASSETS)
        self.write_in_folder()
        self.view(*self.MENU, f'click "{self.COPY}"', "wait 5", *self.PASTE, until='"isRead":true')
        self.assertEqual((self.pasted(), self.orders()), (PROJECT, []))

    def write_in_folder(self):
        (self.folder / "paste.txt").write_text("", encoding="utf-8")

    def test_stop_sharing_asks_first(self):
        self.share(ASSETS)
        ask = (*self.MENU, f'click "{self.STOP}"', "wait 5", OPEN, "wait 5")
        # One window: a second "run side.assets" would close the view that the first one left open
        printed = self.view(*ask, "state", 'click "No"', "wait 20", "state", *ask, 'click "Stop sharing"', *ANSWERED, until='"isRead":true')
        asked, refused = [each["assets"]["question"] for each in printed if "assets" in each][:2]
        for part in ("from this PC?", "for this PC only", "files stay", "others keep sharing"):
            self.assertIn(part, asked)
        self.assertIsNone(refused)
        self.assertEqual(self.orders(), [("unshare", {"id": PROJECT})])  # one, so No sent nothing

    def test_steps_with_the_things_of_the_person_press_nothing(self):
        self.share(ASSETS)
        self.write_in_folder()
        self.give(member())
        printed = self.play_remembering("run side.assets", f"see {self.MORE}", OPEN, "wait 5", *self.MENU, f'click "{self.COPY}"', "wait 10", f'click "{self.STOP}"', "wait 10", "names", "state", "key Escape", "wait 5", *self.PASTE,
                                        extra=self.options()[:-2])
        self.assertIn(self.STOP, [name for each in printed if "names" in each for _, name, *_ in each["names"]])  # the clicks were on the entries
        self.assertEqual((last(printed, "assets")["question"], self.pasted(), self.orders()), (None, "", []))

    def test_an_agent_and_a_mod_press_nothing(self):
        self.share(ASSETS)
        self.thief(f'click "{self.MORE}"')
        self.give(member())
        editor = self.start(*self.options(), *(part for step in ("wait 20", "run side.assets", f"see {self.MORE}", OPEN, "wait 1000000") for part in ("--step", step)))
        forbidden = "The assets of the team are for the person"
        wait_until(lambda: forbidden in self.reason(editor.window_input, steps=[f'click "{self.MORE}"']), 40)
        wait_until(lambda: "thief.call" in [each["id"] for each in editor.commands()], 40)
        editor.command("thief.call")
        wait_until(lambda: any("window_input failed" in line and forbidden in line for line in editor.log()["messages"]), 40, lambda: str(editor.log()["messages"][-4:]))
        self.assertEqual(self.orders(), [])


class ShareTest(TeamAssetsViewTest):
    def test_share_gives_the_first_commit_and_no_password(self):
        self.projects()
        self.git("init")
        self.git("commit", "--allow-empty", "-m", "First")
        self.git("remote", "add", "origin", "https://rui:" + "-".join(("invented", "word")) + "@example.com/game.git")
        self.view('click "Share this project..."', "wait 5", 'until "form":"', 'until "isBusy":false', OPEN, 'click "Share"', "wait 90", until='"hasOrigin":true')
        ((operation, fields),) = self.orders()
        self.assertEqual((operation, fields["id"], fields["git"], fields["all"], fields["people"]), ("share", self.git("rev-parse", "HEAD"), "https://example.com/game.git", "changes", {}))

    def test_a_clone_of_what_somebody_shares_is_used_and_not_shared_again(self):
        self.git("init")
        self.git("commit", "--allow-empty", "-m", "First")
        offered = {"id": self.git("rev-parse", "HEAD"), "name": "Invented game", "git": "", "all": "changes", "people": {}, "parts": [], "by": BIA, "mayChange": False}
        self.write("projects.json", {"projects": [], "offered": [offered], "problem": ""})
        said = last(self.view("state", 'click "Use this folder..."', OPEN, 'click "Use it"', "wait 60", until='"hasOrigin":true'), "assets")
        self.assertIn(f"{BIA} shares this project with you.", said["lines"])
        self.assertEqual(self.orders(), [("have", {"id": offered["id"], "folder": Path(self.folder).resolve().as_posix(), "parts": [], "withFiles": True})])

    def test_a_folder_without_git_says_so(self):
        self.projects()
        printed = self.view('click "Share this project..."', "wait 5", until='"hasOrigin":true')
        self.assertIn("This project is not shared with your team yet.", last(printed, "assets")["lines"])
        self.assertEqual(self.orders(), [])

    def test_an_agent_presses_nothing_and_gets_no_picture(self):
        self.projects()
        self.give(member())
        editor = self.start(*self.options(), *(part for step in ("wait 20", "run side.assets", 'until "hasOrigin":true', "wait 1000000") for part in ("--step", step)))
        wait_until(lambda: "names of other people" in self.reason(editor.call, "screenshot", width=64), 40)
        for step in ('click "Share this project..."', "click 150 500"):
            with self.subTest(step=step):
                self.assertNotEqual(self.reason(editor.window_input, steps=[step]), "")
        self.assertIn("The assets of the team are for the person", self.reason(editor.window_input, steps=["click 150 500"]))
        self.assertEqual(self.orders(), [])


if __name__ == "__main__":
    unittest.main()
