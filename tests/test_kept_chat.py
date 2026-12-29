"""Checks that Claude Code goes on in a keeper when the window restarts or falls (docs/specs/nexthost.md, Keepers).

Build first (zig build), then in this folder: python -m unittest test_kept_chat
"""
import os
import subprocess
import sys

from editor import command, wait_until
from test_agent import ASKS, BASH, ENDS, OPEN, AgentTest, say


class KeptChatTest(AgentTest):
    def setUp(self):
        super().setUp()
        # The keepers end with this one, so none is left over from a test that fails.
        self.owner = subprocess.Popen([sys.executable, "-c", "input()"], stdin=subprocess.PIPE)
        self.addCleanup(self.end_owner)
        self.kept = "--set", "keep.programs=true", "--host", f"--owner {self.owner.pid}"

    def end_owner(self):
        self.owner.kill()
        self.owner.wait()
        self.owner.stdin.close()

    def keepers(self):
        """The copies of the program that keeps others. There is none before the first keeper."""
        return list(self.store.glob("host/*/nexthost.exe"))

    def saved(self):
        """What the file says of the first conversation."""
        return next(iter(next(iter(self.stored().get("projects", {}).values()), {}).get("open") or []), {})

    def fall(self, script, *then, is_saved=lambda saved: True):
        """Sends the script, does the rest, and kills the window when its file has what it should."""
        self.settle({})
        self.scripts(t=script)
        window = subprocess.Popen(command("wait 20", *OPEN, *say("do t"), *then, "state", 'until "never":true', folder=self.folder, extra=self.options(*self.kept)), stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, encoding="utf-8")
        self.addCleanup(window.stdout.close)
        self.addCleanup(window.wait)
        self.addCleanup(window.kill)
        self.assertTrue(window.stdout.readline().startswith('{"'))
        wait_until(lambda: self.saved().get("keeper", {}).get("ready") and is_saved(self.saved()), 20, "the window did not save it")
        window.kill()
        window.wait()

    def people(self, state):
        return [line for line in state["agentLines"] if line.startswith("person")]

    def test_the_answer_that_went_on_is_there_when_the_window_opens_again(self):
        self.fall("say first|pause 4|say second", 'until "agentLast":"first"')
        done = self.panel('until "agentLast":"second"', ENDS, extra=self.kept)[-1]
        self.assertEqual((done["agentLines"], self.processes()), (["person: do t", "text: first", "text: second"], 1))
        self.assertEqual(self.texts(done["agentSession"]), ["do t", "first", "second"], "nothing was said to Claude again")

    def test_a_question_that_nobody_answered_is_there_again(self):
        self.fall(BASH + "|say went on", ASKS)
        asked, done = self.panel(ASKS, "state", 'click "Yes"', ENDS, extra=self.kept)
        self.assertEqual((asked["agentWaiting"], done["agentLast"], self.people(done), self.processes()), (1, "went on", ["person: do t"], 1))

    def test_a_question_that_was_answered_is_not_asked_again(self):
        self.fall('ask Bash {"command": "npm test", "seconds": 5}|say went on', ASKS, 'click "Yes"', 'until "agentHears":false', is_saved=lambda saved: saved["keeper"]["answered"])
        back, done = self.panel('until "agentAnswering":true', "state", ENDS, extra=self.kept)
        self.assertEqual((back["agentWaiting"], done["agentWaiting"], done["agentLast"], self.processes()), (0, 0, "went on", 1))

    def test_a_message_that_waited_is_read_once(self):
        self.fall("say first|pause 5|say second", 'until "agentLast":"first"', *say("say third"), is_saved=lambda saved: saved["keeper"]["queue"])
        done = self.panel('until "agentLast":"third"', ENDS, extra=self.kept)[-1]
        self.assertEqual((self.people(done), done["agentDraft"], done["agentQueue"], self.processes()), (["person: do t", "person: say third"], "", 0, 1))
        self.assertEqual(self.texts(done["agentSession"]).count("say third"), 1)

    def test_a_conversation_at_rest_goes_on_in_the_same_process(self):
        self.fall("say first", ENDS, is_saved=lambda saved: saved["keeper"]["line"] > 0 and not saved.get("working"))
        done = self.panel('until "agentLast":"first"', *say("say second"), 'until "agentLast":"second"', ENDS, extra=self.kept)[-1]
        self.assertEqual((done["agentLines"], self.processes()), (["person: do t", "text: first", "person: say second", "text: second"], 1))
        names = (self.home / ".claude/requests.txt").read_text(encoding="utf-8").splitlines()
        self.assertEqual(len(names), len(set(names)))

    def test_without_its_keeper_the_conversation_goes_on_in_a_new_process(self):
        self.fall("say first|pause 30|say second", 'until "agentLast":"first"')
        self.end_owner()
        back = self.panel('until "agentLast":"I know', ENDS, extra=(*self.kept[:-1], f"--owner {os.getpid()}"))[-1]
        self.assertIn("notice: The editor started again. Going on from where it stopped", back["agentLines"])
        self.assertEqual((self.people(back), self.processes()), (["person: do t"], 2))

    def test_claude_answers_through_a_keeper(self):
        done = self.talk("say first|pause 1|say second", ENDS, extra=self.kept)[-1]
        self.assertEqual((done["agentLast"], len(self.keepers()), self.processes()), ("second", 1, 1))

    def test_without_the_setting_there_is_no_keeper(self):
        done = self.talk("say first", ENDS)[-1]
        self.assertEqual((done["agentLast"], self.keepers(), self.processes()), ("first", [], 1))
