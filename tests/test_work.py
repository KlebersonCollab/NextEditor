"""Checks that the editor keeps the work of a conversation and lets no model stop before it is done, and that it never talks for nothing
(docs/specs/work.md).

Build first (zig build), then in this folder: python -m unittest test_work
Each message of the editor is one turn that the person pays, so what counts is the file of the conversation, and not only the screen.
"""
import json
import time

from editor import wait_until
from fake_claude import GO_ON, WORK_LEFT
from test_agent import ASKS, BASH, ENDS, NOTES, AgentTest, say
from test_messages import MessageTest

STILL = "--set", "agent.keep-going-still=0.05"  # minutes
READY = "--ready", "nexteditor-test-ready"
QUIET = ("later 4", "wait 40") * 4  # so long that the editor would have spoken
DOES = 'tool Bash {"command": "npm run build"}'
GAVE_UP = "problem: Stopped with work left"


def rests(why):
    return f'until "rests":"{why}'


def told(times):
    return f'until "told":{times},'


def todo(*open_ones, done=()):
    return "tool TodoWrite " + json.dumps({"todos": [*({"content": each, "status": "pending"} for each in open_ones), *({"content": each, "status": "completed"} for each in done)]})


def command(**values):
    return "background " + json.dumps({"description": "Castle", **values})


def agent(name, **values):
    return "agent " + json.dumps({"name": name, "seconds": 90, **values})


class WorkTest(AgentTest):
    def options(self, *extra):
        return super().options(*STILL, *extra)

    def asked_to(self, state, folder=".claude"):
        """All that came to the model as a message, from the person or from the editor: each one was a turn."""
        file = next((self.home / folder).glob(f"projects/*/{state['agentSession']}.jsonl"))
        records = [json.loads(line) for line in file.read_text(encoding="utf-8").split("\n") if line]
        turns = [[part["text"] for part in record["message"]["content"] if part["type"] == "text"] for record in records if record["type"] == "user"]
        return [" ".join(part for part in turn if not part.startswith("[Open")) for turn in turns if turn]

    def is_told(self, state, times, rest):
        """It rests for this reason, and the editor made this many turns."""
        asked = self.asked_to(state)
        self.assertEqual((state["agentKept"]["rests"], state["agentKept"]["told"], sum(each.startswith(WORK_LEFT) for each in asked), state["agentAnswering"]), (rest, times, times, False), (state["agentLines"], asked))
        return [each for each in asked if each.startswith(WORK_LEFT)]

    def one_by_one(self, last):
        """The clock goes on, so that no message waits for its seconds."""
        return [step for count in range(1, last + 1) for step in ("later 4", told(count), ENDS)]


class RestTest(WorkTest):
    """What may rest costs nothing."""
    def test_question_and_its_answer_are_one_turn(self):
        for script in "say 42", f'tool Read {{"file_path": "{NOTES}"}}|say 42':
            with self.subTest(script):
                done = self.talk(script, ENDS, *QUIET)[-1]
                self.is_told(done, 0, "done")
                self.assertEqual(len(self.asked_to(done)), 1)

    def test_work_without_a_list_that_ended_is_left_alone(self):
        done = self.talk(f"{DOES}|say It is built.", ENDS, *QUIET)[-1]
        self.is_told(done, 0, "done")
        self.assertEqual(len(self.asked_to(done)), 1)

    def test_what_the_person_stopped_stays_so(self):
        done = self.talk(f"{todo('Walls', 'Roof')}|say begun|wait", 'until "agentLast":"begun"', "key escape", ENDS, *QUIET)[-1]
        self.is_told(done, 0, "stopped by the person")
        self.assertEqual((len(self.asked_to(done)), done["agentKept"]["open"]), (1, 2))

    def test_question_to_the_person_is_not_talked_over(self):
        done = self.talk(f"{todo('Walls')}|say Which color is right?", ENDS, *QUIET)[-1]
        self.is_told(done, 0, "asks the person in its text")
        waits, done = self.talk(f"{todo('Walls')}|{BASH}|{todo(done=['Walls'])}|say done", ASKS, *QUIET, "state", "key 1", 'until "agentLast":"done"', ENDS, *QUIET)
        self.assertEqual((waits["agentWaiting"], waits["agentKept"]["told"]), (1, 0))
        self.is_told(done, 0, "done")

    def test_nothing_is_said_while_something_of_its_own_moves(self):
        """A sign counts, for longer than one that is silent has here: 12 s."""
        for script in agent("Castle", moves=4, seconds=25), command(seconds=25):
            with self.subTest(script):
                done = self.talk(f"{todo('Walls')}|{script}|say begun", 'until "agentLast":"begun"', ENDS, 'until "agentLast":"Castle ended', ENDS, extra=("--set", "agent.keep-going-still=0.0334"))[-1]
                self.is_told(done, 0, "waits for what it started")

    def test_silent_build_costs_no_turn_in_half_an_hour(self):
        # The clock jumps only after the editor read the file of the agent, which counts as a sign: only there it has all of its tokens.
        for script, seen in (agent("Castle", seconds=600), ('until "agentRunning":["Castle: Running the tests', 'until "out":1230')), (command(silent=True, seconds=600), ('until "agentBackground":["Castle',)):
            with self.subTest(script):
                quiet, done = self.talk(f"{todo('Walls')}|{script}|say begun", 'until "agentLast":"begun"', ENDS, *seen, "later 1500", "wait 200", "state", "later 400", told(1), ENDS, "later 1900", "wait 200", extra=("--set", "agent.keep-going-still=5"))
                self.assertEqual((quiet["agentKept"]["rests"], quiet["agentKept"]["told"]), ("waits for what it started", 0))
                self.assertRegex(self.is_told(done, 1, "waits for what it started")[0], r"\n- Castle: no sign for 3\d min, does it wait for you\?")

    def test_switch_turns_it_off(self):
        done = self.talk(f"{todo('Walls')}|say DONE", ENDS, *QUIET, extra=("--set", "agent.keep-going=false"))[-1]
        self.assertEqual((done["agentKept"]["told"], len(self.asked_to(done))), (0, 1))


class EndTest(WorkTest):
    """It never loops, whatever the model does."""
    def test_after_three_for_nothing_it_says_that_work_is_left(self):
        done = self.talk(f"{todo('Walls', 'Roof')}|say DONE", rests("stands still with work left"), *QUIET)[-1]
        self.is_told(done, 3, "stands still with work left")
        self.assertEqual(len(self.asked_to(done)), 4)
        self.assertEqual(sum(line.startswith(GAVE_UP) for line in done["agentLines"]), 1, done["agentLines"])

    def test_tool_each_time_without_an_entry_less_ends(self):
        self.account(".claude", used=0.1, goes_on=[f"{DOES}|say I go on."])
        done = self.talk(f"{todo('Walls')}|say DONE", ENDS, *self.one_by_one(10), rests("stands still with work left"), *QUIET)[-1]
        self.is_told(done, 10, "stands still with work left")

    def test_one_that_adds_an_entry_for_each_that_it_closes_ends(self):
        def create(number):
            return "tool TaskCreate " + json.dumps({"subject": f"Part {number}", "answer": f"Task #{number} created"})

        self.account(".claude", used=0.1, goes_on=["tool TaskUpdate " + json.dumps({"taskId": str(number), "status": "completed"}) + f"|pause 0.2|{create(number + 1)}|say I go on." for number in range(1, 60)])
        done = self.talk(f"{create(1)}|say DONE", ENDS, *self.one_by_one(50), rests("stands still with work left"), *QUIET)[-1]
        self.is_told(done, 50, "stands still with work left")

    def test_request_that_fails_goes_again_and_not_for_ever(self):
        done = self.talk(f"{DOES}|problem server_error Overloaded", ENDS, "later 4", 'until "agentLast":"I know', ENDS, *QUIET)[-1]
        self.assertEqual((done["agentKept"]["rests"], sum(each.startswith(GO_ON) for each in self.asked_to(done))), ("done", 1))


class LeftTest(WorkTest):
    """Work that is left goes on."""
    def test_done_with_an_open_list_goes_on(self):
        self.account(".claude", used=0.1, goes_on=[f"{todo(done=['Walls', 'Roof'])}|say All of it is done."])
        done = self.talk(f"{todo('Walls', 'Roof')}|say DONE", 'until "agentLast":"All of it', ENDS, *QUIET)[-1]
        words, = self.is_told(done, 1, "done")
        self.assertIn("\n- Walls\n- Roof\n", words)
        self.assertLess(len(words) / 4, 120, "it is a long message")
        self.assertIn("notice: The editor told it to go on: 2 open in its list", done["agentLines"])
        self.assertEqual([line for line in done["agentLines"] if line.startswith("person")], ["person: do t"])

    def test_report_in_the_middle_that_was_read_over_is_named_once(self):
        done = self.talk(f"{DOES}|say I wait for both.|report Review of the walls|say Nothing new.", told(1), ENDS, *QUIET)[-1]
        words, = self.is_told(done, 1, "done")
        self.assertIn('\n- Agent "Review of the walls" handed back: finished\n', words)

    def test_report_that_was_taken_up_is_not_named(self):
        done = self.talk(f"{DOES}|say I wait.|report Review of the walls|{DOES}|say It is in.", 'until "agentLast":"It is in', ENDS, *QUIET)[-1]
        self.is_told(done, 0, "done")

    def test_agent_that_stands_still_is_told_and_the_wait_doubles(self):
        """As on 30/12 at 12:34: one handed back in the middle of the turn, and the other waited for the conversation that waited for it."""
        script = f"{agent('Castle', stands=True)}|say I wait for both.|report Review of the walls|say Nothing new."
        first, done = self.talk(script, told(1), ENDS, "state", told(2), ENDS)
        self.assertEqual(first["agentKept"]["told"], 1)
        named, again = [each for each in self.asked_to(done) if each.startswith(WORK_LEFT)]
        self.assertIn("handed back: finished", named)
        self.assertRegex(named, r"\n- Castle: no sign for \d+ s, does it wait for you\?")
        self.assertNotIn("handed back", again)
        self.assertEqual(done["agentRunning"][0].split(":")[0], "Castle", "it was stopped")


class LimitTest(WorkTest):
    """The time of the plan is the only clock, and nobody has to write."""
    SCRIPT = f"{DOES}|say begun|limit"
    AT_LIMIT = rests("waits for the limit of its model")

    def fill(self, seconds):
        self.account(".claude", used=0.1, small=True, refills=True, returns=int(time.time()) + seconds)

    def went_on(self, state):
        self.assertEqual((state["agentKept"]["rests"], [each.startswith(GO_ON) for each in self.asked_to(state)], state["agentBlocked"]), ("done", [False, True], False), state["agentLines"])

    def test_it_goes_on_when_the_limit_returns(self):
        self.fill(12)
        waits, done = self.talk(self.SCRIPT, self.AT_LIMIT, "state", 'until "agentLast":"I know', ENDS, *QUIET)
        self.assertEqual(len([line for line in waits["agentLines"] if line.startswith("notice: At the limit of its model. The editor goes on by itself at ")]), 1)
        self.went_on(done)

    def test_it_goes_on_after_a_restart_too(self):
        for seconds, there in ((25, ()), (15, ("wait 5",))):  # it returns after the restart, or while no editor runs
            with self.subTest(seconds):
                self.fill(seconds)
                self.talk(self.SCRIPT, self.AT_LIMIT, "wait 90")
                if there:
                    time.sleep(15)
                done = self.play("wait 20", 'until "agentLast":"I know', ENDS, *QUIET, "state", extra=self.options(*READY))[-1]
                self.went_on(done)

    def test_person_who_closes_the_window_ends_the_wait(self):
        self.fill(15)
        waited = self.talk(self.SCRIPT, self.AT_LIMIT, "wait 90")[-1]
        time.sleep(15)
        done = self.play("wait 20", 'until "agentLines":["person', *QUIET, "state", extra=self.options())[-1]
        self.assertEqual((done["agentKept"]["rests"], self.asked_to(done)), ("stopped by the person", self.asked_to(waited)))


class RestartTest(WorkTest):
    def test_work_that_was_cut_goes_on_with_its_list(self):
        self.account(".claude", used=0.1, goes_on=[f"{todo(done=['Walls', 'Roof'])}|say All of it is done."])
        before = self.talk(f"{todo('Walls', 'Roof')}|say begun|wait", 'until "agentLast":"begun"', "wait 90")[-1]
        self.assertEqual(before["agentKept"]["open"], 2)
        done = self.play("wait 20", 'until "agentLast":"All of it', ENDS, *QUIET, "state", extra=self.options(*READY))[-1]
        self.is_told(done, 1, "done")
        self.assertEqual([each.startswith(GO_ON) for each in self.asked_to(done)], [False, True, False])

    def test_count_goes_on_after_the_restart(self):
        self.talk(f"{todo('Walls')}|say DONE", told(2), ENDS, "wait 90")
        done = self.play("wait 20", rests("stands still with work left"), *QUIET, "state", extra=self.options(*READY))[-1]
        self.is_told(done, 3, "stands still with work left")

    def test_nothing_goes_on_when_the_person_closed_the_window(self):
        self.talk(f"{todo('Walls')}|say begun|wait", 'until "agentLast":"begun"', "wait 90")
        done = self.play("wait 20", 'until "agentLines":["person', *QUIET, "state", extra=self.options())[-1]
        self.is_told(done, 0, "stopped by the person")
        self.assertEqual(len(self.asked_to(done)), 1)


class WindowsTest(WorkTest, MessageTest):
    """With another window that writes to it."""
    def test_message_that_waits_does_not_hold_up_the_end_of_the_limit(self):
        self.account(".claude", used=0.1, small=True, refills=True, returns=int(time.time()) + 25)
        self.join(8)  # it waits for others when the limit comes
        (self.other / "t").write_text(LimitTest.SCRIPT.replace("|limit", "|pause 4|limit"), encoding="utf-8")
        here, _ = self.window(self.folder), self.window(self.other, "open notes.txt", "run agent.focus", "wait 5", *say("do t"))
        wait_until(lambda: self.state(here) == "working")
        here.send_message(folder=str(self.other), text="say theirs")
        wait_until(lambda: "limit" in self.state(here))
        self.refuses("stopped at the limit of its account", here.send_message, folder=str(self.other), text="say too late")
        session = self.described(here)["conversations"][0]["session"]
        self.has_message(session, "say theirs")
        asked = self.asked_to({"agentSession": session})
        self.assertEqual([each.startswith(GO_ON) for each in asked], [False, True, False], asked)

    def test_two_that_answer_each_other_end(self):
        """The editor tells the first, that one asks the second, and the answer of the second is no new work of the person."""
        (self.store / "settings.json").write_text(json.dumps({"agent.join-messages": 0, "agent.bypass": True}), encoding="utf-8")
        never_asks = 'click "What it can do by itself"', "wait 5", 'click "Bypass permissions"', "wait 5"
        answer = "use send_message " + json.dumps({"folder": str(self.folder), "text": "Thank you."})
        ask = "use send_message " + json.dumps({"folder": str(self.other), "text": f"Hello.|{answer}|Bye."}).replace("|", "\\u007c")  # it is one step here, and three there
        self.account(".claude", used=0.1, goes_on=[f"{ask}|say I asked."])
        self.scripts(t=f"{todo('Walls')}|say DONE")
        self.window(self.other, "run agent.focus", "wait 5", *never_asks, *say("say here"))
        done = self.panel(*never_asks, *say("do t"), ENDS, *self.one_by_one(10), rests("stands still with work left"), *QUIET)[-1]
        self.is_told(done, 10, "stands still with work left")
        self.assertIn(sum("Thank you." in each for each in self.asked_to(done)), range(3, 11), "at most one answer for each time that it was told")
