"""Windowed UI checks for Antigravity (agy) provider inside NextEditor.

Build first (zig build), then in this folder: python -m unittest test_agy_ui -v
Uses tests/fake_agy.py via --agy so no real Antigravity account is touched.
"""
import unittest

from editor import ROOT, FolderTest

AGY = ROOT / "tests/fake_agy.py"
CLAUDE = ROOT / "tests/fake_claude.py"
NOTES = "notes.txt"
OPEN = (f"open {NOTES}", "run agent.focus", "wait 5")
SEND = "key enter"
ASKS = 'until "agentHears":true'
ENDS = 'until "agentAnswering":false'


class AgyUiTest(FolderTest):
    def setUp(self):
        super().setUp()
        self.home = self.place / "home"
        self.write(NOTES, "one\ntwo\nthree\n")

    def run_editor(self, *steps, with_claude=False):
        extra = ["--agy", str(AGY), "--accounts", str(self.home), "--settings", str(self.store)]
        if with_claude:
            extra += ["--claude", str(CLAUDE)]
        return self.play(*steps, "state", extra=extra, seconds=60)[-1]

    def test_standalone_agy_turn_permission_and_answer(self):
        state = self.run_editor(
            *OPEN,
            "type hello",
            SEND,
            ASKS,
            "key enter",
            ENDS,
        )
        self.assertFalse(state["agentAnswering"])
        self.assertFalse(state["agentHears"])
        self.assertTrue(any("Done." in line for line in state["agentLines"]))

    def test_agy_error_limit_stops_turn_cleanly(self):
        state = self.run_editor(
            *OPEN,
            "type error_limit",
            SEND,
            ENDS,
        )
        self.assertFalse(state["agentAnswering"])
        self.assertTrue(any("RESOURCE_EXHAUSTED" in line for line in state["agentLines"]))

    def test_agy_error_login_stops_turn_cleanly(self):
        state = self.run_editor(
            *OPEN,
            "type error_login",
            SEND,
            ENDS,
        )
        self.assertFalse(state["agentAnswering"])
        self.assertTrue(any("UNAUTHENTICATED" in line for line in state["agentLines"]))


if __name__ == "__main__":
    unittest.main()
