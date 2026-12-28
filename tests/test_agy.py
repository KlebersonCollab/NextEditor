"""Checks the Antigravity link parsers and mode conversions without opening a window.
Builds a small probe executable from src/agent/agy_link.cpp using zig c++.

Run from this folder: python -m unittest test_agy.py
"""
import json
import os
import shutil
import subprocess
import unittest

from test_rulebook import ROOT, zig

PLACE = ROOT / f"zig-out/tests/agy-{os.getpid()}"
PROBE = PLACE / "probe.exe"
SOURCES = [
    "tests/agy_probe.cpp",
    "src/agent/agy_link.cpp",
    "src/agent/claude_link.cpp",
    "src/platform/files.cpp",
    "src/platform/json_text.cpp",
    "src/platform/process.cpp",
    "src/platform/processors.cpp",
    "src/platform/agent_ceiling.cpp",
]
LIBS = ["-ladvapi32", "-lshell32", "-lole32", "-luser32", "-lpsapi"]


def setUpModule():
    PLACE.mkdir(parents=True, exist_ok=True)
    subprocess.run(
        [
            zig(),
            "c++",
            "-target",
            "x86_64-windows-gnu",
            "-std=c++23",
            "-O1",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-DUNICODE",
            "-D_UNICODE",
            "-DNOMINMAX",
            "-DWIN32_LEAN_AND_MEAN",
            "-Isrc",
            "-isystem",
            "thirdparty/nlohmann",
            *SOURCES,
            *LIBS,
            "-o",
            PROBE,
        ],
        cwd=ROOT,
        check=True,
    )


def tearDownModule():
    if PLACE.exists():
        shutil.rmtree(PLACE)


def ask(*arguments, text=""):
    done = subprocess.run([PROBE, *arguments], input=text.encode("utf-8"), capture_output=True, check=True, timeout=60)
    return json.loads(done.stdout.decode("utf-8"))


class AgyModeTest(unittest.TestCase):
    def test_round_trip(self):
        self.assertEqual(ask("modes", "default"), {"toAgy": "default", "fromAgy": "default"})
        self.assertEqual(ask("modes", "acceptEdits"), {"toAgy": "accept-edits", "fromAgy": "default"})
        self.assertEqual(ask("modes", "accept-edits"), {"toAgy": "default", "fromAgy": "acceptEdits"})
        self.assertEqual(ask("modes", "auto"), {"toAgy": "auto", "fromAgy": "auto"})
        self.assertEqual(ask("modes", "plan"), {"toAgy": "plan", "fromAgy": "plan"})
        self.assertEqual(ask("modes", "unknown-mode"), {"toAgy": "default", "fromAgy": "default"})


class AgyParserTest(unittest.TestCase):
    def test_parse_models(self):
        sample = (
            "Fetching available models...\r\n"
            "gemini-4-neon-high\tGemini Neon (High)\r\n"
            "claude-sonnet-5-5-medium\tClaude Sonnet 5.5 (Medium)\n"
            "\n"
            "ignored-line-without-tab\n"
        )
        rows = ask("models", text=sample)
        self.assertEqual(
            rows,
            [
                {"id": "gemini-4-neon-high", "name": "Gemini Neon (High)"},
                {"id": "claude-sonnet-5-5-medium", "name": "Claude Sonnet 5.5 (Medium)"},
            ],
        )

    def test_parse_usage(self):
        sample = (
            "Gemini Models\tWeekly Limit Remaining\t25%\t2026-12-29T17:07:49Z\r\n"
            "Gemini Models\tFive Hour Limit Remaining\t96%\t2026-12-28T09:33:46Z\n"
            "Claude and GPT models\tFive Hour Limit Remaining\tdisabled\t\n"
            "Bad Group\tBad Window\tnotanumber\t\n"
        )
        rows = ask("usage", text=sample)
        self.assertEqual(len(rows), 3)
        self.assertAlmostEqual(rows[0]["used"], 0.75, places=4)
        self.assertGreater(rows[0]["returns"], 0)
        self.assertFalse(rows[0]["disabled"])
        self.assertAlmostEqual(rows[1]["used"], 0.04, places=4)
        self.assertTrue(rows[2]["disabled"])
        self.assertEqual(rows[2]["returns"], 0)

    def test_parse_servers(self):
        sample = (
            "NAME       TYPE   STATUS    COMMAND/URL\r\n"
            "rulebook   stdio  enabled   npx -y --package=@hivehub/rulebook rulebook-mcp\r\n"
            "localtool  stdio  disabled  C:\\Tools\\My Tool.exe --mcp\n"
        )
        rows = ask("servers", text=sample)
        self.assertEqual(
            rows,
            [
                {"name": "rulebook", "type": "stdio", "status": "enabled", "command": "npx -y --package=@hivehub/rulebook rulebook-mcp"},
                {"name": "localtool", "type": "stdio", "status": "disabled", "command": "C:\\Tools\\My Tool.exe --mcp"},
            ],
        )

    def test_parse_conversations(self):
        sample = (
            "Saved conversations: 2 (total 10.0 MB)\r\n"
            "\r\n"
            "ID                                    SIZE     MODIFIED          STATUS  TITLE\r\n"
            "043e0818-e299-47d6-9d21-79c4b6e95a70  21.2 MB  2026-12-18 12:29  idle    Sistema PubSub FastAPI Vue3\r\n"
            "0aa90c47-1d31-4235-af15-8d233a8e54d8  12.4 MB  2026-12-28 02:07  active  Compile editor and merge Claude\n"
            "\n"
            "Showing 2 of 2 conversations (use --limit 0 to show all).\n"
        )
        rows = ask("conversations", text=sample)
        self.assertEqual(len(rows), 2)
        self.assertEqual(rows[0]["id"], "043e0818-e299-47d6-9d21-79c4b6e95a70")
        self.assertEqual(rows[0]["title"], "Sistema PubSub FastAPI Vue3")
        self.assertGreater(rows[0]["modified"], 0)
        self.assertEqual(rows[1]["title"], "Compile editor and merge Claude")

    def test_live_cli_outputs_parse(self):
        if shutil.which("agy") is None:
            self.skipTest("agy CLI not installed")
        models = subprocess.run(["agy", "models"], capture_output=True, text=True, check=True, timeout=30).stdout
        self.assertGreater(len(ask("models", text=models)), 0)
        usage = subprocess.run(["agy", "usage"], capture_output=True, text=True, check=True, timeout=30).stdout
        self.assertGreater(len(ask("usage", text=usage)), 0)
        servers = subprocess.run(["agy", "mcp", "list"], capture_output=True, text=True, check=True, timeout=30).stdout
        ask("servers", text=servers)
        convos = subprocess.run(["agy", "conversations", "list", "--limit", "5"], capture_output=True, text=True, check=True, timeout=30).stdout
        self.assertGreater(len(ask("conversations", text=convos)), 0)


class AgySessionE2ETest(unittest.TestCase):
    def test_fake_acp_full_turn_and_controls(self):
        fake = str(ROOT / "tests/fake_agy.py")
        data = ask("session", fake)
        self.assertTrue(data["gotResult"])
        self.assertTrue(data["gotModeUpdate"])
        self.assertEqual(data["sessionId"], "fake-session-001")
        self.assertEqual(len(data["models"]), 2)
        self.assertEqual(len(data["modes"]), 3)

        events = data["events"]
        subtypes = {(e.get("type"), e.get("subtype")) for e in events}
        self.assertIn(("system", "commands"), subtypes)
        self.assertIn(("system", "session_title_changed"), subtypes)
        self.assertIn(("system", "pre_tool_use"), subtypes)
        self.assertIn(("system", "context_usage"), subtypes)
        self.assertIn(("system", "status"), subtypes)
        self.assertIn(("control_request", None), subtypes)
        self.assertIn(("result", None), subtypes)

        title_evt = next(e for e in events if e.get("type") == "system" and e.get("subtype") == "session_title_changed")
        self.assertEqual(title_evt["title"], "Fake ACP Chat")

        pre_tool = next(e for e in events if e.get("type") == "system" and e.get("subtype") == "pre_tool_use")
        self.assertEqual(pre_tool["tool_name"], "Edit")
        self.assertEqual(pre_tool["input"].get("file_path"), "main.cpp")

        usage_evt = next(e for e in events if e.get("type") == "system" and e.get("subtype") == "context_usage")
        self.assertEqual(usage_evt["usage"]["thoughtTokens"], 15)
        self.assertEqual(usage_evt["usage"]["cachedInputTokens"], 30)

        tool_results = [
            item
            for e in events
            if e.get("type") == "user"
            for item in (e.get("message", {}).get("content") or [])
            if item.get("type") == "tool_result"
        ]
        self.assertEqual(len(tool_results), 1)
        self.assertEqual(tool_results[0]["content"], "ok:allow_once_id")


if __name__ == "__main__":
    unittest.main()
