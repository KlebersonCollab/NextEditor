"""Checks the shared projects on the page Team: what the list and the form show, and what their buttons ask of the host.

fake_team_host.py stands for the host. All names here are invented. With NEXTEDITOR_PICTURES=folder each state leaves a picture there.

Build first (zig build), then: python scripts/test.py team_projects_page
"""
import json
import os
from pathlib import Path
import subprocess
import unittest

from editor import wait_until
from test_team_page import BIA, OPEN, PEOPLE, RUI, TeamPageTest, last, member

MODELS, GAME = "a1" * 20, "b2" * 20
ALL_GOES = "All of this folder goes to the team, private files too: passwords, notes and all that is put there later."
NUMBER = {each["name"]: each["person"] for each in PEOPLE}


def project(**more):
    return {"id": MODELS, "name": "Invented models", "git": "", "all": "gets", "people": {}, "parts": ["Creatures/**/Final/", "!*.blend"], "by": BIA, "mayChange": False, **more}


class ProjectsTest(TeamPageTest):
    def setUp(self):
        super().setUp()
        self.mine = self.place / "models"
        self.mine.mkdir()

    def page(self, *steps, offered=(), projects=(), width=1280, extra=()):
        """The state of the page after the steps."""
        (self.fake / "projects.json").write_text(json.dumps({"projects": list(projects), "offered": list(offered), "problem": ""}), encoding="utf-8")
        folder = os.environ.get("NEXTEDITOR_PICTURES")
        name = self.id().rsplit(".", 1)[-1].removeprefix("test_")
        shot = ("wait 5", f"shot {Path(folder).resolve() / f'{name}-{width}.png'}", "wait 5") if folder else ()
        printed = self.look(member(), 'until "isKnown":true', "wait 5", OPEN, "wait 5", *steps, "wait 5", "state", *shot, width=width, extra=extra)
        return last(printed, "team")["lines"]

    def here(self, **more):
        return project(**{"folder": self.mine.as_posix(), "by": RUI, "mayChange": True, "newParts": None, **more})

    def pick(self, button, folder):
        return f"place {folder}", f'click "{button}"', "wait 5", 'until "isBusy":false', "wait 30", OPEN

    def have(self, parts, withFiles, folder=None):
        return [("have", {"id": MODELS, "folder": (folder or self.mine).as_posix(), "parts": parts, "withFiles": withFiles})]


class ListAndFormTest(ProjectsTest):
    def test_nothing_is_shared(self):
        self.assertIn("Nobody shares a project yet.", self.page())

    def test_what_waits_for_a_folder_comes_first(self):
        lines = self.page(offered=[project(git="https://example.com/models.git")], projects=[self.here(id=GAME, name="Invented game", parts=[])])
        self.assertLess(lines.index("Invented models"), lines.index("Invented game"))
        for line in (f"{BIA} shares it: Creatures/**/Final/, without *.blend. You can get it.", "https://example.com/models.git", f"{RUI} shares it with everybody: the assets that .gitignore names."):
            self.assertIn(line, lines)

    def test_an_empty_folder_is_taken_at_once(self):
        self.page(*self.pick("Pick a folder...", self.mine), offered=[project()])
        self.assertEqual(self.orders(), self.have(["Creatures/**/Final/", "!*.blend"], False))

    def test_a_folder_with_files_asks_first(self):
        (self.mine / "note.txt").write_text("mine", encoding="utf-8")
        self.page(*self.pick("Pick a folder...", self.mine), 'click "No"', "wait 20", offered=[project()])
        self.assertEqual(self.orders(), [])
        self.page(*self.pick("Pick a folder...", self.mine), 'click "Use it"', "wait 60", offered=[project()])
        self.assertEqual(self.orders(), self.have(["Creatures/**/Final/", "!*.blend"], True))

    def test_who_gives_up_picking_changes_nothing(self):
        self.page("place", 'click "Pick a folder..."', "wait 20", offered=[project()])
        self.assertEqual(self.orders(), [])

    def test_without_parts_it_has_to_be_a_clone(self):
        self.assertIn("This project comes by git, so pick a clone of it.", self.page(*self.pick("Pick a folder...", self.mine), offered=[project(parts=[])]))
        self.assertEqual(self.orders(), [])

    def test_other_parts_wait_for_a_press(self):
        lines = self.page('click "Accept"', "wait 60", projects=[self.here(newParts=["*"], changedBy=BIA, mayChange=False)])
        for line in (f"{BIA} shares other parts of it now. Until you accept them, the ones before count on this PC.", "Before: Creatures/**/Final/, without *.blend", "Now: all of the folder", ALL_GOES):
            self.assertIn(line, lines)
        self.assertEqual(self.orders(), self.have(["*"], True))

    def test_share_a_folder_without_git(self):
        lines = self.page(*self.pick_in_form(), 'click "What"', "wait 5", 'click "All of the folder"', "wait 5", OPEN)
        self.assertIn(ALL_GOES, lines)
        self.assertRegex(" ".join(lines), r"\d+ p\w+ gets? it\.|1 person gets it\.")
        self.page(*self.pick_in_form(), 'click "What"', "wait 5", 'click "All of the folder"', "wait 5", OPEN, 'click "Share"', "wait 60")
        ((operation, fields),) = self.orders()
        self.assertEqual((operation, fields), ("share", {"folder": self.mine.as_posix(), "name": "models", "id": "", "git": "", "all": "changes", "people": {}, "parts": ["*"]}))

    def test_the_first_share_is_not_followed_by_nobody_shares(self):
        """The list on the page is the one of before the press until the host answers."""
        self.answers(team_share={"isListLate": True})
        lines = self.page(*self.pick_in_form(), 'click "What"', "wait 5", 'click "All of the folder"', "wait 5", OPEN, 'click "Share"', "wait 60")
        self.assertIn("models is shared.", lines)
        self.assertNotIn("Nobody shares a project yet.", lines)

    def pick_in_form(self):
        return 'click "Share another folder..."', "wait 5", OPEN, *self.pick("Pick a folder...", self.mine)

    def test_only_some_get_a_part(self):
        (self.mine / "Final").mkdir()
        self.page(*self.pick_in_form(), *self.pick("Add a folder...", self.mine / "Final"), 'click "Leave out work files"', "wait 5", 'click "Who gets it"', "wait 5", 'click "Only some of the team"', "wait 5", f'click "{BIA}"', "wait 5", 'click "Get it"', "wait 5", OPEN, 'click "Share"', "wait 60")
        ((_, fields),) = self.orders()
        self.assertEqual((fields["all"], fields["people"], fields["parts"]), ("none", {NUMBER[BIA]: "gets"}, ["/Final/", "!*.blend", "!*.spp", "!*.uzp", "!Temp/", "!_tmp/"]))

    def test_a_change_keeps_what_was_not_touched(self):
        self.page('click "Change..."', "wait 5", OPEN, 'click "Save"', "wait 60", projects=[self.here()])
        ((operation, fields),) = self.orders()
        self.assertEqual((operation, fields), ("share", {"folder": "", "name": "Invented models", "id": MODELS, "git": "", "all": "gets", "people": {}, "parts": ["Creatures/**/Final/", "!*.blend"]}))

    def test_stop_sharing_asks_first(self):
        self.page('click "Stop sharing..."', "wait 5", OPEN, 'click "Stop sharing"', "wait 60", projects=[self.here()])
        self.assertEqual(self.orders(), [("unshare", {"id": MODELS})])

    def test_a_narrow_window(self):
        self.page(offered=[project(git="https://example.com/models.git")], projects=[self.here(id=GAME, newParts=["*"])], width=620, extra=("--scale", "1.5"))

    def test_a_long_name_stands_over_its_choice(self):
        """Beside it the name would run under the choice."""
        long = "Bia Inventada de Albuquerque Figueiredo Vasconcelos Sampaio"
        board = member(people=[PEOPLE[0], {**PEOPLE[1], "name": long}, PEOPLE[2]])
        steps = ('until "isKnown":true', "wait 5", OPEN, 'click "Share another folder..."', "wait 5", OPEN, *self.pick("Pick a folder...", self.mine), 'click "Who gets it"', "wait 5", 'click "Only some of the team"', "wait 30", "names")
        at = {name: y for _, name, _, y in last(self.look(board, *steps), "names")}
        row = at["Who gets it"] - at["Name"]
        self.assertGreater(at[long] - at["Who gets it"], 1.5 * row)
        self.assertLess(at["Caio Exemplo"] - at[long], 1.5 * row)

    def test_an_agent_presses_nothing(self):
        (self.fake / "projects.json").write_text(json.dumps({"projects": [self.here(newParts=["*"])], "offered": [project(id=GAME, git="https://example.com/models.git")], "problem": ""}), encoding="utf-8")
        self.give(member())
        editor = self.start(*self.options(), *(part for step in ("wait 20", "run tools.team", 'until "isKnown":true', "wait 1000000") for part in ("--step", step)))
        wait_until(lambda: "names of other people" in self.reason(editor.call, "screenshot", width=64), 40)
        for button in ("Accept", "Clone...", "Pick a folder...", "Change...", "Stop sharing...", "Share another folder..."):
            with self.subTest(button=button):
                self.assertNotEqual(self.reason(editor.window_input, steps=[f'click "{button}"']), "")
        self.assertEqual(self.orders(), [])


class CloneTest(ProjectsTest):
    """The address is of ssh, and the program in GIT_SSH_COMMAND stands for it: it opens a repository of this folder, and no network."""

    def setUp(self):
        super().setUp()
        self.source = self.place / "source"
        self.source.mkdir()
        self.git("init", "--initial-branch=main")
        self.git("commit", "--allow-empty", "-m", "First")
        script = self.place / "ssh.sh"
        script.write_text(f"#!/bin/sh\nexec git-upload-pack '{self.source.as_posix()}'\n", encoding="utf-8", newline="\n")
        before = {name: os.environ.get(name) for name in ("GIT_SSH_COMMAND", "GIT_SSH_VARIANT")}
        self.addCleanup(lambda: [os.environ.pop(name, None) if value is None else os.environ.__setitem__(name, value) for name, value in before.items()])
        os.environ.update(GIT_SSH_COMMAND=f"sh '{script.as_posix()}'", GIT_SSH_VARIANT="simple")

    def git(self, *words):
        return subprocess.run(["git", "-C", str(self.source), "-c", "user.name=Rui", "-c", "user.email=rui@example.com", *words], check=True, capture_output=True, text=True).stdout.strip()

    def test_stop_ends_a_clone(self):
        """The stand-in never answers, as a line that hangs."""
        (self.place / "ssh.sh").write_text(f"#!/bin/sh\n: > '{(self.place / 'asked').as_posix()}'\nexec sleep 60\n", encoding="utf-8", newline="\n")
        def stop():
            return (f"place {self.mine}", 'click "Clone..."', 'until "Cloning into', "wait 60", OPEN, 'click "Stop"', 'until "isBusy":false', "wait 30", OPEN)

        offer = [project(id="cd" * 20, git="git@example.com:models.git", parts=[])]
        said = " ".join(self.page(*stop(), offered=offer))
        self.assertIn("The clone was stopped. What came of it is still there", said)
        self.assertNotIn("Cloning into", said)
        # git makes its folder before it asks the other side. A stop that came sooner leaves nothing.
        self.assertEqual((self.mine / "Invented models/.git").is_dir() or not (self.place / "asked").exists(), True)
        self.mine = self.place / "again"  # the page is free: the next press does its work
        self.mine.mkdir()
        self.assertIn("No folder is picked yet.", self.page(*stop(), 'click "Share another folder..."', "wait 5", OPEN, offered=offer))
        self.assertEqual(self.orders(), [])

    def clone(self, number):
        return self.page(*self.pick("Clone...", self.mine), 'until "isBusy":false', "wait 60", offered=[project(id=number, git="git@example.com:models.git", parts=[])])

    def test_a_clone_is_taken_when_its_first_commit_is_the_one(self):
        number = self.git("rev-parse", "HEAD")
        self.clone(number)
        ((operation, fields),) = self.orders()
        self.assertEqual((operation, fields), ("have", {"id": number, "folder": (self.mine / "Invented models").as_posix(), "parts": [], "withFiles": True}))

    def test_a_clone_of_another_project_is_not_taken(self):
        self.assertIn("is another project: its first commit is not the one of Invented models.", " ".join(self.clone("cd" * 20)))
        self.assertEqual(self.orders(), [])


if __name__ == "__main__":
    unittest.main()
