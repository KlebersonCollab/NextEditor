"""End-to-end tests for multi-provider agent links (ACP, Codex, custom ACP config, handoff).

Build first (zig build), then in this folder: python -m unittest test_providers -v
"""
import unittest

from editor import ROOT, FolderTest

ACP = ROOT / "tests/fake_acp.py"
CODEX = ROOT / "tests/fake_codex.py"
NOTES = "notes.txt"
OPEN = (f"open {NOTES}", "run agent.focus", "wait 5")
SEND = "key enter"
ASKS = 'until "agentHears":true'
ENDS = 'until "agentAnswering":false'


class MultiProviderTest(FolderTest):
    def setUp(self):
        super().setUp()
        self.home = self.place / "home"
        self.write(NOTES, "alpha\nbeta\n")

    def test_acp_link_turn_and_permission_approval(self):
        extra = ["--acp", str(ACP), "--accounts", str(self.home), "--settings", str(self.store)]
        state = self.play(
            *OPEN,
            "type ask_perm",
            SEND,
            ASKS,
            "key enter",
            ENDS,
            "state",
            extra=extra,
            seconds=60,
        )[-1]
        self.assertEqual(state["agentProvider"], "opencode")
        self.assertIn("opencode", state["agentProviders"])
        self.assertFalse(state["agentAnswering"])
        self.assertTrue(any("ACP Done." in line for line in state["agentLines"]))

    def test_codex_app_server_turn_and_approval(self):
        extra = ["--codex", str(CODEX), "--accounts", str(self.home), "--settings", str(self.store)]
        state = self.play(
            *OPEN,
            "type ask_perm",
            SEND,
            ASKS,
            "key enter",
            ENDS,
            "state",
            extra=extra,
            seconds=60,
        )[-1]
        self.assertEqual(state["agentProvider"], "codex")
        self.assertIn("codex", state["agentProviders"])
        self.assertFalse(state["agentAnswering"])
        self.assertTrue(any("Codex Approved." in line for line in state["agentLines"]))

    def test_custom_acp_agent_from_setting(self):
        custom = f"MyBot={ACP.as_posix()} acp"
        extra = ["--set", f"agent.acp-agents={custom}", "--accounts", str(self.home), "--settings", str(self.store)]
        state = self.play(
            *OPEN,
            "type hello custom",
            SEND,
            ENDS,
            "state",
            extra=extra,
            seconds=60,
        )[-1]
        self.assertEqual(state["agentProvider"], "acp:mybot")
        self.assertIn("acp:mybot", state["agentProviders"])
        self.assertTrue(any("ACP reply:" in line and "hello custom" in line for line in state["agentLines"]))

    def test_handoff_from_acp_to_codex_carries_timeline_context(self):
        extra = ["--acp", str(ACP), "--codex", str(CODEX), "--accounts", str(self.home), "--settings", str(self.store)]
        state = self.play(
            *OPEN,
            "type first question on acp",
            SEND,
            ENDS,
            'click "##account-row"',
            "wait 5",
            'click "Codex"',
            "wait 5",
            "type continue on codex",
            SEND,
            ENDS,
            "state",
            extra=extra,
            seconds=60,
        )[-1]
        self.assertEqual(state["agentProvider"], "codex")
        self.assertTrue(any("CODEX_HANDOFF_OK:" in line and "OpenCode" in line for line in state["agentLines"]))

    def test_timeline_menu_handoff_opens_new_tab_with_context(self):
        extra = ["--acp", str(ACP), "--codex", str(CODEX), "--accounts", str(self.home), "--settings", str(self.store)]
        state = self.play(
            *OPEN,
            "type initial goal on opencode",
            SEND,
            ENDS,
            'click "More"',
            "wait 5",
            'click "Codex"',
            "wait 5",
            "run agent.focus",
            "wait 5",
            "type carry on",
            SEND,
            ENDS,
            "state",
            extra=extra,
            seconds=60,
        )[-1]
        self.assertEqual(state["agentTabs"], 2)
        self.assertEqual(state["agentProvider"], "codex")
        self.assertTrue(any("CODEX_HANDOFF_OK:" in line and "OpenCode" in line for line in state["agentLines"]))

    def test_provider_isolated_account_folder_sets_env(self):
        # Pre-seed an isolated Codex account folder in accounts store to verify CODEX_HOME isolation.
        isolated = self.home / ".nexteditor/accounts/codex/work"
        isolated.mkdir(parents=True, exist_ok=True)
        self.store.mkdir(parents=True, exist_ok=True)
        store_file = self.store / "assistant.json"
        import json
        store_file.write_text(json.dumps({
            "providers": {
                "codex": {
                    "active": "work",
                    "list": [{"id": "work", "name": "Work", "folder": isolated.as_posix()}],
                }
            }
        }), encoding="utf-8")
        extra = ["--codex", str(CODEX), "--accounts", str(self.home), "--settings", str(self.store)]
        state = self.play(
            *OPEN,
            "type show_env",
            SEND,
            ENDS,
            "state",
            extra=extra,
            seconds=60,
        )[-1]
        self.assertEqual(state["agentProvider"], "codex")
        self.assertTrue(any("CODEX_ENV=" in line and "work" in line.lower() for line in state["agentLines"]))


if __name__ == "__main__":
    unittest.main()
