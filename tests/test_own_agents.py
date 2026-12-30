"""Agents that the editor runs for a model of another maker. See docs/specs/own-agents.md."""

import json
import os
import unittest
from unittest import mock

from test_agent import ACCOUNT_ROW, ENDS, MARK, OPEN, PLAN, AgentTest, say
from test_other_models import FakeOpenRouter, write_key
from test_plan_login import use_plans
from test_services import new_key
from test_steps_lock import STEPS

TRUST = 'click "Yes, I trust it"', "wait 5"
EDIT = "ask Edit " + json.dumps({"file_path": "notes.txt", "old_string": "one", "new_string": "two"})
REPORTED = "until The report of an agent that you started"
STEP = {"step": "views", "work": "Creatures/Llama", "files": ["Creatures/Llama/notes.txt"]}


def tool(which, **given):
    # The stand-in looks for its words in the whole message, so those for the agent are hidden from it in the one for its parent.
    told = json.dumps(given)
    for text in (json.dumps(given[name]) for name in ("task", "text") if name in given):
        told = told.replace(text, text.replace("_", "\\u005f"))
    return f"editor_tool {which} {told}"


def write_steps(test):
    test.write("views.md", "Four views")
    test.write("Creatures/Llama/notes.txt", "wool")
    test.write(".nexteditor/steps.json", json.dumps(STEPS))


def relayed(state):
    return "\n".join(line for line in state["agentLines"] if line.startswith("relayed: "))


class OwnAgentsTest(AgentTest):
    MAKER = "Kimi"

    def talk(self, *steps, extra=()):
        plans = use_plans(self, self.MAKER.lower(), logged_in=[self.MAKER.lower()])
        return self.play(*OPEN, *TRUST, *steps, extra=[*self.options("--set", f"agent.provider={self.MAKER}", *plans), *extra])

    def test_the_report_wakes_the_one_that_started_it(self):
        state = self.talk(*say(tool("agent_start", name="Count the boats", task="Say how many boats")), "until The report of an agent that you started", ENDS, "state")[-1]
        lines = "\n".join(state["agentLines"])
        self.assertEqual(state["agentProvider"], self.MAKER.lower())
        self.assertIn('"state":"waits"', lines.replace(" ", ""))
        report, = (line for line in state["agentLines"] if line.startswith("relayed: "))
        self.assertIn("Say how many boats", report)
        self.assertIn("The person did not write what follows", lines)
        self.assertNotIn("told it to go on", lines, "the parent is not asked for more while its agent works")
        self.assertEqual((state["agentTabs"], state["documents"]), (2, ["notes.txt"]), "the agent has no tab")

    def reads_only(self, **modes):
        with mock.patch.dict(os.environ, FAKE_ACP_MODES=json.dumps(modes)):
            return self.talk(*say(tool("agent_start", name="Count", task="show_mode", read_only=True)), REPORTED, ENDS, "state")[-1]

    def test_one_that_only_reads_works_in_the_mode_for_it(self):
        state = self.reads_only()
        self.assertEqual(state["agentOwn"], ["Count: done plan asks 0"])
        self.assertIn("MODE plan", relayed(state))

    def test_one_that_only_reads_ends_when_its_maker_does_not_take_the_mode(self):
        state = self.reads_only(refuses=["plan"])
        self.assertEqual(state["agentOwn"], ["Count: failed build asks 0"])
        self.assertIn("did not go to the mode that only reads", relayed(state))

    def report_with_steps(self, task):
        write_steps(self)
        return relayed(self.talk(*say(tool("agent_start", name="Count", task=task)), REPORTED, ENDS, "state")[-1])

    def test_an_agent_has_no_tool_to_hand_in_a_step(self):
        report = self.report_with_steps("show_tools")
        self.assertIn("send_message", report)
        self.assertNotIn("hand_in", report)

    def test_nobody_outside_uses_the_tools(self):
        ids = []
        for _ in range(2):  # the first is not of this window any more, and the second is a conversation of Claude itself in it
            self.forget()
            self.panel(*say("say hi"), ENDS)
            project, = self.stored()["projects"].values()
            ids += [each["id"] for each in project["open"]]
        editor = self.start(*self.options())
        for id, why in (("", "not with a script"), ("invented", "not with a script"), (ids[0], "not with a script"), (ids[1], "has agents of its own")):
            editor.conversation = id
            for name, given in (("agent_start", {"name": "Count", "task": "Count the boats"}), ("agent_status", {}), ("agent_message", {"id": "12345678", "text": "Go on"}), ("agent_stop", {"id": "all"})):
                with self.subTest(id=id, name=name), self.assertRaisesRegex(Exception, why):
                    getattr(editor, name)(**given)


class SmallModelTest(AgentTest):
    """The parent and its agent are a model of another company in Claude Code, which gives rules with its questions."""
    def setUp(self):
        super().setUp()
        self.service, self.key = FakeOpenRouter(self), new_key()
        write_key(self.store, self.key)
        self.settle({"trusted": [self.folder.as_posix()]})

    def options(self, *extra):
        return [*super().options(), "--host", f"--openrouter {self.service.address}", *extra]

    def run_agent(self, script, *then, **given):
        started = json.dumps({"name": "Count", "task": "do a", **given}).replace("do a", "do\\u0020a")  # the stand-in puts the script there wherever it reads this
        self.scripts(a=f"|{script}|", t="use agent_start " + started)
        return self.panel(ACCOUNT_ROW, 'until "agentOtherKey":true', "wait 20", 'click "MiniMax M3"', "wait 5", *say("do t"), *then)

    def test_a_yes_gives_an_agent_no_other_mode(self):
        for script in (EDIT, MARK):
            with self.subTest(script=script):
                self.settle({"trusted": [self.folder.as_posix()]})
                asked, names, done = self.run_agent(f"{script}|say end", 'until "Count: works default asks 1"', "open agent:2", "run agent.focus", "wait 5", "state", "names", 'click "Yes"', 'until "Count: done')
                self.assertEqual(asked["agentWaiting"], 1)
                self.assertEqual([each[1] for each in names["names"] if each[1].startswith("Yes, ")], [])
                self.assertEqual(done["agentOwn"], ["Count: done default asks 0"])

    def test_an_agent_that_hands_in_a_step_is_refused(self):
        write_steps(self)
        done = self.run_agent(f"use hand_in {json.dumps(STEP)}", "until relayed: It answered")[-1]
        self.assertIn("An agent hands in no step", relayed(done))

    def test_one_that_only_reads_does_not_ask_to_leave_its_plan(self):
        done = self.run_agent(f"{PLAN}|say end", 'until "Count: done', "open agent:2", "wait 20", read_only=True)[-1]
        self.assertIn("text: It answered: You only plan here", "\n".join(done["agentLines"]))
        self.assertEqual(done["agentOwn"], ["Count: done plan asks 0"])


if __name__ == "__main__":
    unittest.main()
