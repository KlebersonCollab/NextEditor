"""Checks the table of models: which model an agent begins with, and what the page Spending says of it. Build first (zig build),
then in this folder: python -m unittest test_model_table
"""
from datetime import UTC, datetime, timedelta
import json
from multiprocessing.connection import Listener
import os
import re
import subprocess
from threading import Event, Thread, Timer
from time import monotonic

from test_agent import ENDS
from test_thrift import AgentTokensTest

CALL = "toolu_1"


class TableTest(AgentTokensTest):
    """Base with the counts of the table, a conversation that starts agents, and the hook of the editor."""
    def setUp(self):
        super().setUp()
        self.counts = self.store / "model-table.jsonl"
        self.conversation = self.home / "talk.jsonl"
        self.answered("claude-opus-5-6")

    def answered(self, model, agent=None, call=CALL):
        """Writes the last answer of the conversation, or of an agent of it, with this call, after one of another model."""
        file = self.conversation.with_suffix("") / f"subagents/agent-{agent}.jsonl" if agent else self.conversation
        file.parent.mkdir(parents=True, exist_ok=True)
        lines = [{"type": "assistant", "message": {"role": "assistant", "model": each, "content": [{"type": "tool_use", "id": call}] if each == model else []}} for each in ("claude-haiku-4-5", model)]
        file.write_text("\n".join(json.dumps(line) for line in (*lines, {"type": "user", "message": {"content": '"assistant"'}})) + "\n", encoding="utf-8")

    def hook(self):
        """The hook as the editor gives it to Claude Code, or None."""
        settings = json.loads(self.talk("settings", ENDS)[-1]["agentLast"])
        found = settings["hooks"].get("PreToolUse")
        if not found:
            return None
        self.assertEqual((len(found), found[0]["matcher"], len(found[0]["hooks"])), (1, "Agent|SendMessage", 1))
        self.assertEqual(settings["hooks"]["SubagentStop"], [{"hooks": found[0]["hooks"]}])
        return found[0]["hooks"][0]

    def ask(self, hook, variables=None, **asked):
        """What the hook answers to Claude Code, and the lines that it counts."""
        told = {"cwd": str(self.folder), "transcript_path": str(self.conversation), "hook_event_name": "PreToolUse", **asked}
        before = self.counted()
        variables = {name: value for name, value in os.environ.items() if name != "CLAUDE_CODE_SUBAGENT_MODEL"} | {"CLAUDE_CONFIG_DIR": str(self.home / ".claude"), "NEXTHOST": "none", **(variables or {})}
        done = subprocess.run([hook["command"], *hook["args"]], input=json.dumps(told), capture_output=True, encoding="utf-8", timeout=30, env=variables)
        self.assertEqual((done.returncode, done.stderr), (0, ""))
        return json.loads(done.stdout)["hookSpecificOutput"] if done.stdout else None, self.counted()[len(before):]

    def start(self, hook, description="Find the callers of draw", variables=None, asked=None, **task):
        """What the hook answers to the start of an agent, and the line that it counts."""
        given = {"description": description, "prompt": "Look at the secret place.", "subagent_type": "general-purpose", **task}
        answer, new = self.ask(hook, variables, **{"tool_name": "Agent", "tool_use_id": CALL, "tool_input": given, **(asked or {})})
        if answer:
            self.assertEqual(answer, {"hookEventName": "PreToolUse", "updatedInput": given | {"model": answer["updatedInput"]["model"]}})
        return answer and answer["updatedInput"]["model"], new[0] if new else None

    def counted(self):
        return [json.loads(line) for line in self.counts.read_text(encoding="utf-8").splitlines()] if self.counts.exists() else []

    def ago(self, days):
        return (datetime.now(UTC) - timedelta(days=days)).strftime("%Y-%m-%dT%H:%M:%SZ")

    def keep(self, name, call, model, days=1):
        """An agent of this project that read 100 thousand tokens and wrote 1 thousand."""
        file = self.home / ".claude/projects" / re.sub("[^A-Za-z0-9]", "-", str(self.folder)) / f"one/subagents/agent-{name}.jsonl"
        file.parent.mkdir(parents=True, exist_ok=True)
        usage = {"input_tokens": 0, "cache_read_input_tokens": 50000, "cache_creation_input_tokens": 40000, "output_tokens": 1000}
        message = {"id": f"m{name}", "model": model, "role": "assistant", "content": [], "usage": usage}
        file.write_text(json.dumps({"type": "assistant", "timestamp": self.ago(days), "message": message}) + "\n", encoding="utf-8")
        file.with_suffix(".meta.json").write_text(json.dumps({"toolUseId": call}), encoding="utf-8")


class ModelTableTest(TableTest):
    def test_it_only_counts_from_the_start_and_keeps_no_word_of_the_task(self):
        model, line = self.start(self.hook())
        self.assertIsNone(model)
        self.assertRegex(line.pop("time"), r"^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ$")
        self.assertEqual(line, {"call": CALL, "kind": "search", "from": "opus", "to": "haiku", "changed": False})

    def test_off_gives_no_hook(self):
        self.choose(model_table="Off")
        self.assertIsNone(self.hook())

    def test_on_gives_the_model_of_the_table_which_the_person_can_change(self):
        self.choose(model_table="On", model_docs="Haiku", model_mechanical="As it is")
        hook = self.hook()
        for description, model in {"r3: Find the callers of draw": "haiku", "Write tests for the parser": "sonnet", "Corrigir os testes": "sonnet", "Update the changelog": "haiku", "Rename Foo to Bar": None}.items():
            with self.subTest(description):
                given, line = self.start(hook, description)
                self.assertEqual((given, line["changed"]), (model, model is not None))

    def test_what_is_hard_or_in_doubt_keeps_its_model(self):
        self.choose(model_table="On")
        hook = self.hook()
        for description in ("Review the tests", "Find and fix the bug", "Fix the login and add tests", "Implement the test runner", "Find the cause of the crash", "Paint the castle", ""):
            with self.subTest(description):
                given, line = self.start(hook, description)
                self.assertEqual((given, line["kind"], "to" in line), (None, "rest", False))
        self.assertEqual(self.start(hook, prompt="Find the place. Then fix it.")[0], None)
        self.assertEqual(self.start(hook, prompt="Find the place. Do not edit or fix it.")[0], "haiku")

    def test_named_model_and_type_with_a_model_stay(self):
        self.choose(model_table="On")
        hook = self.hook()
        agents = self.folder / ".claude/agents/team"
        agents.mkdir(parents=True)
        (agents / "a.md").write_text("---\nname: painter\nmodel: opus\n---\nmodel: inherit\n", encoding="utf-8")
        (agents / "b.md").write_text('---\nname: "reader"\ndescription: Reads\n---\nYou read.\n', encoding="utf-8")
        for task, kind in (({"model": "opus"}, "named"), ({"subagent_type": "painter"}, "fixed"), ({"subagent_type": "maker:helper"}, "fixed"), ({"subagent_type": "fork"}, "fixed"), ({"variables": {"CLAUDE_CODE_SUBAGENT_MODEL": "opus"}}, "fixed")):
            with self.subTest(task):
                given, line = self.start(hook, **task)
                self.assertEqual((given, line["kind"]), (None, kind))
        self.assertEqual(self.start(hook, subagent_type="reader")[0], "haiku")
        self.assertEqual(self.start(hook, "The callers of draw", subagent_type="Explore")[0], "haiku")

    def test_it_never_goes_up_and_an_agent_of_an_agent_is_beside_its_own_model(self):
        self.choose(model_table="On")
        hook = self.hook()
        self.answered("claude-haiku-5-5", agent="a1")
        self.assertEqual(self.start(hook, asked={"agent_id": "a1"})[0], None)
        self.answered("claude-sonnet-5-6")
        self.assertEqual([self.start(hook, each)[0] for each in ("Find the callers", "Write the tests")], ["haiku", None])
        self.answered("maker/other-1")
        self.conversation.write_text(self.conversation.read_text(encoding="utf-8").replace("claude-haiku-4-5", "maker/other-1"), encoding="utf-8")
        self.assertEqual(self.start(hook)[0], None)

    def test_answer_with_the_call_can_come_a_moment_later(self):
        self.choose(model_table="On")
        hook = self.hook()
        self.answered("claude-opus-5-6", call="toolu_0")
        Timer(0.2, self.answered, ["claude-haiku-5-5"]).start()
        self.assertEqual(self.start(hook)[1]["from"], "haiku")
        self.answered("claude-opus-5-6", call="toolu_0")
        self.assertEqual(self.start(hook)[1]["from"], "opus")  # it never came

    def test_agent_starts_as_it_was_asked_when_the_hook_fails(self):
        self.choose(model_table="On")
        hook = self.hook()
        self.assertEqual(self.start(hook, asked={"tool_input": None}), (None, None))
        self.assertEqual(self.start(hook, asked={"transcript_path": str(self.home / "none.jsonl")})[0], None)
        self.counts.unlink()
        self.counts.mkdir()  # nothing can be counted
        done = subprocess.run([hook["command"], *hook["args"]], input="{broken", capture_output=True, encoding="utf-8", timeout=30)
        self.assertEqual((done.returncode, done.stdout, done.stderr), (0, "", ""))

    def test_page_says_what_the_table_would_have_saved_and_what_it_saved(self):
        chosen = {"a": ("search", "haiku", False, "claude-opus-5-6"), "b": ("search", "haiku", True, "claude-haiku-5-5"), "c": ("rest", None, False, "claude-opus-5-6"), "d": ("tests", "sonnet", False, "claude-opus-5-6")}
        lines = []
        for name, (kind, to, changed, model) in chosen.items():
            self.keep(name, f"toolu_{name}", model)
            lines.append({"time": self.ago(1), "call": f"toolu_{name}", "kind": kind, "from": "opus", **({"to": to} if to else {}), "changed": changed})
        self.keep("e", "toolu_not_counted", "claude-opus-5-6")
        self.store.mkdir(exist_ok=True)
        self.counts.write_text("{broken\n" + "\n".join(json.dumps(line) for line in lines) + "\n", encoding="utf-8")
        opens = ("run agent.focus", "wait 5", 'click "More"', "wait 5", 'click "Spending"', 'until "agentSpending":{', "wait 5", "state")
        now = self.play(*opens, extra=self.options())[-1]["agentSpending"]["project"]["now"]
        opus = 40000 * 1.25 + 50000 * 0.05 + 1000 * 5
        haiku = (40000 * 1.25 + 50000 * 0.1 + 1000 * 5) * 0.1 / 4
        self.assertEqual(now["looked"], 4)
        table = {line["kind"]: line for line in now["table"]}
        self.assertEqual({kind: (line["model"], line["agents"], line["changed"]) for kind, line in table.items()}, {"search": ("Haiku 5.5", 2, 1), "tests": ("Sonnet 5.6", 1, 0)})
        self.assertAlmostEqual(table["search"]["saved"], opus - haiku)
        self.assertAlmostEqual(table["search"]["saves"], opus - haiku)
        self.assertAlmostEqual(table["tests"]["saves"], opus / 2)


class FailedTwiceTest(TableTest):
    """Work of agents that fails. The files are as Claude Code 2.1.358 writes them, and so is what its hooks get."""
    ORDER = "Cover the hidden garden."
    ERROR = "Exit code 1\nAssertionError: the gate is shut"

    def setUp(self):
        super().setUp()
        self.agents = self.conversation.with_suffix("") / "subagents"
        self.agents.mkdir(parents=True)

    def works(self, name, *steps, description="Write tests for the parser", model="claude-sonnet-5-6", type="general-purpose", order=ORDER):
        """Writes the file of an agent. A step is its last words, or a command with what came back, or the file that it changed."""
        lines = [{"type": "user", "message": {"role": "user", "content": order}}]
        for number, step in enumerate(steps):
            if isinstance(step, str):
                lines.append({"type": "assistant", "message": {"role": "assistant", "model": model, "content": [{"type": "text", "text": step}]}})
                continue
            [tool, given, result] = step
            if tool == "message":
                lines.append({"type": "user", "message": {"role": "user", "content": given}})
                continue
            lines.append({"type": "assistant", "message": {"role": "assistant", "model": model, "content": [{"type": "tool_use", "id": f"t{number}", "name": tool, "input": given}]}})
            lines.append({"type": "user", "message": {"role": "user", "content": [{"type": "tool_result", "tool_use_id": f"t{number}", "content": result, "is_error": result != "ok"}]}})
        (self.agents / f"agent-{name}.jsonl").write_text("\n".join(json.dumps(line) for line in lines) + "\n", encoding="utf-8")
        (self.agents / f"agent-{name}.meta.json").write_text(json.dumps({"agentType": type, "description": description, "toolUseId": f"toolu_{name}"}), encoding="utf-8")

    def ends(self, hook, name, words=""):
        """The agent ends its turn. How it was counted."""
        answer, [line] = self.ask(hook, hook_event_name="SubagentStop", agent_id=name, agent_transcript_path=str(self.agents / f"agent-{name}.jsonl"), last_assistant_message=words)
        self.assertIsNone(answer)
        self.assertEqual((set(line), line["call"]), ({"time", "call", "ended"}, f"toolu_{name}"))
        return line["ended"]

    def check(self, result=ERROR, command="python -m unittest parser"):
        return "Bash", {"command": command}, result

    def fails(self, hook, name, **more):
        self.works(name, ("Edit", {"file_path": "src/gate.py"}, "ok"), self.check(), "It is as far as I came.", **more)
        self.assertEqual(self.ends(hook, name), "failed")

    def begins(self, hook, name="new", description="r7: Write tests for the parser", **task):
        """An agent with this task starts. The changed parts of the call, the sentence for the conversation, and the last line counted."""
        given = {"description": description, "prompt": "Go on with it.", "subagent_type": "general-purpose", **task}
        self.answered(self.model, call=f"toolu_{name}")
        answer, lines = self.ask(hook, tool_name="Agent", tool_use_id=f"toolu_{name}", tool_input=given)
        changed = (answer or {}).get("updatedInput", {})
        self.assertEqual({part: value for part, value in changed.items() if part not in ("model", "prompt")}, {part: value for part, value in given.items() if part not in ("model", "prompt")} if changed else {})
        return {part: value for part, value in changed.items() if value != given.get(part)}, (answer or {}).get("additionalContext"), lines[-1]

    def says(self, hook, name, message):
        return self.ask(hook, tool_name="SendMessage", tool_use_id="toolu_m", tool_input={"to": name, "message": message, "summary": "More"})

    model = "claude-opus-5-6"

    def test_a_turn_failed_when_its_last_check_did_or_the_agent_says_so(self):
        hook = self.hook()
        turns = {
            "failed check": ([self.check()], "failed"),
            "repaired": ([self.check(), self.check("ok")], "done"),
            "only looked for tests": ([self.check(command="grep -rn test src")], "done"),
            "refused, so it did not run": ([self.check("Permission to use Bash was denied")], "done"),
            "a new turn": ([self.check(), ("message", "Leave it.", None)], "done"),
            "gave up": (["I could not fix it."], "failed"),
            "gave up in Portuguese": (["Não consegui corrigir."], "failed"),
            "handed over because it is long": (["Not finished, the state is in the file."], "done"),
        }
        for number, (why, (steps, ended)) in enumerate(turns.items()):
            with self.subTest(why):
                self.works(f"a{number}", *steps, *(["All is said."] if len(steps) > 1 or not isinstance(steps[0], str) else []))
                self.assertEqual(self.ends(hook, f"a{number}"), ended)
        self.works("b", "ok")
        self.assertEqual(self.ends(hook, "b", "The tests still fail."), "failed")

    def test_after_two_failures_a_stronger_model_begins_with_the_brief_and_the_error(self):
        self.choose(model_table="On")
        hook = self.hook()
        self.fails(hook, "one")
        changed, _, line = self.begins(hook, "two")
        self.assertEqual((changed, line["of"], "up" in line), ({"model": "sonnet"}, "toolu_one", False))
        self.fails(hook, "two", description="r7: Write tests for the parser")
        changed, told, line = self.begins(hook, "three")
        self.assertEqual((changed["model"], told), ("opus", None))
        self.assertTrue(changed["prompt"].startswith("Go on with it.\n\n"))
        for part in ("Sonnet had this task and it failed 2 times", self.ORDER, "src/gate.py", "python -m unittest parser\n" + self.ERROR, "It is as far as I came."):
            self.assertIn(part, changed["prompt"])
        line.pop("time")
        self.assertEqual(line, {"call": "toolu_three", "kind": "tests", "from": "opus", "changed": False, "of": "toolu_one", "up": "opus", "raised": True})
        kept = self.counts.read_text(encoding="utf-8")
        for word in ("garden", "gate", "parser", "Go on"):
            self.assertNotIn(word, kept)

    def test_other_work_begins_as_before(self):
        self.choose(model_table="On")
        hook = self.hook()
        self.fails(hook, "one")
        self.fails(hook, "two")
        changed, _, line = self.begins(hook, description="Write tests for the printer")
        self.assertEqual((changed, "of" in line), ({"model": "sonnet"}, False))

    def test_the_brief_has_a_limit(self):
        self.choose(model_table="On")
        hook = self.hook()
        for name in ("one", "two"):
            self.works(name, *(("Write", {"file_path": f"src/part{number}.py"}, "ok") for number in range(60)), self.check("Exit code 1\n" + "wrong " * 9000), "said " * 9000, order="order " * 9000)
            self.ends(hook, name)
        brief = self.begins(hook)[0]["prompt"]
        self.assertLess(len(brief), 7500)
        self.assertIn("src/part59.py", brief)
        self.assertNotIn("src/part39.py", brief)

    def test_one_step_up_and_never_over_opus(self):
        self.choose(model_table="On")
        hook = self.hook()
        self.model = "claude-fable-5-2"
        steps = {("Find the callers", "claude-haiku-5-5"): "sonnet", ("Update the changelog", "claude-haiku-5-5"): "opus", ("Write the tests", "claude-sonnet-5-6"): "opus", ("Paint the castle", "claude-sonnet-5-6"): "opus",
                 ("Paint the tower", "claude-opus-5-6"): None, ("Write the last tests", "claude-opus-5-6"): None, ("Paint the wall", "claude-fable-5-2"): None}
        for number, ((description, model), up) in enumerate(steps.items()):
            with self.subTest(description):
                for name in ("a", "b"):
                    self.fails(hook, f"{name}{number}", description=description, model=model)
                changed, _, line = self.begins(hook, f"c{number}", description)
                self.assertEqual((changed.get("model"), line.get("up"), line["changed"]), (up, up, False))

    def test_what_fails_with_the_stronger_one_too_is_for_the_person(self):
        self.choose(model_table="On")
        hook = self.hook()
        self.fails(hook, "one")
        self.fails(hook, "two")
        self.assertEqual(self.begins(hook, "three")[0]["model"], "opus")
        self.fails(hook, "three", model="claude-opus-5-6")
        changed, told, _ = self.begins(hook, "four")
        self.assertEqual((changed, told), ({}, None), "it does not go down again")
        self.model = "claude-sonnet-5-6"
        self.assertEqual(self.begins(hook, "four")[0], {"model": "opus"}, "nor to the model of the conversation")
        self.fails(hook, "four", model="claude-opus-5-6")
        changed, told, line = self.begins(hook, "five")
        self.assertEqual((changed, "tell the person" in told, line["told"], "up" in line), ({"model": "opus"}, True, True, False))
        self.fails(hook, "five", model="claude-opus-5-6")
        self.assertIsNone(self.begins(hook, "six")[1], "it was said once")

    def test_a_message_to_an_agent_that_failed_twice_is_held_once(self):
        self.choose(model_table="On")
        hook = self.hook()
        self.works("one", self.check("ok"), "All is well.")
        self.assertEqual(self.ends(hook, "one"), "done")
        self.assertEqual(self.says(hook, "one", "Thank you. Now the printer."), (None, []))
        answer, [back] = self.says(hook, "one", "It is still broken.")
        self.assertEqual((answer, back["call"], back["back"]), (None, "toolu_one", True))
        self.assertEqual(self.says(hook, "one", "The error is in the gate.")[1], [], "it works on that now")
        self.fails(hook, "one")
        answer, [line] = self.says(hook, "one", "It fails still.")
        self.assertEqual((answer["permissionDecision"], line["told"], line["up"]), ("deny", True, "opus"))
        self.assertIn('"Write tests for the parser", and without a model: it gets Opus', answer["permissionDecisionReason"])
        self.assertEqual(self.says(hook, "one", "It fails still."), (None, []))
        self.assertEqual(self.says(hook, "someone", "It fails still."), (None, []))
        self.assertEqual(self.begins(hook)[0]["model"], "opus")

    def test_only_count_changes_nothing(self):
        hook = self.hook()
        self.fails(hook, "one")
        self.fails(hook, "two")
        answer, [line] = self.says(hook, "two", "Go on.")
        self.assertEqual((answer, line["up"]), (None, "opus"))
        changed, told, line = self.begins(hook)
        self.assertEqual((changed, told, line["up"], line["changed"], "raised" in line, "to" in line), ({}, None, "opus", False, False, False))

    def test_a_model_that_was_chosen_stays(self):
        self.choose(model_table="On")
        hook = self.hook()
        (self.folder / ".claude/agents").mkdir(parents=True)
        (self.folder / ".claude/agents/a.md").write_text("---\nname: painter\nmodel: sonnet\n---\n", encoding="utf-8")
        self.fails(hook, "one", type="painter")
        self.fails(hook, "two", type="painter")
        self.assertIsNone(self.says(hook, "two", "Go on.")[0])
        self.assertEqual(self.begins(hook, subagent_type="painter")[0], {})
        self.assertEqual(self.begins(hook, model="sonnet")[0], {})
        changed, _, line = self.begins(hook, model="opus")
        self.assertEqual((list(changed), line["raised"], line["work"]), (["prompt"], True, "tests"), "the stronger one that was named gets the brief")


class FakeHost:
    """A host with one operation, judge: it writes down what it is asked and answers after `seconds`, or never when there is no answer."""
    def __init__(self, test, answer, seconds=0):
        self.name = f"next-model-{os.getpid()}-{id(self)}"
        self.asked, self.answer, self.seconds = [], answer, seconds
        self.listener = Listener(f"\\\\.\\pipe\\NextHost-{self.name}", "AF_PIPE")
        self.ends = Event()
        Thread(target=self._listen, daemon=True).start()
        test.addCleanup(self.ends.set)

    def _listen(self):
        while not self.ends.is_set():
            try:
                with self.listener.accept() as line:
                    self.asked.append(json.loads(line.recv_bytes()))
                    self.ends.wait(self.seconds)
                    line.send_bytes(json.dumps({"result": {"answers": [self.answer]}}).encode() + b"\n")
            except OSError:  # who asked did not wait for it
                continue


class InDoubtTest(TableTest):
    """A task whose title fits a line of the table only in a part. The host is a stand-in, so nothing is asked of Jev."""
    TITLE = "Write tests and look at the list"
    ONLY = "Only tests: to write, run or repair them"

    def starts(self, host, title=TITLE, **task):
        return self.start(self.asks, title, {"NEXTHOST": host.name}, **task)

    def test_nothing_is_asked_until_the_person_turns_it_on(self):
        host = FakeHost(self, {"answer": self.ONLY, "confidence": 0.95})
        for values in ({"model_table": "On"}, {"model_judge": True}):
            with self.subTest(values):
                self.choose(**values)
                self.asks = self.hook()
                self.assertEqual("judge=on" in self.asks["args"], "model_judge" in values)
                model, line = self.starts(host)
                self.assertEqual((model, line["kind"], line["doubt"], "decided" in line), (None, "rest", "tests", False))
        self.assertEqual(host.asked, [])

    def test_only_the_title_is_sent_and_a_sure_answer_counts(self):
        self.choose(model_table="On", model_judge=True)
        self.asks = self.hook()
        host = FakeHost(self, {"answer": self.ONLY, "confidence": 0.95})
        model, line = self.starts(host, "r3: " + self.TITLE)
        self.assertEqual((model, line["kind"], line["to"], line["decided"]), ("sonnet", "tests", "sonnet", "only"))
        [asked] = host.asked
        self.assertEqual((asked["method"], asked["parameters"]), ("judge", {"questions": ["Which of these is all of the work of this task?"], "about": self.TITLE, "options": [self.ONLY, "Something larger or harder than that"]}))
        self.assertNotIn("secret", json.dumps(asked))
        for title, task in (("Write tests", {}), ("Paint the castle", {}), ("Review the tests and look", {}), (self.TITLE, {"model": "opus"})):
            self.starts(host, title, **task)
        self.assertEqual(len(host.asked), 1, "only what is in doubt")

    def test_a_no_and_an_unsure_answer_keep_the_model(self):
        self.choose(model_table="On", model_judge=True)
        self.asks = self.hook()
        for answer in ({"answer": "Something larger or harder than that", "confidence": 0.95}, {"answer": self.ONLY, "confidence": 0.6}):
            with self.subTest(answer):
                host = FakeHost(self, answer)
                model, line = self.starts(host)
                self.assertEqual((model, line["kind"], "to" in line, len(host.asked)), (None, "rest", False, 1))

    def test_without_an_answer_in_a_second_nothing_is_asked_for_an_hour(self):
        self.choose(model_table="On", model_judge=True)
        self.asks = self.hook()
        self.assertEqual(self.start(self.asks, self.TITLE)[0], None, "there is no host")
        host = FakeHost(self, {"answer": self.ONLY, "confidence": 0.95}, seconds=20)
        begun = monotonic()
        model, line = self.starts(host)
        self.assertLess(monotonic() - begun, 2.5)  # the editor gives the hook 3 s
        self.assertEqual((model, line["decided"]), (None, "nothing"))
        host = FakeHost(self, {"answer": self.ONLY, "confidence": 0.95})
        self.assertEqual((self.starts(host)[0], host.asked), (None, []))
        self.counts.write_text(json.dumps(line | {"time": self.ago(0.05)}) + "\n", encoding="utf-8")
        self.assertEqual(self.starts(host)[0], "sonnet")


class WorkPageTest(TableTest):
    """What the page Spending says of the work of agents that the hook counted."""
    OPUS, SONNET = 57500, 28750  # what each agent cost, in tokens of new input of Opus

    def works(self, name, kind, model, *ends, days=1, **start):
        """An agent of the page and its lines in the counts, with how each turn of it ended."""
        self.keep(name, f"toolu_{name}", model, days)
        lines = [{"kind": kind, "from": "opus", "changed": False, **start}, *({"back": True} if end == "back" else {"ended": end} for end in ends)]
        self.store.mkdir(exist_ok=True)
        with self.counts.open("a", encoding="utf-8") as file:
            file.writelines(json.dumps({"time": self.ago(days), "call": f"toolu_{name}"} | line) + "\n" for line in lines)

    def page(self, *steps):
        opens = ("run agent.focus", "wait 5", 'click "More"', "wait 5", 'click "Spending"', 'until "agentSpending":{', "wait 5")
        return self.play(*opens, *steps, "state", extra=self.options())[-1]["agentSpending"]["project"]

    def dollars(self, tokens):
        return tokens * 4 / 1e6

    def test_accepted_and_returned_work_is_counted_with_what_it_cost(self):
        self.works("a", "tests", "claude-sonnet-5-6", "done")
        self.works("b", "tests", "claude-sonnet-5-6", "done", "back", "done")
        self.works("c", "tests", "claude-sonnet-5-6", "failed")
        self.works("d", "tests", "claude-opus-5-6", "failed", of="toolu_c")
        self.works("e", "tests", "claude-opus-5-6", "done", of="toolu_c", up="opus", raised=True)
        self.works("f", "named", "claude-opus-5-6", "done", work="search")
        self.works("g", "rest", "claude-opus-5-6")  # it works still
        self.works("h", "tests", "claude-sonnet-5-6", "failed", days=9)
        page = self.page()
        work = {(each["kind"], each["model"]): each for each in page["now"]["work"]}
        self.assertEqual(set(work), {("tests", "Sonnet 5.6"), ("search", "Opus 5.6")})
        tests = work["tests", "Sonnet 5.6"]
        self.assertEqual([tests[part] for part in ("pieces", "accepted", "back", "failedTwice", "wentUp")], [3, 3, 2, 1, 1])
        self.assertAlmostEqual(tests["dollars"], self.dollars(3 * self.SONNET + 2 * self.OPUS) / 3)
        self.assertAlmostEqual(work["search", "Opus 5.6"]["dollars"], self.dollars(self.OPUS))
        [before] = page["before"]["work"]
        self.assertEqual([before[part] for part in ("pieces", "accepted", "back", "dollars")], [1, 0, 1, -1])

    def many(self, smaller, back):
        for number in range(smaller):
            self.works(f"s{number}", "tests", "claude-sonnet-5-6", *(("done", "back", "done") if number < back else ("done",)))
        for number in range(5):
            self.works(f"o{number}", "tests", "claude-opus-5-6", "done")

    def test_a_smaller_model_whose_work_comes_back_can_be_left_out(self):
        self.many(20, 3)
        self.page('click "Keep the larger model for these"', "wait 60")
        self.assertEqual(json.loads((self.store / "settings.json").read_text(encoding="utf-8")), {"agent.model-tests": "As it is"})

    def test_a_smaller_model_that_is_worth_it_or_did_little_is_not_offered(self):
        for smaller, back in ((20, 2), (19, 19)):
            with self.subTest(smaller):
                self.counts.unlink(missing_ok=True)
                self.many(smaller, back)
                names = self.play("run agent.focus", "wait 5", 'click "More"', "wait 5", 'click "Spending"', 'until "agentSpending":{', "wait 5", "names", extra=self.options())[-1]["names"]
                self.assertNotIn("Keep the larger model for these", [each[1] for each in names])
