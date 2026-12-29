"""Checks that Claude Code goes on in a keeper when the window restarts or falls (docs/specs/nexthost.md, Keepers).

Build first (zig build), then in this folder: python -m unittest test_kept_chat
"""
import os

from test_agent import ENDS, AgentTest

KEPT = "--set", "keep.programs=true", "--host", f"--owner {os.getpid()}"


class KeptChatTest(AgentTest):
    def keepers(self):
        """The copies of the program that keeps others. There is none before the first keeper."""
        return list(self.store.glob("host/*/nexthost.exe"))

    def test_claude_answers_through_a_keeper(self):
        done = self.talk("say first|pause 1|say second", ENDS, extra=KEPT)[-1]
        self.assertEqual((done["agentLast"], len(self.keepers()), self.processes()), ("second", 1, 1))

    def test_without_the_setting_there_is_no_keeper(self):
        done = self.talk("say first", ENDS)[-1]
        self.assertEqual((done["agentLast"], self.keepers(), self.processes()), ("first", [], 1))
