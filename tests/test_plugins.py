"""Checks the plugins of a project: made, added, allowed, run and removed.

Build first (zig build), then: python -m unittest test_plugins.py
"""
import json
import re
import time
import unittest

from test_editor import FakeGitHub, plugin_zip
from test_remote import RemoteTest
from http.server import ThreadingHTTPServer
import threading

MANIFEST = {"id": "try", "name": "Try", "description": "For a check", "version": "1.0.0", "entry": "main.lua"}
SETTINGS = "--settings"
MIDDLE = "wait 5"


class PluginBase(RemoteTest):
    def put(self, files, folder_name="try", **about):
        """Writes a plugin into the project, as git would."""
        folder = self.folder / "plugins" / folder_name
        folder.mkdir(parents=True, exist_ok=True)
        (folder / "uzplugin.json").write_text(json.dumps({**MANIFEST, "id": folder_name, **about}), encoding="utf-8")
        for name, text in files.items():
            (folder / name).parent.mkdir(parents=True, exist_ok=True)
            (folder / name).write_text(text, encoding="utf-8")
        return folder

    def allow(self, *ids, isOn=True):
        """What the person decided on this computer."""
        own = self.base / "own"
        own.mkdir(exist_ok=True)
        (own / "allowed-plugins.json").write_text(json.dumps({(self.folder / "plugins" / id).as_posix(): isOn for id in ids}), encoding="utf-8")
        return SETTINGS, str(own)

    def open_with(self, files, id="try", **about):
        self.put(files, id, **about)
        ed = self.start(*self.allow(id))
        self.wait_for(ed, id, "running")
        return ed

    def plugin(self, ed, id="try"):
        return {plugin["id"]: plugin for plugin in ed.call("plugins")}.get(id)

    def wait_until(self, done):
        give_up = time.monotonic() + 30
        while not (result := done()):
            self.assertLess(time.monotonic(), give_up)
            time.sleep(0.05)
        return result

    def wait_for(self, ed, id, state):
        def look():
            plugin = self.plugin(ed, id)
            if plugin and plugin["state"] == "failed" and state != "failed":
                self.fail(plugin["error"])
            return plugin if plugin and plugin["state"] == state else None
        return self.wait_until(look)

    def message(self, ed, text):
        return self.wait_until(lambda: next((str(message) for message in ed.log()["messages"] if text in str(message)), None))


class PermissionTest(PluginBase):
    CODE = {"main.lua": "editor.log('it ran')\neditor.command { id = 'try.it', title = 'Try it', run = function() end }"}

    def test_plugin_that_came_with_the_project_waits_for_the_person(self):
        self.put(self.CODE)
        ed = self.start()
        self.assertEqual((self.plugin(ed)["state"], self.plugin(ed)["commands"]), ("waiting", []))
        self.message(ed, "waits for you to allow it")
        self.assertNotIn("it ran", str(ed.log()))
        self.refuses("no command try.it", ed.command, "try.it")

    def test_the_person_allows_it_and_it_is_remembered(self):
        self.put(self.CODE)
        own = self.allow()
        before, after = self.play("run tools.plugins", MIDDLE, "state", 'click "Allow and start"', 'until "try":"running"', "state", extra=[*self.still(), *own])
        self.assertEqual((before["plugins"], after["plugins"]), ({"try": "waiting"}, {"try": "running"}))
        self.assertEqual(self.play('until "try":"running"', "state", extra=[*self.still(), *own])[0]["plugins"], {"try": "running"})

    def test_off_stays_off(self):
        self.put(self.CODE)
        ed = self.start(*self.allow("try", isOn=False))
        self.assertEqual(self.plugin(ed)["state"], "off")

    @staticmethod
    def still():
        return ["--set", "scene.live=false"]


class RunTest(PluginBase):
    LUA = """
local parts = require("parts.lamp")
editor.command { id = "try.lamps", title = "Two lamps", run = function()
    local made = editor.call("edit", { changes = { { type = "Point light", name = "First", location = { 1, 2, 3 }, components = { ["Point light"] = { Intensity = 5 } } } } })
    parts.add(200)
    editor.rename(made.entities[1], "Renamed")
end }
editor.command { id = "try.refused", title = "Refused", run = function()
    editor.add("Point light", "Never", 0, 0, 0)
    editor.set(99999, "Transform", "Location", 1, 2, 3)
end }
editor.command { id = "try.caught", title = "Caught", run = function()
    local done, why = pcall(editor.call, "edit", { changes = { { entity = "Nobody", name = "x" } } })
    editor.log(tostring(done) .. " " .. why)
end }
editor.command { id = "try.top", title = "Top", run = function()
    editor.call("edit", { changes = { { entity = editor.selection().id, parent = editor.null } } })
end }
"""
    PARTS = {"parts/lamp.lua": "return { add = function(height) editor.add('Point light', 'Second', 0, 0, height) end }"}
    PYTHON = """
import helper
def lamps():
    made = editor.call("edit", changes=[{"type": "Point light", "name": "First", "location": [1, 2, 3], "components": {"Point light": {"Intensity": 5}}}])
    helper.add(editor, 200)
    editor.rename(made["entities"][0], "Renamed")
editor.command(id="try.lamps", title="Two lamps", run=lamps)
"""

    def lamps_are_one_step(self, ed):
        before = ed.status()["entities"]
        ed.command("try.lamps")
        self.wait_until(lambda: ed.status()["entities"] == before + 2)
        lamp = self.wait_until(lambda: next(iter(ed.entities(search="Renamed", values="all")), None))
        self.assertEqual((lamp["components"]["Transform"]["Location"], lamp["components"]["Point light"]["Intensity"]), ([1, 2, 3], 5))
        self.assertEqual(ed.get("Second")["components"]["Transform"]["Location"], [0, 0, 200])
        self.assertEqual(ed.status()["undo"], "Two lamps")
        ed.undo()
        self.assertEqual((ed.status()["entities"], ed.status()["undo"]), (before, None))

    def test_lua_with_a_file_of_its_own_and_calls(self):
        self.lamps_are_one_step(self.open_with({"main.lua": self.LUA, **self.PARTS}))

    def test_python_with_a_file_of_its_own_and_calls(self):
        ed = self.open_with({"main.py": self.PYTHON, "helper.py": "def add(editor, height):\n    editor.add('Point light', 'Second', 0, 0, height)\n"}, entry="main.py")
        self.lamps_are_one_step(ed)
        self.assertEqual([path.name for path in (self.folder / "plugins/try").iterdir() if path.is_dir()], [])

    def test_what_does_not_fit_changes_nothing_and_says_why(self):
        ed = self.open_with({"main.lua": self.LUA, **self.PARTS})
        before = ed.status()["entities"]
        ed.command("try.refused")
        self.message(ed, "Refused: Nothing was changed. Change 1")
        ed.command("try.caught")
        self.message(ed, "false")
        self.assertEqual((ed.status()["entities"], ed.status()["undo"], self.plugin(ed)["state"]), (before, None, "running"))

    def test_null_reaches_the_editor(self):
        ed = self.open_with({"main.lua": self.LUA, **self.PARTS})
        parent = ed.add(name="Parent")
        child = ed.add(name="Child", parent=parent)
        ed.select(child)
        ed.command("try.top")
        self.wait_until(lambda: ed.status()["undo"] == "Top")
        self.assertFalse(ed.get(child).get("parent"))

    def test_commands_are_listed_and_a_taken_id_is_left_out(self):
        self.put({"main.lua": "editor.command { id = 'edit.undo', title = 'Fake', run = function() end }\neditor.command { id = 'mine', title = 'Mine', detail = 'About', run = function() end }"})
        ed = self.start(*self.allow("try"))
        self.assertEqual(self.wait_for(ed, "try", "running")["commands"], ["mine"])
        self.message(ed, "The command edit.undo was left out")
        self.assertEqual([command for command in ed.commands() if command.get("plugin")], [{"id": "mine", "title": "Mine", "detail": "About", "plugin": "try"}])


class FailTest(PluginBase):
    def test_error_names_the_file_and_the_line(self):
        cases = [({"main.lua": "local x = 1\nerror('broken')"}, "main.lua", "plugins/try/main.lua:2: broken"),
                 ({"main.lua": "require('other')", "other.lua": "\n\nlocal = 3"}, "main.lua", "plugins/try/other.lua:3: "),
                 ({"main.lua": "require('nothing')"}, "main.lua", "no file 'nothing.lua' in the plugin"),
                 ({"main.py": "import other\nother.fail()\n", "other.py": "def fail():\n    return 1 / 0\n"}, "main.py", "plugins/try/other.py:2: ZeroDivisionError"),
                 ({"main.py": "x = 1\nif x\n"}, "main.py", "plugins/try/main.py:2: SyntaxError"),
                 ({}, "gone.lua", "names gone.lua, which is not there")]
        for index, (files, entry, text) in enumerate(cases):
            self.put(files, f"try{index}", entry=entry)
        ed = self.start(*self.allow(*(f"try{index}" for index in range(len(cases)))))
        for index, (_, _, text) in enumerate(cases):
            with self.subTest(text=text):
                self.assertIn(text.replace("/try/", f"/try{index}/"), self.wait_for(ed, f"try{index}", "failed")["error"])

    def test_saved_file_starts_it_again(self):
        folder = self.put({"main.lua": "require('part')", "part.lua": "nonsense("})
        ed = self.start(*self.allow("try"))
        self.wait_for(ed, "try", "failed")
        (folder / "part.lua").write_text("editor.command { id = 'fixed', title = 'Fixed', run = function() end }", encoding="utf-8")
        self.assertEqual(self.wait_for_change(ed)["commands"], ["fixed"])
        (folder / "notes.txt").write_text("data of the plugin", encoding="utf-8")
        time.sleep(1.5)
        self.assertEqual(sum("Try is running" in str(message) for message in ed.log()["messages"]), 1)

    def wait_for_change(self, ed):
        return self.wait_until(lambda: (plugin := self.plugin(ed)) and plugin["state"] == "running" and plugin)

    def test_endless_loop_is_ended(self):
        self.put({"main.lua": "editor.command { id = 'hang', title = 'Hang', run = function() while true do end end }"}, "hangs", name="Hangs")
        ed = self.start(*self.allow("hangs"), "--set", "plugins.patience=1")
        self.wait_for(ed, "hangs", "running")
        ed.command("hang")
        self.assertIn("No answer for 1 s", self.wait_for(ed, "hangs", "failed")["error"])
        self.assertEqual(ed.status()["game"], "editing")

    def test_folder_that_leaves_takes_the_plugin_out(self):
        folder = self.put({"main.lua": "editor.log('x')"})
        self.put({"main.lua": "editor.log('y')"}, "copy", id="try")
        ed = self.start(*self.allow("try", "copy"))
        self.message(ed, "has the same id")
        self.assertEqual(len(ed.call("plugins")), 1)
        for file in folder.iterdir():
            file.unlink()
        self.wait_until(lambda: self.plugin(ed) and self.plugin(ed)["path"].startswith("plugins/copy/") or None)


class AddTest(PluginBase):
    """What the person does in the tab Plugins."""
    OPEN = ("run tools.plugins", 'until "officialProblem"', "wait 5")
    NEW, ADD = 'click "New plugin"', 'click "Plugins/Add your plugin"'
    REMOVE, KEEP, CONFIRM_REMOVE = 'click "Plugin/Remove"', 'click "Keep it"', 'click "Remove the plugin/Remove"'

    def test_new_plugin_works_and_opens_its_code(self):
        state = self.play(*self.OPEN, self.NEW, "wait 5", "type Fog tools", "key enter", 'until "fog-tools":"running"', "wait 5", "state")[0]
        self.assertEqual((state["plugins"], state["document"]), ({"fog-tools": "running"}, "main.lua"))
        self.assertEqual(json.loads((self.folder / "plugins/fog-tools/uzplugin.json").read_text(encoding="utf-8"))["name"], "Fog tools")

    def test_templates_do_what_they_say(self):
        text = {name: (self.program_folder() / name).read_text(encoding="utf-8").replace("{id}", name[5:]) for name in ("main.lua", "main.py")}
        self.put({"main.lua": text["main.lua"]}, "lua")
        self.put({"main.py": text["main.py"]}, "py", entry="main.py")
        ed = self.start(*self.allow("lua", "py"))
        for id in ("lua", "py"):
            self.assertEqual(self.wait_for(ed, id, "running")["panels"], ["Entities of the scene"])
            number = ed.log()["next"]
            ed.command(id + ".count")
            self.wait_until(lambda: any(re.search(r"The scene has \d+ entities", str(message)) for message in ed.log(since=number)["messages"]))

    @staticmethod
    def program_folder():
        from test_project import EDITOR
        return EDITOR / "plugin_template"

    def test_zip_is_written_to_the_project_and_replaced(self):
        zip = self.base / "good.zip"
        zip.write_bytes(plugin_zip("from-zip"))
        folder = self.folder / "plugins/from-zip"
        for button in ("Add your plugin/Add", "Replace version 2.1.0"):  # the second time it replaces the first
            state = self.play(*self.OPEN, self.ADD, "wait 5", f"type {zip}", "key enter", "until review", "wait 5", f'click "{button}"', 'until "from-zip":"running"', "state")[0]
            self.assertEqual((state["plugins"], state["add"]), ({"from-zip": "running"}, "closed"))
            self.assertEqual(sorted(path.name for path in folder.iterdir()), ["main.lua", "uzplugin.json"])
            (folder / "old.lua").write_text("", encoding="utf-8")
        self.assertEqual(json.loads((self.folder / "plugins/sources.json").read_text(encoding="utf-8")), {"from-zip": "good.zip"})
        self.assertEqual(sorted(path.name for path in (self.folder / "plugins").iterdir()), ["from-zip", "sources.json"])

    def test_zip_that_writes_outside_is_refused(self):
        zip = self.base / "bad.zip"
        zip.write_bytes(plugin_zip("bad", entry="../../bad.lua"))
        state = self.play(*self.OPEN, self.ADD, "wait 5", f"type {zip}", "key enter", 'until "add":"ask"', "until inside the plugin", "state")[0]
        self.assertEqual(state["plugins"], {})

    def test_official_one_is_installed_and_removed(self):
        server = ThreadingHTTPServer(("127.0.0.1", 0), FakeGitHub)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        states = self.play("run tools.plugins", 'until "repositories":3', "wait 5", "state", 'click "Plugin/Install"', 'until "fog-tools":"running"', "wait 5", "state",
                           extra=["--set", "scene.live=false", "--github", f"http://127.0.0.1:{server.server_port}"])
        self.assertEqual([state["plugins"] for state in states], [{"fog-tools": "available"}, {"fog-tools": "running"}])
        self.assertEqual(json.loads((self.folder / "plugins/sources.json").read_text(encoding="utf-8")), {"fog-tools": "uzmigames/uz-fog-tools"})
        kept, removed = self.play(*self.OPEN, self.REMOVE, "wait 5", self.KEEP, "wait 5", "state", self.REMOVE, "wait 5", self.CONFIRM_REMOVE, "wait 5", "state")
        self.assertEqual((kept["plugins"], removed["plugins"]), ({"fog-tools": "waiting"}, {}))
        self.assertEqual([path.name for path in (self.folder / "plugins").iterdir()], ["sources.json"])


if __name__ == "__main__":
    unittest.main()
