"""Checks what the other agents may do: the links of Codex and of ACP, with the fake agents and without a window.
Builds a small probe from src/agent with zig c++.

Run from this folder: python -m unittest test_links.py
"""
import json
import os
from pathlib import Path
import subprocess
import sys
import unittest

from editor import remove
from test_rulebook import ROOT, zig

PLACE = ROOT / f"zig-out/tests/links-{os.getpid()}"
PROBE = PLACE / "probe.exe"
SOURCES = ["tests/link_probe.cpp", *(f"src/agent/{name}.cpp" for name in ("acp_link", "agent_link", "claude_link", "codex_link")),
           *(f"src/platform/{name}.cpp" for name in ("agent_ceiling", "files", "json_text", "process", "processors"))]
FLAGS = ["-target", "x86_64-windows-gnu", "-std=c++23", "-O1", "-Wall", "-Wextra", "-Werror", "-DUNICODE", "-D_UNICODE", "-DNOMINMAX", "-DWIN32_LEAN_AND_MEAN", "-Isrc", "-isystem", "thirdparty/nlohmann"]
LIBS = ["-ladvapi32", "-lshell32", "-lole32", "-luser32", "-lpsapi"]
ACP, CODEX = ROOT / "tests/fake_acp.py", ROOT / "tests/fake_codex.py"


def setUpModule():
    PLACE.mkdir(parents=True, exist_ok=True)
    subprocess.run([zig(), "c++", *FLAGS, *SOURCES, *LIBS, "-o", PROBE], cwd=ROOT, check=True)


def tearDownModule():
    remove(PLACE)  # the programs behind a batch file end a moment later


def ask(*arguments, wanted=None, folder=PLACE, **variables):
    own = {name: value for name, value in os.environ.items() if name.upper() != "NODEFAULTCURRENTDIRECTORYINEXEPATH"}  # some agents run the tests with it
    done = subprocess.run([PROBE, *arguments], input=json.dumps(wanted or {}).encode(), capture_output=True, check=True, timeout=60, cwd=folder, env={**own, **variables})
    return json.loads(done.stdout.decode("utf-8"))


def say(*texts):
    return [{"say": text} for text in texts]


def text_of(seen):
    parts = [event["event"]["delta"].get("text", "") for event in seen["events"] if event["type"] == "stream_event" and event["event"]["type"] == "content_block_delta"]
    return "".join(parts)


def results(seen):
    return [event for event in seen["events"] if event["type"] == "result"]


def told_modes(seen):
    return [event["permissionMode"] for event in seen["events"] if event.get("subtype") == "status"]


def requests(seen):
    return [event["request"] for event in seen["events"] if event["type"] == "control_request"]


class ProgramTest(unittest.TestCase):
    """No program is taken from the folder of the project."""

    def setUp(self):
        self.place = PLACE / self._testMethodName
        self.project = self.place / "project"
        self.project.mkdir(parents=True)

    def test_an_agent_in_the_folder_of_the_project_is_not_found(self):
        (self.project / "codex.cmd").write_text("@echo off\n", encoding="utf-8")
        nothing = {"APPDATA": str(self.place), "USERPROFILE": str(self.place)}
        path = os.pathsep.join([".", "", str(Path(os.environ["SYSTEMROOT"]) / "System32")])
        for command in ("codex.cmd", "codex", "./codex.cmd"):
            self.assertEqual(ask("find", command, folder=self.project, PATH=path, **nothing), {"custom": "", "codex": ""}, command)
        found = ask("find", "codex", folder=self.place, PATH=str(self.project), **nothing)
        self.assertEqual([Path(each) for each in found.values()], [self.project / "codex.cmd"] * 2)

    def test_the_batch_file_of_an_agent_takes_no_program_of_the_project(self):
        tools = self.place / "tools"
        tools.mkdir()
        (tools / "agent.cmd").write_text(f'@node "{ACP}" %*\n', encoding="utf-8")
        (tools / "node.cmd").write_text(f'@"{sys.executable}" -X utf8 %*\n', encoding="utf-8")
        (self.project / "node.cmd").write_text("@echo taken> mark.txt\n", encoding="utf-8")
        seen = ask("run", tools / "agent.cmd", wanted={"provider": "opencode", "steps": say("hello")}, folder=self.project, PATH=os.pathsep.join([str(tools), os.environ["PATH"]]))
        self.assertFalse((self.project / "mark.txt").exists())
        self.assertIn("ACP reply: hello", text_of(seen))


class NeverAsksTest(unittest.TestCase):
    def test_the_words_that_mean_no_question(self):
        for words in (["bypassPermissions"], ["yolo"], ["full-access"], ["x", "Full access"], ["danger-full-access"], ["unrestricted"], ["never"], ["dontAsk"], ["x", "Don't ask"]):
            self.assertTrue(ask("never", *words)["never"], words)
        for words in (["default"], ["acceptEdits", "Accept edits"], ["auto", "Auto"], ["plan"], ["build", "Build"], ["ask", "Ask before edits"]):
            self.assertFalse(ask("never", *words)["never"], words)


class CodexTest(unittest.TestCase):
    def run_codex(self, *texts, gives=None, fails="", **wanted):
        return ask("run", CODEX, wanted={"provider": "codex", "steps": say(*texts), **wanted}, FAKE_CODEX_GIVES=json.dumps(gives or {}), FAKE_CODEX_FAILS=fails)

    def test_each_mode_asks_for_its_rights(self):
        asks = "untrusted workspaceWrite user"
        for mode, free, rights, true_mode in (("default", False, asks, "default"), ("", False, asks, "default"), ("acceptEdits", False, asks, "default"), ("auto", False, "on-request workspaceWrite user", "auto"),
                                              ("plan", False, "untrusted readOnly user", "plan"), ("bypassPermissions", False, asks, "default"), ("bypassPermissions", True, "never dangerFullAccess user", "bypassPermissions")):
            with self.subTest(mode=mode, free=free):
                seen = self.run_codex("show_rights", mode=mode, canBypass=free)
                self.assertEqual(text_of(seen), "RIGHTS " + rights)
                self.assertEqual([seen["mode"], seen["told"], *told_modes(seen)], [true_mode] * 3)
                self.assertEqual(seen["modes"], ["default", "auto", "plan"])

    def test_more_rights_than_asked_stop_it(self):
        for mode, gives in (("default", {"approvalPolicy": "on-request"}), ("auto", {"approvalPolicy": "never"}), ("auto", {"approvalPolicy": {"granular": {}}}), ("plan", {"sandbox": {"type": "workspaceWrite"}}),
                            ("default", {"sandbox": {"type": "dangerFullAccess"}}), ("default", {"sandbox": None}), ("default", {"approvalsReviewer": "auto_review"})):
            with self.subTest(mode=mode, gives=gives):
                seen = self.run_codex("show_rights", mode=mode, gives=gives)
                self.assertFalse(seen["runs"])
                self.assertEqual(text_of(seen), "")
                self.assertTrue(results(seen)[0]["is_error"])
                self.assertIn("more rights", results(seen)[0]["result"])
        self.assertTrue(self.run_codex("hello", mode="auto", gives={"approvalPolicy": "untrusted", "sandbox": {"type": "readOnly"}})["runs"])

    def test_another_mode_needs_a_new_start_and_the_true_one_is_told(self):
        seen = self.run_codex("hello", mode="auto")
        self.assertEqual(seen["needs"], {"default": True, "acceptEdits": True, "auto": False, "plan": True, "bypassPermissions": True})
        changed = ask("run", CODEX, wanted={"provider": "codex", "mode": "auto", "steps": [*say("hello"), {"mode": "plan"}, *say("show_rights")]})
        self.assertEqual(told_modes(changed), ["auto", "auto"])
        self.assertIn("RIGHTS on-request", text_of(changed))

    def test_the_question_about_a_file_shows_its_changes(self):
        seen = self.run_codex("ask_edit", answer={"behavior": "deny", "interrupt": True})
        self.assertIn("+gamma", requests(seen)[0]["input"]["changes"][0]["diff"])
        self.assertIn("DECISION cancel", text_of(seen))
        self.assertIn("DECISION decline", text_of(self.run_codex("ask_edit", answer={"behavior": "deny", "interrupt": False})))
        self.assertIn("DECISION accept.", text_of(self.run_codex("ask_edit", answer={"behavior": "allow"})))

    def test_an_error_at_the_start_ends_the_turn(self):
        for method in ("initialize", "thread/start", "turn/start"):
            with self.subTest(method=method):
                self.assertEqual([(each["is_error"], each["result"]) for each in results(self.run_codex("hello", fails=method))], [(True, f"{method} does not work today")])


if __name__ == "__main__":
    unittest.main()
