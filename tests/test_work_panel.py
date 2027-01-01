"""Checks the column of the work: what runs, the list of steps, and the feed of texts, pictures, edits and reads (docs/specs/work.md).

Build first (zig build), then in this folder: python -m unittest test_work_panel
The pictures go to zig-out/work-panel.
"""
import json
from pathlib import Path

from test_agent import BASH, ENDS, NOTES, SPIN, AgentTest, agent, own, say

PICTURES = Path(__file__).resolve().parents[1] / "zig-out/work-panel"
BEGUN = 'until "agentLast":"begun"'
COMMAND = "background " + json.dumps({"description": "Watch the windows", "seconds": 90})


def read(name):
    return "tool Read " + json.dumps({"file_path": name})


def todos(**steps):
    """Each step with what the model says of it."""
    return "tool TodoWrite " + json.dumps({"todos": [{"content": text, "status": state} for text, state in steps.items()]})


class WorkPanelTest(AgentTest):
    TEN = [f"Step {number} of the roadmap" for number in range(1, 11)]

    def panel_of(self, script, *steps, size="1600x1000"):
        """Without a document the work has a column."""
        self.forget()
        self.scripts(t=script)
        return self.play("run agent.focus", "wait 5", *say("do t"), *steps, extra=[*self.options(), "--size", size])

    def test_what_runs_has_a_quarter_and_the_list_the_next(self):
        script = f"{own('work', open=self.TEN)}|{agent('castle', seconds=90)}|{COMMAND}|say begun"
        PICTURES.mkdir(parents=True, exist_ok=True)
        for size in "1280x900", "1600x1000", "1280x560":
            with self.subTest(size):
                state = self.panel_of(script, BEGUN, 'until "castle: tool Bash"', "wait 20", f"shot {PICTURES / f'ten-{size}.png'}", "wait 5", "state", size=size)[-1]
                box, steps, feed = state["workParts"]
                if size != "1280x560":
                    self.assertAlmostEqual(box / (box + steps + feed), 0.25, delta=0.02)
                self.assertGreaterEqual(min(steps, feed), 85)
                self.assertEqual(state["workSteps"], [f"now: {self.TEN[0]}", *(f"next: {each}" for each in self.TEN[1:])])

    def test_both_lines_move(self):
        script = f"{own('work', open=self.TEN)}|{agent('castle', seconds=90)}|say begun"
        before, first, second = self.panel_of(script, BEGUN, 'until "castle: tool Bash"', "wait 20", "state", 'drag "Line between the agents and the steps" 1350 420', "wait 5", "state",
                                              'drag "Line between the steps and the feed" 1350 560', "wait 5", "state")
        self.assertGreater(first["workParts"][0], before["workParts"][0] + 60)
        self.assertEqual(second["workParts"][0], first["workParts"][0])
        self.assertLess(second["workParts"][1], first["workParts"][1] - 40)
        self.assertGreater(second["workParts"][2], first["workParts"][2] + 40)

    def test_without_steps_one_line_says_so(self):
        for size in "1280x900", "1600x1000":
            state = self.panel_of(f"{agent('castle', seconds=90)}|say begun", BEGUN, 'until "castle: tool Bash"', "wait 20", f"shot {PICTURES / f'none-{size}.png'}", "wait 5", "state", "names", size=size)
            self.assertEqual(state[0]["workSteps"], [])
            self.assertLess(state[0]["workParts"][1], 40)

    def test_step_in_progress_is_first_and_the_done_ones_are_one_line(self):
        script = todos(Walls="completed", Roof="pending", Doors="in_progress", Floor="completed") + "|say begun"
        closed, opened = self.panel_of(script, BEGUN, ENDS, "wait 10", "names", 'click "Steps that are done"', "wait 10", "names")
        state = self.panel_of(script, BEGUN, ENDS, "wait 10", "state")[-1]
        self.assertEqual(state["workSteps"], ["now: Doors", "next: Roof", "done: Walls", "done: Floor"])
        closed, opened = ([each[1] for each in names["names"]] for names in (closed, opened))
        self.assertIn("Now: Doors", closed)
        self.assertNotIn("Done: Walls", closed)
        self.assertIn("Done: Walls", opened)

    def test_step_of_the_tool_is_now_only_while_something_goes_on(self):
        waits, rested = self.panel_of(f"{own('work', open=['Walls', 'Roof'])}|pause 4|say Which color is right?", 'until "workSteps":["now: Walls","next: Roof"]', "state", 'until "agentLast":"Which', ENDS, "wait 10", "state")
        self.assertEqual(waits["workSteps"][0], "now: Walls")
        self.assertEqual(rested["workSteps"], ["next: Walls", "next: Roof"])

    def test_feed_has_reads_together_edits_and_what_failed(self):
        edit = "tool Edit " + json.dumps({"file_path": NOTES, "old_string": "one", "new_string": "ONE"})
        fails = "tool Bash " + json.dumps({"command": "npm run broken", "error": "It broke"})
        script = f"{read(NOTES)}|tool Bash {{\"command\": \"ls\"}}|{read(SPIN)}|tool Grep {{\"pattern\": \"x\"}}|{edit}|{fails}|say begun"
        state, names = self.panel_of(script, BEGUN, ENDS, "wait 10", "state", 'click "Read 2 files"', "wait 10", f"shot {PICTURES / 'feed.png'}", "wait 5", "names")
        self.assertEqual(state["agentWorkRows"], ["main: person do t", "main: reads 2", "main: tool Edit", "main: tool Bash"])
        self.assertEqual(state["agentWorkHidden"], ["main: tool Bash", "main: tool Grep"])

    def test_step_that_waits_for_the_person_is_in_the_feed(self):
        state = self.panel_of(f"{BASH}|say begun", 'until "agentWaiting":1', "wait 5", "state")[-1]
        self.assertIn("main: tool Bash", state["agentWorkRows"])

    def test_long_text_of_an_agent_is_cut_and_opens(self):
        says = "\n\n".join(f"Line {number} of the door" for number in range(40))
        state, closed, opened = self.panel_of(f"{agent('castle', seconds=90, says=says)}|say begun", BEGUN, 'until "castle: text Line 0', "wait 10", "state", "names", 'click "69 more lines"', "wait 10", "names")
        self.assertIn("castle: text", " ".join(state["agentWorkRows"]))
        closed, opened = ([each[1] for each in shown["names"]] for shown in (closed, opened))
        self.assertIn("69 more lines", closed)
        self.assertNotIn("69 more lines", opened)  # and its end is below

    def test_turn_opened_from_the_chat_has_all_its_steps(self):
        shown, hidden = self.panel_of("tool Bash {\"command\": \"ls\"}|say begun", BEGUN, ENDS, "wait 10", 'click "Work of this message"', "wait 10", "state", 'click "Hide the other steps"', "wait 10", "state")
        self.assertIn("main: tool Bash", shown["agentWorkRows"])
        self.assertEqual(hidden["agentWorkRows"], ["main: person do t"])
