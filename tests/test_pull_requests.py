"""The pull requests of GitHub and the merge requests of GitLab: the list, the page of one, the notices and the choice of
repositories. fake_forge.py stands for gh and glab, so no test talks to a server. The names in here are invented.
"""
import json
import os
from pathlib import Path
import unittest
from unittest import mock

from editor import FolderTest, nexteditor, wait_until

FAKE = Path(__file__).with_name("fake_forge.py")
HUB, LAB = "github.com/acme/site", "gitlab.example.com/acme/shop/api"
DIFF = """diff --git a/src/menu.cpp b/src/menu.cpp
index 1111111..2222222 100644
--- a/src/menu.cpp
+++ b/src/menu.cpp
@@ -1,3 +1,4 @@
 int main() {
-    return 1;
+    open_menu();
+    return 0;
 }
diff --git a/old name.txt b/new name.txt
similarity index 100%
rename from old name.txt
rename to new name.txt
diff --git a/notes.md b/notes.md
deleted file mode 100644
--- a/notes.md
+++ /dev/null
@@ -1 +0,0 @@
--- a line that looks like a header
\\ No newline at end of file
"""


def pull(number, title, repository=HUB, commit="a1", **more):
    return {"repository": repository, "number": number, "title": title, "author": "maria", "branch": "work", "target": "main", "commit": commit * 20,
            "updated": f"2030-01-01T00:{number % 60:02}:00Z", "checks": "SUCCESS", **more}


def world(*pulls, hub=None, lab=None):
    return {"servers": {"github.com": {"program": "gh", "login": True, "repositories": ["acme/site", "acme/tools"], **(hub or {})},
                        "gitlab.example.com": {"program": "glab", "login": True, "repositories": ["acme/shop/api"], **(lab or {})}}, "pulls": pulls}


def repository(key):
    host, path = key.split("/", 1)
    return {"server": "gitlab" if host.startswith("gitlab") else "github", "host": host, "path": path}


class ForgeTest(FolderTest):
    def setUp(self):
        super().setUp()
        self.forge = self.place / "forge"
        self.forge.mkdir()
        environment = mock.patch.dict(os.environ, FAKE_FORGE=str(self.forge))
        environment.start()
        self.addCleanup(environment.stop)

    def worlds(self, *worlds):
        (self.forge / "worlds.json").write_text(json.dumps(worlds), encoding="utf-8")
        (self.forge / "calls.jsonl").unlink(missing_ok=True)

    def choose(self, *keys, **state):
        """What an editor of before left: the chosen repositories, and nothing of what the servers said."""
        folder = self.store / "pulls"
        folder.mkdir(parents=True, exist_ok=True)
        (folder / "state.json").write_text(json.dumps({"repositories": [repository(key) for key in keys], **state}), encoding="utf-8")
        (folder / "list.json").unlink(missing_ok=True)

    def look(self, *steps, **options):
        return self.play_remembering(*steps, extra=["--forge", str(FAKE)], **options)

    def pulls(self, *steps):
        """What the editor says about the pull requests after these steps."""
        return [state["pulls"] for state in self.look(*steps) if "pulls" in state]

    def calls(self):
        return [json.loads(line) for line in (self.forge / "calls.jsonl").read_text(encoding="utf-8").splitlines()]


ANSWERED = 'until "asked">=1'
AGAIN = ("later 400", 'until "asking":true', 'until "asking":false')


class ListTest(ForgeTest):
    def test_list_has_both_services_without_drafts(self):
        self.worlds(world(pull(7, "Add the menu"), pull(8, "Not ready", draft=True), pull(9, "Faster start", checks="FAILURE", merge="BLOCKED"),
                          pull(3, "Send the invoice", LAB, checks="RUNNING", merge="NOT_APPROVED"), pull(4, "Half done", LAB, draft=True)))
        self.choose(HUB, LAB)
        state, names = self.look("run side.pulls", ANSWERED, "wait 5", "state", "names")
        shown = {each["key"]: (each["title"], each["checks"], each["merge"], each["new"]) for each in state["pulls"]["list"]}
        self.assertEqual(shown, {f"{HUB}#7": ("Add the menu", 2, "clean", True), f"{HUB}#9": ("Faster start", 3, "blocked", True), f"{LAB}#3": ("Send the invoice", 1, "not_approved", True)})
        seen = {name[1] for name in names["names"]}
        self.assertLessEqual({"Add the menu", "Faster start", "Send the invoice"}, seen)
        self.assertNotIn("Not ready", seen)
        self.assertEqual(state["pulls"]["problems"], {})

    def test_many_repositories_are_asked_in_groups_that_the_servers_take(self):
        many = {"github.com": [f"acme/r{i}" for i in range(23)], "gitlab.example.com": [f"acme/p{i}" for i in range(12)]}
        self.worlds(world(pull(1, "In the last", "gitlab.example.com/acme/p11"), hub={"repositories": many["github.com"]}, lab={"repositories": many["gitlab.example.com"]}))
        self.choose(*[f"{host}/{path}" for host, paths in many.items() for path in paths])
        state, = self.pulls(ANSWERED, "state")
        self.assertEqual((state["problems"], [each["key"] for each in state["list"]]), ({}, ["gitlab.example.com/acme/p11#1"]))
        self.assertEqual([sum(call[0] == program for call in self.calls()) for program in ("gh", "glab")], [2, 3])

    def page(self, key, number, merge):
        self.worlds(world(pull(number, "Add the menu", key, body="It has a **menu** now.", diff=DIFF, merge=merge)))
        self.choose(key)
        state, names = self.look("run side.pulls", ANSWERED, 'click "side/Add the menu"', 'until "reading":false', "wait 5", "state", "names")
        page = state["pull"]
        self.assertEqual((page["key"], page["commit"], page["body"], page["problem"]), (f"{key}#{number}", "a1" * 20, "It has a **menu** now.", ""))
        self.assertEqual(page["files"], [["src/menu.cpp", 2, 1], ["new name.txt", 0, 0], ["notes.md", 0, 1]])
        self.assertFalse(state["pulls"]["list"][0]["new"])  # the person opened it
        text = " ".join(name[1] for name in names["names"])
        self.assertIn("Checks passed", text)
        self.assertIn("work into main", text)
        return text

    def test_page_of_github_has_the_text_the_checks_and_the_changes(self):
        self.assertIn("The rules of the branch", self.page(HUB, 7, "BLOCKED"))

    def test_page_of_gitlab_has_the_text_the_checks_and_the_changes(self):
        self.assertIn("Waits for an approval", self.page(LAB, 3, "NOT_APPROVED"))

    def test_page_reads_a_new_commit_and_says_when_it_is_closed(self):
        self.worlds(world(pull(7, "Add the menu", diff=DIFF)), world(pull(7, "Add the menu", commit="b2", diff="")), world())
        self.choose(HUB)
        first, second, third = self.look("run side.pulls", ANSWERED, 'click "side/Add the menu"', 'until "reading":false', "state", *AGAIN, 'until "reading":false', "state", *AGAIN, "wait 5", "state")
        self.assertEqual([first["pull"]["commit"][:2], len(first["pull"]["files"])], ["a1", 3])
        self.assertEqual([second["pull"]["commit"][:2], second["pull"]["files"]], ["b2", []])
        self.assertEqual(third["pulls"]["list"], [])
        self.assertEqual(third["pull"]["commit"][:2], "b2")  # what was read stays on the page


class NoticeTest(ForgeTest):
    def told(self, *worlds, before=()):
        """What the person is told after each world, from the second one on. The first look tells nothing."""
        self.worlds(*worlds)
        states = self.pulls(ANSWERED, "state", *[step for _ in worlds[1:] for step in (*AGAIN, "wait 3", "state")])
        self.assertEqual(states[0]["said"], list(before))
        return [(each["told"], each["said"]) for each in states[1:]]

    def test_each_is_told_once(self):
        self.choose(HUB)
        old, new = pull(7, "Add the menu"), pull(8, "Faster start")
        text = "Faster start\nacme/site#8 by maria"
        self.assertEqual(self.told(world(old), world(old, new), world(old, new), world(old, {**new, "commit": "c3" * 20})), [(1, [text]), (1, [text]), (1, [text])])
        self.worlds(world(old, new))
        again, = self.pulls('until "asking":true', 'until "asking":false', "state")
        self.assertEqual(again["said"], [])  # another window, later

    def test_draft_is_told_when_it_is_ready_and_again_after_it_was_one(self):
        self.choose(HUB)
        ready, draft = pull(8, "Faster start"), pull(8, "Faster start", draft=True)
        told = self.told(world(draft), world(ready), world(draft), world(ready))
        self.assertEqual([number for number, _ in told], [1, 1, 2])

    def test_many_at_once_are_one_notice(self):
        self.choose(HUB)
        self.assertEqual(self.told(world(), world(*[pull(i, f"Change {i}") for i in range(1, 6)])), [(1, ["5 pull requests wait for you"])])

    def test_new_commit_after_a_review_with_problems_is_told_once(self):
        first, second, third = (pull(7, "Add the menu", commit=commit) for commit in ("a1", "b2", "c3"))
        for result, times in (("problems", [0, 1, 1]), ("clean", [0, 0, 0])):
            with self.subTest(result):
                key = f"{HUB}#7"
                self.choose(HUB, looked=[HUB], told=[key], seen=[key], reviews={key: {"commit": first["commit"], "target": "main", "state": result}})
                told = self.told(world(first), world(first), world(second), world(third))
                self.assertEqual([number for number, _ in told], times)
                self.assertEqual(told[-1][1], ["New commit: Add the menu\nacme/site#7 by maria"] if result == "problems" else [])

    def test_failure_does_not_make_the_old_ones_new(self):
        self.choose(HUB)
        one = pull(7, "Add the menu")
        self.worlds(world(one), world(one, hub={"trouble": "offline"}), world(one))
        first, second, third = self.pulls(ANSWERED, "state", *AGAIN, "state", "later 1000", 'until "asking":true', 'until "asking":false', "state")
        self.assertEqual(([each["key"] for each in second["list"]], second["problems"]), ([f"{HUB}#7"], {HUB: "error connecting to github.com"}))
        self.assertEqual([first["problems"], third["problems"], third["told"]], [{}, {}, 0])


class TroubleTest(ForgeTest):
    def test_no_network(self):
        self.worlds(world(hub={"trouble": "offline"}, lab={"trouble": "offline"}))
        self.choose(HUB, LAB)
        state, names = self.look("run side.pulls", ANSWERED, "wait 5", "state", "names")
        self.assertEqual(state["pulls"]["problems"], {HUB: "error connecting to github.com", LAB: "error connecting to gitlab.example.com"})
        self.assertIn("error connecting to github.com", [name[1] for name in names["names"]])

    def test_one_repository_that_is_gone_does_not_hide_the_others(self):
        self.worlds(world(pull(7, "Add the menu")))
        self.choose(HUB, "github.com/acme/gone")
        state, = self.pulls(ANSWERED, "state")
        self.assertEqual([each["key"] for each in state["list"]], [f"{HUB}#7"])
        self.assertEqual(state["problems"], {"github.com/acme/gone": "It does not exist, or this login cannot see it"})

    def test_answers_that_are_not_valid(self):
        for trouble in ("garbage", "shape"):
            with self.subTest(trouble):
                self.worlds(world(hub={"trouble": trouble}, lab={"trouble": trouble}))
                self.choose(HUB, LAB)
                state, = self.pulls("run side.pulls", ANSWERED, "wait 5", "state")
                self.assertEqual(state["list"], [])
                self.assertEqual(set(state["problems"]), {HUB, LAB} if trouble == "garbage" else set())

    def test_window_does_not_wait_for_a_slow_server(self):
        self.worlds(world(pull(7, "Add the menu"), hub={"trouble": 6}))
        self.choose(HUB)
        states = self.look("run side.pulls", 'until "asking":true', "wait 60", "state", ANSWERED, "state")
        self.assertEqual([(state["pulls"]["asking"], state["pulls"]["asked"] > 0, len(state["pulls"]["list"])) for state in states], [(True, False, 0), (False, True, 1)])

    def test_server_that_never_answers_is_given_up(self):
        self.worlds(world(hub={"trouble": 60}))
        self.choose(HUB)
        state, = self.pulls('until "asking":true', "later 130", 'until "asking":false', "state")
        self.assertEqual(state["problems"], {HUB: "The server took too long"})

    def test_little_left_of_the_limit_of_github(self):
        self.worlds(world(hub={"remaining": 100}))
        self.choose(HUB)
        rested, asked = self.pulls(ANSWERED, "later 1000", "wait 40", "state", "run side.pulls", "wait 5", 'click "side/Ask the servers now"', 'until "asking":true', "state", 'until "asking":false')
        self.assertEqual((rested["asking"], asked["asking"]), (False, True))  # the person may always ask
        self.assertEqual(len(self.calls()), 2)


class RepositoriesTest(ForgeTest):
    OPEN = ("run side.pulls", "wait 5", 'click "Choose Repositories"', "see acme/shop/api", "wait 5")

    def test_choice_is_kept_after_a_restart(self):
        self.worlds(world(pull(7, "Add the menu"), pull(3, "Send the invoice", LAB)))
        before, after = self.pulls(*self.OPEN, "state", 'click "acme/site"', ANSWERED, 'click "acme/shop/api"', 'until "title":"Send the invoice"', "state")
        self.assertEqual((before["chosen"], after["chosen"], after["told"]), ([], [HUB, LAB], 0))
        self.worlds(world(pull(7, "Add the menu"), pull(3, "Send the invoice", LAB)))
        again, = self.pulls('until "asking":true', 'until "asking":false', "state")
        self.assertEqual((again["chosen"], {each["key"] for each in again["list"]}), ([HUB, LAB], {f"{HUB}#7", f"{LAB}#3"}))

    def test_what_is_not_chosen_any_more_leaves_the_list(self):
        self.worlds(world(pull(7, "Add the menu"), pull(3, "Send the invoice", LAB)))
        self.choose(HUB, LAB)
        state, = self.pulls("run side.pulls", ANSWERED, 'click "side/Repositories"', "see acme/tools", "wait 5", 'click "center/acme/site"', "wait 5", "state")
        self.assertEqual((state["chosen"], [each["key"] for each in state["list"]]), ([LAB], [f"{LAB}#3"]))

    def test_without_a_login_it_says_what_to_type(self):
        self.worlds({"servers": {}, "pulls": []})
        names, = self.look("run side.pulls", "wait 5", 'click "Choose Repositories"', "see gh has no login. Type in a terminal: gh auth login", "names")
        self.assertIn("glab has no login. Type in a terminal: glab auth login", [name[1] for name in names["names"]])

    def test_login_that_does_not_work_says_why(self):
        self.worlds(world(hub={"login": "The token is invalid"}, lab={"login": "no such host"}))
        names, = self.look("run side.pulls", "wait 5", 'click "Choose Repositories"', "see github.com: The token is invalid. When it stays so, type in a terminal: gh auth login --hostname github.com", "names")
        self.assertIn("gitlab.example.com: API call failed: no such host. When it stays so, type in a terminal: glab auth login --hostname gitlab.example.com", [name[1] for name in names["names"]])

    def test_programs_are_off_in_a_check_without_them(self):
        state, = self.play_remembering("run side.pulls", "wait 5", "state")
        self.assertEqual((state["pulls"]["asks"], state["pulls"]["asking"]), (False, False))


class WindowsTest(ForgeTest):
    def test_one_window_asks_for_all_and_the_next_one_takes_over(self):
        self.worlds(world(pull(7, "Add the menu")), world(pull(7, "Add the menu"), pull(8, "Faster start")))
        self.choose(HUB)
        first = self.start("--forge", str(FAKE))
        wait_until((self.store / "pulls/list.json").exists, 30, "the first window never asked")
        second, = self.pulls(ANSWERED, "wait 60", "state")
        self.assertEqual((second["asks"], [each["key"] for each in second["list"]], len(self.calls())), (False, [f"{HUB}#7"], 1))
        first.close(discard=True)
        third, = self.pulls('until "asks":true', 'until "told":1', "state")
        self.assertEqual((third["said"], len(self.calls())), (["Faster start\nacme/site#8 by maria"], 2))


class AgentTest(ForgeTest):
    def test_agent_does_not_choose_repositories(self):
        self.worlds(world())
        editor = self.start("--forge", str(FAKE))
        editor.window_input(steps=['click "Pull Requests"', 'until Choose Repositories', 'click "Choose Repositories"'])
        wait_until(lambda: "acme/site" in str(editor.window()), 30, "the repositories never came")
        with self.assertRaisesRegex(nexteditor.EditorError, "Pull requests are for the person"):
            editor.window_input(steps=['click "acme/site"'])
        self.assertFalse((self.store / "pulls/state.json").exists())


if __name__ == "__main__":
    unittest.main()
