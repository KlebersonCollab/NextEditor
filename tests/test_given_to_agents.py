"""The servers of Claude Code that the person gave to an agent of another maker, in the editor: who gets them, and who says yes to their tools. See docs/specs/mcp-servers.md."""
import json
import os
import subprocess
import sys
import unittest
from unittest import mock

from editor import ROOT, wait_until
from test_agent import ASKS, ENDS, OPEN, AgentTest, say
from test_own_agents import REPORTED, tool
from test_plan_login import use_plans
from test_providers import ACP, BYPASS, CODEX, MODES

BRIDGE = ROOT / "python/nexteditor_given.py"
SERVER = ROOT / "tests/fake_given.py"
YES, NO, ALWAYS = 'click "Yes"', 'click "No"', 'click "Yes, and don\'t ask again for things: echo during this session"'
LATE = ("--set", "remote.patience=6")
SAID = 'until "GIVEN'
REPORTED_AND_OVER = REPORTED, ENDS


def uses(*each):
    return "given_tool " + json.dumps(each)


def use(number=1, **more):
    return {"server": "things", "input": {"number": number, "of": "boats"}, **more}


class GivenTest(AgentTest):
    """One server of the person, which is turned on."""
    def setUp(self):
        super().setUp()
        self.config = self.home / ".claude.json"
        self.define()
        self.give()

    def define(self, *more):
        self.config.write_text(json.dumps({"mcpServers": {"things": {"command": sys.executable, "args": ["-B", str(SERVER), *more], "env": {"FAKE_GIVEN": str(self.place / "got")}}}}), encoding="utf-8")

    def given(self, **other):
        done = subprocess.run([sys.executable, "-B", BRIDGE, "--list", "--config", self.config, "--folder", self.folder], capture_output=True, encoding="utf-8", timeout=30, check=True)
        listed, = json.loads(done.stdout)
        self.assertEqual(listed["problem"], "")
        return {"name": "things", "scope": "user", "config": self.config.as_posix(), "folder": "", "mark": listed["mark"], **other}

    def give(self, *servers, trusted=True):
        self.settle({"trusted": [self.folder.as_posix()] if trusted else [], "given": list(servers) or [self.given()]})

    def options(self, *extra):
        return super().options("--acp", str(ACP), "--set", "agent.provider=OpenCode", *extra)

    def talk(self, *steps, extra=()):
        return self.play(*OPEN, *steps, "state", extra=self.options(*extra))

    def ran(self):
        """The uses that reached the server."""
        file = self.place / "got"
        lines = [json.loads(line) for line in file.read_text(encoding="utf-8").splitlines()] if file.exists() else []
        return [each["params"]["arguments"]["number"] for each in lines if each.get("method") == "tools/call"]

    @staticmethod
    def said(state):
        text = "\n".join(state["agentLines"])
        return json.JSONDecoder().raw_decode(text.rsplit("GIVEN ", 1)[1])[0]


class GivenToAgentsTest(GivenTest):
    def test_the_person_is_asked_and_their_yes_lets_it_run_once(self):
        asked, state = self.talk(*say(uses(use(1), use(1))), ASKS, "state", YES, "wait 5", ASKS, YES, SAID, ENDS)
        self.assertEqual(asked["agentHears"], True)
        self.assertEqual((self.ran(), self.said(state)), ([1, 1], [[False, json.dumps(use()["input"])]] * 2))

    def test_a_no_is_the_result_of_the_tool_and_the_agent_goes_on(self):
        state = self.talk(*say(uses(use(1))), ASKS, NO, SAID, ENDS)[-1]
        (failed, said), = self.said(state)
        self.assertTrue(failed)
        self.assertIn("The person refused this", said)
        self.assertEqual(self.ran(), [])
        self.assertNotIn("Interrupted", "\n".join(state["agentLines"]))

    def test_a_yes_for_the_session_is_only_for_that_tool(self):
        state = self.talk(*say(uses(use(1), use(2), use(3, tool="has_key"))), ASKS, ALWAYS, "wait 100", ASKS, NO, SAID, ENDS)[-1]
        self.assertEqual((self.ran(), [failed for failed, _ in self.said(state)]), ([1, 2], [False, False, True]))

    def test_the_modes(self):
        modes = json.dumps({"now": "default", "all": ["default", "plan"]})
        with mock.patch.dict(os.environ, FAKE_ACP_MODES=modes):
            for mode in ("Accept edits", "Auto"):
                with self.subTest(mode=mode):
                    self.give()
                    state = self.talk(*say("hello"), ENDS, *MODES, f'click "{mode}"', "wait 10", *say(uses(use(1))), ASKS, NO, SAID, ENDS)[-1]
                    self.assertTrue(self.said(state)[0][0])
            self.assertEqual(self.ran(), [])
            self.give()
            (failed, said), = self.said(self.talk(*say("hello"), ENDS, *MODES, 'click "Plan"', "wait 10", *say(uses(use(1))), SAID, ENDS)[-1])
            self.assertTrue(failed)
            self.assertIn("in plan mode", said)
            self.assertEqual(self.ran(), [])
            self.give()
            self.assertEqual(self.said(self.talk(*say("hello"), ENDS, *MODES, 'click "Bypass permissions"', "wait 10", *say(uses(use(7))), SAID, ENDS, extra=BYPASS)[-1])[0][0], False)
            self.assertEqual(self.ran(), [7])


class YesOfThePersonTest(GivenTest):
    def test_what_the_person_allowed_in_the_question_of_the_agent_is_not_asked_again(self):
        asked = {"title": "things_echo", "kind": "other", "rawInput": use()["input"]}
        state = self.talk(*say(uses(use(1, asked=asked))), ASKS, YES, SAID, ENDS)[-1]
        self.assertEqual((self.ran(), self.said(state)[0][0]), ([1], False))

    def test_a_yes_to_another_input_or_name_is_no_yes(self):
        for title, number in (("things_echo", 2), ("other_echo", 1)):
            with self.subTest(title=title, number=number):
                self.give()
                asked = {"title": title, "kind": "other", "rawInput": use(number)["input"]}
                state = self.talk(*say(uses(use(1, asked=asked))), ASKS, YES, "wait 5", ASKS, NO, SAID, ENDS)[-1]
                self.assertEqual((self.ran(), self.said(state)[0][0]), ([], True))

    def test_a_late_yes_comes_as_a_message_and_counts_for_the_next_use(self):
        state = self.talk(*say(uses(use(1))), ASKS, SAID, ENDS, "state", YES, 'until "relayed: ', ENDS, *say(uses(use(1))), "wait 60", ENDS, extra=LATE)
        self.assertIn("did not answer yet", self.said(state[0])[0][1])
        self.assertIn("The person allowed echo of the server things now", "\n".join(state[-1]["agentLines"]))
        self.assertEqual((self.ran(), self.said(state[-1])[0][0]), ([1], False))

    def test_a_late_no_costs_no_message(self):
        state = self.talk(*say(uses(use(1))), ASKS, SAID, ENDS, NO, "wait 60", extra=LATE)[-1]
        self.assertEqual((self.ran(), state["agentHears"], [line for line in state["agentLines"] if line.startswith("relayed")]), ([], False, []))


class NotGivenTest(GivenTest):
    def test_one_that_changed_does_not_start_before_the_person_looks_at_it(self):
        self.define("--more")
        (failed, said), = self.said(self.talk(*say(uses(use(1))), SAID, ENDS)[-1])
        self.assertEqual((failed, self.ran()), (True, []))
        self.assertIn("It changed after the person turned it on", said, "the person is not asked about what cannot run")

    def test_one_of_another_folder_or_turned_off_is_not_given(self):
        for server in (self.given(scope="project", folder="C:/Other"), self.given(scope="nowhere")):
            with self.subTest(server=server):
                self.give(server)
                self.assertEqual(self.said(self.talk(*say(uses(use(1))), SAID, ENDS)[-1]), [[True, "no such server"]])

    def test_in_a_folder_without_trust_nothing_starts(self):
        self.give(trusted=False)
        state = self.talk(*say(uses(use(1))), "wait 60")[-1]
        self.assertNotIn("GIVEN", "\n".join(state["agentLines"]))
        self.assertEqual(self.ran(), [])

    def test_what_another_window_turns_off_counts_at_once(self):
        editor = self.start(*self.options(), *(part for step in (*OPEN, *say(uses(use(1))), ASKS, "wait 100000000") for part in ("--step", step)))
        tab = wait_until(lambda: [each for project in self.stored().get("projects", {}).values() for each in project["open"]], 30, "the conversation is not kept")[0]
        store = self.stored()
        self.assertEqual(len(store["given"]), 1)
        self.settle({**store, "given": []})
        editor.conversation = tab["id"]

        def refused():
            try:
                editor.server_call(server="things", tool="echo", input={})
            except Exception as problem:
                return "does not give you the server things" in str(problem)
            return False

        wait_until(refused, 20, "it still counts")
        self.assertEqual(self.ran(), [])
        self.assertEqual(self.stored()["given"], [], "it came back")


class GivenToCodexTest(GivenTest):
    def options(self, *extra):
        return AgentTest.options(self, "--codex", str(CODEX), "--set", "agent.provider=Codex", *extra)

    def test_a_new_thread_and_one_that_goes_on_have_them(self):
        for number in (1, 2):  # the second time the window opens the thread of before
            state = self.talk(*say(uses(use(number))), ASKS, YES, SAID, ENDS)[-1]
            self.assertEqual((state["agentProvider"], self.said(state)[-1][0], self.ran()), ("codex", False, [1, 2][:number]))

    def test_a_no_is_the_result_of_the_tool(self):
        (failed, said), = self.said(self.talk(*say(uses(use(1))), ASKS, NO, SAID, ENDS)[-1])
        self.assertTrue(failed)
        self.assertIn("The person refused this", said)
        self.assertEqual(self.ran(), [])


class GivenToOwnAgentTest(GivenTest):
    def test_an_agent_of_the_editor_has_them_and_asks_too(self):
        plans = use_plans(self, "kimi", logged_in=["kimi"])
        steps = say(tool("agent_start", name="Count the boats", task=uses(use(4)))), (ASKS, YES), REPORTED_AND_OVER
        state = self.play(*OPEN, *(step for part in steps for step in part), "state", extra=AgentTest.options(self, "--set", "agent.provider=Kimi", *plans))[-1]
        report, = (line for line in state["agentLines"] if line.startswith("relayed: "))
        self.assertIn("GIVEN [[false", report)
        self.assertEqual(self.ran(), [4])


if __name__ == "__main__":
    unittest.main()
