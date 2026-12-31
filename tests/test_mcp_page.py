"""The page of the MCP servers: Claude Code itself adds and removes them, and a key that is typed there is written nowhere.

Build first (zig build), then in this folder: python -m unittest test_mcp_page
"""
import json
import subprocess
import unittest

from editor import command, nexteditor, remove, wait_until
from test_agent import ASKS, ENDS, OPEN, AgentTest, say
from test_given_to_agents import SAID, YES, GivenTest, use, uses
from test_providers import ACP, CODEX

OPENS, ADDS = (*say("/mcp"), "wait 60"), ('click "Add a server"', "wait 5")
DONE = 'until "isChanging":false'
KEY = "invented-Value/42"


def fill(field, text):
    return f'click "##server-{field}"', "wait 3", f"type {text}", "wait 3"


VARIABLE = ('click "Add a variable"', "wait 5", 'click "##value-name"', "wait 3", "type API_KEY", 'click "##value"', "wait 3", f"type {KEY}", "wait 3")


class ServersTest(AgentTest):
    def lines(self, folder=".claude"):
        file = self.home / folder / "mcp.jsonl"
        return [json.loads(line)["line"] for line in file.read_text(encoding="utf-8").splitlines()] if file.is_file() else []

    def servers(self, folder=".claude"):
        file = self.home / folder / "servers.json"
        return json.loads(file.read_text(encoding="utf-8")) if file.is_file() else {}

    def test_a_program_is_added_and_its_key_is_written_nowhere_else(self):
        states = self.panel(*OPENS, *ADDS, *fill("name", "forecast"), *fill("command", "python"), *fill("arguments", 'run.py "two words"'),
                            *VARIABLE, "state",
                            'click "Add"', "wait 5", DONE, "wait 60", "see Remove...:2")
        self.assertEqual((states[0]["agentServers"]["hasForm"], states[0]["agentServers"]["values"]), (True, 1))
        self.assertEqual(self.servers(), {"local": {"forecast": {"type": "stdio", "command": "python", "args": ["run.py", "two words"], "env": {"API_KEY": KEY}}}})
        self.assertEqual(self.lines(), [["add-json", "-s", "local", "--", "forecast", "-"]])
        self.assertEqual((states[-1]["agentServers"]["hasForm"], states[-1]["agentServers"]["waits"], states[-1]["agentServers"]["problem"]), (False, False, ""))
        self.assertNotIn(KEY, json.dumps(states))
        for file in self.store.rglob("*"):
            if file.is_file():
                self.assertNotIn(KEY.encode(), file.read_bytes(), file)

    def test_what_claude_code_refuses_is_said_without_the_key(self):
        last = self.panel(*OPENS, *ADDS, *fill("name", "refused"), *fill("command", "python"), *VARIABLE, 'click "Add"', "wait 5", DONE)[-1]["agentServers"]
        self.assertIn("(hidden)", last["problem"])
        self.assertNotIn(KEY, last["problem"])
        self.assertTrue(last["hasForm"])

    def test_an_address_for_all_projects(self):
        self.panel(*OPENS, *ADDS, 'click "An address"', "wait 5", *fill("name", "web"), *fill("address", "https://example.com/mcp"), 'click "Who gets it"', "wait 5", 'click "All my projects"', "wait 5",
                   'click "Add"', "wait 5", DONE)
        self.assertEqual(self.servers(), {"user": {"web": {"type": "http", "url": "https://example.com/mcp", "headers": {}}}})

    def test_a_remove_asks_and_an_open_conversation_starts_again(self):
        (self.home / ".claude/servers.json").write_text(json.dumps({"user": {"forecast": {"command": "python"}}}), encoding="utf-8")
        asks, removed, last = self.panel(*say("say hi"), ENDS, *OPENS, 'click "Remove...:2"', "wait 5", "state", 'click "Remove"', "wait 5", DONE, "state", 'click "Start this one again"', "wait 60")
        self.assertEqual((asks["agentServers"]["asks"], self.servers()), ("forecast", {"user": {}}))
        self.assertEqual((removed["agentServers"]["waits"], last["agentServers"]["waits"]), (True, False))
        self.assertEqual(self.lines(), [["remove", "-s", "user", "--", "forecast"]])

    def test_the_form_is_gone_when_the_page_is_left(self):
        last = self.panel(*OPENS, *ADDS, *fill("name", "forecast"), "key escape", "wait 3", "key escape", "wait 5", *OPENS)[-1]
        self.assertFalse(last["agentServers"]["hasForm"])

    def test_a_server_goes_to_the_account_of_the_conversation(self):
        self.two_accounts()
        self.settle({**self.stored(), "account": self.path(".claude-accounts/studio")})
        self.panel(*OPENS, *ADDS, *fill("name", "forecast"), *fill("command", "python"), 'click "Add"', "wait 5", DONE)
        self.assertEqual((self.servers(), list(self.servers(".claude-accounts/studio")["local"])), ({}, ["forecast"]))

    def test_an_agent_is_kept_out_while_the_form_is_open(self):
        steps = [part for step in ("wait 20", *OPEN, *OPENS, *ADDS, *VARIABLE, "wait 1000000") for part in ("--step", step)]
        editor = self.start(*self.options()[:4], *steps)

        def is_refused():  # a picture, because input of an agent would meet the steps
            try:
                editor.call("screenshot", width=64)
            except nexteditor.EditorError as wrong:
                return "fills in the form of an MCP server" in str(wrong)
            return False
        wait_until(is_refused, 60, "an agent could look at the window while the form was open")
        with self.assertRaisesRegex(nexteditor.EditorError, "fills in the form of an MCP server"):
            editor.window_input(steps=["wait 1"])

    def test_a_window_breaks_while_a_value_is_typed(self):
        """Once in its field, and once when the field was left and only the form has it."""
        crashes = self.store / "reports/crashes"
        for left in ((), ('click "##server-name"', "wait 5")):
            with self.subTest(left=left):
                line = command("wait 20", *OPEN, *OPENS, *ADDS, *VARIABLE, *left, "state", "break memory", folder=self.folder, extra=self.options())
                done = subprocess.run(line, capture_output=True, encoding="utf-8", timeout=120, check=False)
                self.assertNotEqual(done.returncode, 0)
                self.assertIn('"values":1', done.stdout)
                wait_until(lambda: any(crashes.glob("*/editor.log")), 60, "the report never came")
                folder, = crashes.iterdir()
                self.assertEqual((folder / "crash.dmp").read_bytes()[:4], b"MDMP")
                for file in self.store.rglob("*"):
                    if file.is_file():
                        self.assertFalse([name for name in ("utf-8", "utf-16-le") if KEY.encode(name) in file.read_bytes()], file)
                remove(self.store / "reports")


class GivenPageTest(GivenTest):
    """The part of the page for an agent of another maker: the person turns on a server of Claude Code for it."""
    READ, TURNS_ON, TURNS_OFF = 'until "isReading":false,"problem":""', ('click "Turn on"', "wait 10"), ('click "Turn off"', "wait 10")
    BACK = "key escape", "wait 5"

    def setUp(self):
        super().setUp()
        self.config.unlink()
        self.config = self.home / ".claude/.claude.json"  # an account with a folder has it inside
        self.config.parent.mkdir(exist_ok=True)
        self.define()
        self.settle({"trusted": [self.folder.as_posix()]})

    def page(self, *steps):
        return self.talk(*say("/mcp"), "wait 5", self.READ, "wait 5", *steps)

    def line(self, state):
        """The one server that the page shows, as its state and why it does not work."""
        each, = state["agentServers"]["given"]["lines"]
        return each["state"], each["problem"] or each["lacks"]

    def test_one_is_turned_on_and_the_next_message_uses_it(self):
        off, on, state = self.page("state", *self.TURNS_ON, "state", *self.BACK, *say(uses(use(1))), ASKS, YES, SAID, ENDS)
        self.assertEqual((self.line(off), self.line(on)), (("off", ""), ("on", "")))
        self.assertEqual(self.stored()["given"], [self.given()])
        self.assertFalse(on["agentServers"]["waits"], "nothing was said yet, so there is nothing to start again")
        self.assertEqual((self.ran(), self.said(state)[0][0]), ([1], False))

    def test_one_of_the_project_is_on_only_in_its_folder(self):
        definition = self.config.read_text(encoding="utf-8")
        self.config.unlink()
        self.write(".mcp.json", definition)
        state = self.page(*self.TURNS_ON, *self.BACK, *say(uses(use(1))), ASKS, YES, SAID, ENDS)[-1]
        self.assertEqual((self.ran(), self.said(state)[0][0]), ([1], False))
        given, = self.stored()["given"]
        self.assertEqual((given["scope"], given["folder"].lower()), ("project", self.folder.as_posix().lower()))

    def test_one_that_is_turned_off_is_not_used(self):
        self.give()
        on, off, state = self.page("state", *self.TURNS_OFF, "state", *self.BACK, *say(uses(use(1))), SAID, ENDS)
        self.assertEqual((self.line(on)[0], self.line(off)[0], self.stored()["given"]), ("on", "off", []))
        self.assertEqual((self.said(state), self.ran()), ([[True, "no such server"]], []))

    def test_one_that_changed_is_on_again_after_the_person_looked_at_it(self):
        self.give()
        self.define("--more")
        changed, on = self.page("state", 'click "Turn on again"', "wait 10")
        self.assertEqual((self.line(changed)[0], self.line(on)[0]), ("changed", "on"))
        self.assertEqual(self.stored()["given"], [self.given()])

    def test_one_that_cannot_run_says_why_and_stays_off(self):
        self.config.write_text(json.dumps({"mcpServers": {"things": {"type": "sse", "url": "https://example.com/sse"}}}), encoding="utf-8")
        state = self.page(*self.TURNS_ON)[-1]
        self.assertEqual(self.line(state), ("cannot", "Servers of the type sse work only in Claude Code"))
        self.assertEqual(self.stored().get("given", []), [])

    def test_one_whose_program_is_missing_says_so(self):
        self.config.write_text(json.dumps({"mcpServers": {"things": {"command": "no-such-program-here"}}}), encoding="utf-8")
        state, why = self.line(self.page()[-1])
        self.assertEqual(state, "off")
        self.assertEqual(why, "Its program was not found")

    def test_an_agent_that_runs_gets_it_after_a_new_start_of_the_person(self):
        waits, before, state = self.talk(*say("hello"), ENDS, *say("/mcp"), "wait 5", self.READ, "wait 5", *self.TURNS_ON, "state", *self.BACK, *say(uses(use(1))), SAID, ENDS, "state",
                                         *say("/mcp"), "wait 5", self.READ, "wait 5", *self.TURNS_OFF, *self.TURNS_ON, 'click "Start this one again"', "wait 10", *self.BACK, *say(uses(use(2))), ASKS, YES, 'until "GIVEN [[false', ENDS)
        self.assertEqual((self.line(waits)[0], waits["agentServers"]["waits"]), ("waits", True))
        self.assertEqual(self.said(before), [[True, "no such server"]], "the agent was started again by itself, which costs tokens")
        self.assertEqual((self.said(state)[0][0], self.ran()), (False, [2]))

    def test_an_agent_cannot_turn_one_on(self):
        steps = [part for step in (*OPEN, *say("/mcp"), "wait 5", self.READ, "wait 1000000") for part in ("--step", step)]
        editor = self.start(*self.options(), *steps, remembers=False)

        def why():
            try:
                editor.window_input(steps=['click "Turn on"'])
            except nexteditor.EditorError as refused:
                return "only the person uses" in str(refused)  # before the page is there, no item has the name
            return self.fail("an agent clicked on the page")
        wait_until(why, 60, "the page never came")
        self.assertEqual(self.stored().get("given", []), [])

    def test_one_that_claude_code_forgot_can_be_turned_off(self):
        self.give()
        self.config.write_text("{}", encoding="utf-8")
        state = self.page(*self.TURNS_OFF)[-1]
        self.assertEqual((state["agentServers"]["given"]["lines"], self.stored()["given"]), ([], []))

    def test_a_file_that_is_not_json_is_told_once(self):
        self.give()
        self.config.write_text("{", encoding="utf-8")
        state = self.page(*self.TURNS_OFF)[-1]
        self.assertEqual([(each["state"], each["problem"]) for each in state["agentServers"]["given"]["lines"]], [("problem", ".claude.json is not JSON")])
        self.assertEqual(self.stored()["given"], [])

    def test_the_server_of_the_editor_is_not_shown_for_codex_which_does_not_get_it(self):
        for name, shown in (("OpenCode", ["nexteditor: idle"]), ("Codex", [])):
            with self.subTest(name=name):
                state = self.play(*OPEN, *say("/mcp"), "wait 5", self.READ, "wait 5", "state", extra=AgentTest.options(self, "--codex", str(CODEX), "--acp", str(ACP), "--set", f"agent.provider={name}"))[-1]
                self.assertEqual((state["agentServers"]["servers"], self.line(state)[0]), (shown, "off"))


if __name__ == "__main__":
    unittest.main()
