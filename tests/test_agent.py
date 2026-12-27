"""Checks the assistant of the editor, with a program that speaks as Claude Code does and costs nothing.

Build first (zig build), then: python -m unittest test_agent.py
No account of a person is used: the accounts are folders that each check makes, with the file fake.json of fake_claude.py.
"""
import hashlib
import json
import time
import unittest

from test_project import EDITOR, STILL, run
from test_remote import RemoteTest

OPEN = ("run tools.agent", "wait 5")
SEND, NEW, HISTORY = "key enter", "run agent.new", 'click "Conversations of before"'
ASKS, ENDS, WORKS = 'until "agentHears":true', 'until "agentAnswering":false', 'until "agentAnswering":true'
ACCOUNT_ROW = 'click "The account of Claude Code that all the conversations use. Click to go on with another one"'

LAMP = "use edit " + json.dumps({"label": "Add a lamp", "changes": [{"type": "Point light", "name": "Lamp"}]})
BASH = 'ask Bash {"command": "npm test", "description": "Runs the tests"}'
PLAN = 'ask ExitPlanMode {"plan": "# Lamps\\n\\n1. Make them"}'
TWO_QUESTIONS = "ask AskUserQuestion " + json.dumps({"questions": [
    {"question": "Which light?", "header": "Light", "multiSelect": False, "options": [{"label": "Warm", "description": "2700 K"}, {"label": "Neutral", "description": "4000 K"}]},
    {"question": "What else?", "header": "Props", "multiSelect": True, "options": [{"label": "Benches", "description": ""}, {"label": "Trees", "description": ""}, {"label": "Bins", "description": ""}]}]})


def own(tool, **parameters):
    return f"use {tool} {json.dumps(parameters)}"


def say(text):
    return f"type {text}", SEND


class AgentTest(RemoteTest):
    """Base with one account that is logged in, and an editor that remembers things from one start to the next."""
    def setUp(self):
        super().setUp()
        self.home = self.base / "home"
        self.account(".claude", used=0.1)

    def account(self, folder, **values):
        (self.home / folder).mkdir(parents=True, exist_ok=True)
        (self.home / folder / "fake.json").write_text(json.dumps({"in": True, "email": folder.split("/")[-1].strip(".") + "@example.com", **values}), encoding="utf-8")

    def two_accounts(self, **values):
        """The second is in the list already, as when the person added it before."""
        self.account(".claude", **{"used": 0.1, "small": True, **values})
        self.account(".claude-accounts/studio", used=0.2)
        self.settle({"accounts": [{"name": "Main", "folder": self.path(".claude"), "on": True}, {"name": "Studio", "folder": self.path(".claude-accounts/studio"), "on": True}], "account": self.path(".claude")})

    def path(self, folder):
        return (self.home / folder).as_posix()

    def settle(self, store):
        (self.base / "own").mkdir(exist_ok=True)
        (self.base / "own/assistant.json").write_text(json.dumps(store), encoding="utf-8")

    def store(self):
        return json.loads((self.base / "own/assistant.json").read_text(encoding="utf-8"))

    def scripts(self, **files):
        for name, text in files.items():
            (self.folder / name).write_text(text, encoding="utf-8")

    def options(self, *extra):
        return [*STILL, "--claude", EDITOR / "fake_claude.py", "--accounts", self.home, "--settings", self.base / "own", *extra]

    def panel(self, *names, extra=()):
        """Opens the panel, plays the steps and returns what each "state" said, with one more at the end."""
        return self.play(*OPEN, *names, "state", extra=self.options(*extra))

    def forget(self):
        """The next start has no conversation open, as one of another project."""
        if (self.base / "own/assistant.json").is_file():
            self.settle({**self.store(), "projects": {}})

    def talk(self, script, *then, extra=()):
        """Sends the script to the agent in a new conversation and does the rest."""
        self.forget()
        self.scripts(t=script)
        return self.panel(*say("do t"), *then, extra=extra)

    def transcripts(self, folder=".claude"):
        return {file: hashlib.sha256(file.read_bytes()).hexdigest() for file in (self.home / folder).glob("projects/*/*.jsonl")}

    def texts(self, session, folder=".claude"):
        """What is in the file of a conversation, from the person and from the agent."""
        file = next((self.home / folder).glob(f"projects/*/{session}.jsonl"))
        parts = [part for line in file.read_text(encoding="utf-8").splitlines() for part in (json.loads(line).get("message") or {}).get("content", [])]
        return [part["text"] for part in parts if part["type"] == "text" and not part["text"].startswith("[Open")]

    def asked(self, subtype, folder=".claude"):
        file = self.home / folder / "asked.jsonl"
        lines = [json.loads(line) for line in file.read_text(encoding="utf-8").splitlines()] if file.is_file() else []
        return [line for line in lines if line["subtype"] == subtype]


class PermissionTest(AgentTest):
    def test_change_waits_for_the_person_and_is_one_step_of_undo(self):
        asked, done, undone = self.talk(LAMP, ASKS, "state", 'click "Yes"', ENDS, "state", "run edit.undo", "wait 5")
        self.assertEqual((asked["agentWaiting"], asked["entities"], asked["agentQuestion"]), (1, 13, "Change the scene: Add a lamp?"))
        self.assertEqual(asked["agentChoices"], ["Yes", "Yes, allow all edits this session", "No", "..."])
        self.assertEqual((done["agentWaiting"], done["entities"], done["undo"]), (0, 14, "Add a lamp"))
        self.assertEqual((undone["entities"], undone["undo"]), (13, None))

    def test_no_stops_and_changes_nothing(self):
        for answer in ('click "No"', "key 3", "key escape"):
            with self.subTest(answer=answer):
                done = self.talk(LAMP + "|say went on", ASKS, answer, ENDS)[-1]
                self.assertEqual((done["entities"], done["agentSteps"]), (13, ["mcp__nexteditor__edit refused"]))
                self.assertNotIn("text: went on", done["agentLines"])

    def test_agent_hears_what_to_do_instead(self):
        done = self.talk(LAMP, ASKS, "key 4", "wait 3", *say("a sun is better"), ENDS)[-1]
        self.assertEqual((done["entities"], done["agentLast"]), (13, "It answered: a sun is better"))

    def test_keys_that_were_for_the_message_answer_nothing(self):
        """The person is writing when the question comes."""
        done = self.talk(LAMP, 'until "agentWaiting":1', "key 1", "wait 3")[-1]
        self.assertEqual((done["agentWaiting"], done["entities"]), (1, 13))

    def test_allowing_all_edits_asks_no_more(self):
        done = self.talk(f"{LAMP}|{LAMP}", ASKS, "key 2", ENDS)[-1]
        self.assertEqual((done["entities"], done["agentMode"]), (15, "acceptEdits"))

    def test_command_is_not_asked_again_when_the_person_said_so(self):
        done = self.talk(f"{BASH}|{BASH}|say end", ASKS, 'click "Yes, and don\'t ask again for Bash in this project"', ENDS)[-1]
        self.assertEqual((done["agentSteps"], done["agentLast"]), (["Bash done", "Bash done"], "end"))

    def test_looking_is_never_asked(self):
        for tool in (own("status"), own("entities", limit=1), own("select", entity="Sphere"), own("material", path="Materials/checker.uzmat")):
            with self.subTest(tool=tool):
                done = self.talk(tool, ENDS)[-1]
                self.assertIn("It answered: {", done["agentLast"])
                self.assertEqual((done["agentWaiting"], len(done["agentSteps"])), (0, 1))

    def test_edits_go_alone_in_the_mode_for_that(self):
        done = self.talk(LAMP, ENDS, extra=("--set", "agent.permission=Edit automatically"))[-1]
        self.assertEqual((done["entities"], done["undo"]), (14, "Add a lamp"))

    def test_what_undo_does_not_take_back_is_asked_also_then(self):
        for tool in (own("python", code="print(1)"), own("save"), own("command", id="edit.undo"), own("open", path="content/Maps/main.uzscene", discard=True), own("close"), BASH):
            with self.subTest(tool=tool):
                asked = self.talk(tool, ASKS, extra=("--set", "agent.permission=Edit automatically"))[-1]
                self.assertEqual((asked["agentWaiting"], asked["agentAnswering"]), (1, True))

    def test_plan_changes_nothing_until_it_is_accepted(self):
        refused = self.talk(LAMP, ENDS, extra=("--set", "agent.permission=Plan mode"))[-1]
        self.assertEqual((refused["entities"], refused["agentWaiting"]), (13, 0))
        self.assertIn("plan mode", refused["agentLast"])
        asked, done = self.talk(f"{PLAN}|{LAMP}", ASKS, "state", 'click "Yes, and edit automatically"', ENDS, extra=("--set", "agent.permission=Plan mode"))
        self.assertEqual((asked["agentQuestion"], asked["agentMode"]), ("Accept this plan?", "plan"))
        self.assertEqual((done["agentMode"], done["entities"]), ("acceptEdits", 14))

    def test_operations_that_reach_further_are_asked_and_looking_is_not(self):
        change = {"path": "content/Scripts/spin.lua", "changes": [{"old": "function", "new": "function "}]}
        edits = ("--set", "agent.permission=Edit automatically")
        for tool, waits in ((own("change_code", **change), 0), (own("set_settings", values={"scene.grid": True}), 1), (own("window_input", steps=["key a"]), 1), (own("documents"), 0), (own("code", path="content/Scripts/spin.lua"), 0)):
            with self.subTest(tool=tool):
                self.assertEqual(self.talk(tool, 'until "agentAnswering":false' if not waits else ASKS, extra=edits)[-1]["agentWaiting"], waits)
        self.assertEqual(self.talk(own("change_code", **change), ASKS)[-1]["agentWaiting"], 1)

    def test_bypass_is_offered_only_with_its_setting(self):
        mode = 'click "What it can do by itself"', "wait 5"
        names = self.play(*OPEN, *mode, "names", extra=self.options())[-1]["names"]
        self.assertNotIn("Bypass permissions", [each[1] for each in names])
        done = self.panel(*mode, 'click "Bypass permissions"', "wait 5", *say(BASH), ENDS, extra=("--set", "agent.bypass=true"))[-1]
        self.assertEqual((done["agentMode"], done["agentSteps"], done["agentWaiting"]), ("bypassPermissions", ["Bash done"], 0))

    def test_questions_with_options(self):
        done = self.talk(TWO_QUESTIONS, ASKS, "key 1", "wait 3", "key 1", "wait 3", "key 3", "wait 3", 'click "Send the answers"', ENDS)[-1]
        self.assertEqual(json.loads(done["agentLast"].removeprefix("It answered: ")), {"Which light?": "Warm", "What else?": "Benches, Bins"})

    def test_question_waits_for_as_long_as_the_person_needs(self):
        ed = self.start("--claude", str(EDITOR / "fake_claude.py"), "--accounts", str(self.home), "--settings", str(self.base / "own"), *(part for step in (*OPEN, *say(LAMP), ASKS, "wait 100000000") for part in ("--step", step)))
        time.sleep(25)  # the channel of the scripts gives up after 20
        self.assertEqual(ed.status()["entities"], 13)

    def test_nobody_outside_can_answer(self):
        self.assertNotIn("agent", " ".join(each["name"] for each in json.loads(run("--operations").stdout)))


class TurnTest(AgentTest):
    def test_agent_knows_what_is_open_and_selected(self):
        self.assertEqual(self.talk("seen", ENDS)[-1]["agentLast"], "[Open in the editor: content/Maps/main.uzscene]")
        selected = self.panel('click "Outliner/Sphere"', "run agent.focus", "wait 5", *say("seen"), ENDS)[-1]
        self.assertRegex(selected["agentLast"], r"Selected in the scene: Sphere, entity \d+\]")
        self.assertEqual(self.talk("seen", ENDS, extra=("--set", "agent.attach=false"))[-1]["agentLast"], "nothing")

    def test_answer_is_shown_once(self):
        done = self.talk("think Hm.|say Olá, a cena tem três luzes.", ENDS)[-1]
        self.assertEqual(done["agentLines"], ["person: do t", "thinking: Hm.", "text: Olá, a cena tem três luzes."])

    def test_person_stops_the_work_and_goes_on_later(self):
        stopped, after = self.talk("say begun|wait", 'until "agentLast":"begun"', "key escape", ENDS, "state", *say("remember"), ENDS)
        self.assertEqual((stopped["agentAnswering"], stopped["agentLast"], stopped["agentBlocked"]), (False, "Interrupted", False))
        self.assertIn("begun", after["agentLast"])

    def test_escape_stops_only_when_the_person_wants_it(self):
        still, stopped = self.talk("say Begun.|wait", 'until "agentLast":"Begun."', "key escape", "wait 60", "state", 'click "Agent/Stop"', ENDS, extra=("--set", "agent.escape-stops=false"))
        self.assertEqual((still["agentAnswering"], stopped["agentAnswering"]), (True, False))

    def test_message_stays_in_sight_over_a_long_answer(self):
        script = "|".join(f"say Line {i}." for i in range(60))
        for setting, there in (("true", True), ("false", False)):
            with self.subTest(pin=setting):
                self.forget()
                self.scripts(t=script)
                names = self.play(*OPEN, *say("do t"), ENDS, "wait 60", "names", extra=self.options("--set", f"agent.pin-message={setting}"))[-1]["names"]
                self.assertEqual("Your message" in [each[1] for each in names], there)

    def test_message_waits_in_line_and_can_be_taken_back(self):
        waiting, back = self.talk("say begun|wait", 'until "agentLast":"begun"', *say("say later"), "wait 5", "state", 'click "Take it out of the line"', 'until "agentQueue":0')
        self.assertEqual((waiting["agentQueue"], waiting["agentMessages"]), (1, 2))
        self.assertEqual((back["agentQueue"], back["agentAnswering"]), (0, True))
        done = self.talk("say begun|pause 1", 'until "agentLast":"begun"', *say("say later"), 'until "agentLast":"later"', ENDS)[-1]
        self.assertEqual(done["agentLines"], ["person: do t", "text: begun", "person: say later", "text: later"])

    def test_stop_gives_back_what_waited(self):
        done = self.talk("say begun|wait", 'until "agentLast":"begun"', *say("say later"), "wait 5", "key escape", ENDS)[-1]
        self.assertEqual((done["agentDraft"], done["agentQueue"]), ("say later", 0))

    def test_two_conversations_work_at_once(self):
        self.scripts(one="say first|pause 1|say first ends", two="say second|" + LAMP)
        both, first = self.panel(*say("do one"), WORKS, NEW, "wait 5", *say("do two"), ASKS, "state", 'click "About do one"', 'until "agentWorkingTabs":1')
        self.assertEqual((both["agentTabs"], both["agentLines"], both["agentWaiting"]), (2, ["person: do two", "text: second"], 1))
        self.assertEqual((first["agentLines"], first["agentWaiting"], first["agentWorkingTabs"]), (["person: do one", "text: first", "text: first ends"], 0, 1))

    def test_what_the_settings_and_the_menus_chose_reaches_claude_code(self):
        said = self.talk("options", ENDS, extra=("--set", "agent.model=haiku", "--set", "agent.effort=high", "--set", "agent.permission=Plan mode"))[-1]
        self.assertEqual(said["agentLast"], "model haiku, effort high, mode plan, folders 1, account .claude")
        self.talk("say one", ENDS, 'click "The model, and how much it thinks"', "wait 5", 'click "Opus"', "wait 5", "run agent.focus", "wait 3", "key shift+tab", "wait 5")
        self.assertEqual([each["model"] for each in self.asked("set_model")], ["opus"])
        self.assertEqual([each["mode"] for each in self.asked("set_permission_mode")], ["acceptEdits"])

    def test_problem_is_said_and_the_message_goes_again_once(self):
        failed, again = self.talk("fail Too much at once", ENDS, "state", 'click "Try again"', WORKS, ENDS)
        self.assertEqual(failed["agentLines"], ["person: do t", "problem: Too much at once"])
        self.assertEqual(again["agentLines"], ["person: do t", "problem: Too much at once"])
        self.assertEqual(self.texts(again["agentSession"]).count("do t"), 1)

    def test_program_that_breaks_says_why_and_the_next_message_works(self):
        failed, after = self.talk("break", ENDS, "wait 5", "state", *say("say well"), ENDS)
        self.assertEqual((failed["agentLast"], after["agentLast"]), ("something broke", "well"))

    def test_tool_that_fails_says_why(self):
        done = self.talk(own("select", entity="Nobody"), ENDS)[-1]
        self.assertIn("no entity called Nobody", done["agentLast"])
        self.assertEqual(done["agentSteps"], ["mcp__nexteditor__select failed"])

    def test_computer_without_claude_code(self):
        state = self.play(*OPEN, *say("hello"), "wait 5", "state", extra=[*STILL, "--claude", "off"])[-1]
        self.assertEqual((state["agentMessages"], state["agentAnswering"]), (0, False))

    def test_hidden_editor_never_uses_the_accounts_of_the_person(self):
        state = self.play(*OPEN, *say("hello"), "wait 5", "state")[-1]
        self.assertEqual((state["agentMessages"], state["agentAccounts"]), (0, ["Claude Code unknown"]))

    def test_project_with_programs_of_its_own_is_asked_about_first(self):
        (self.folder / ".mcp.json").write_text("{}", encoding="utf-8")
        waits, done = self.panel(*say("say hi"), "wait 20", "state", 'click "Yes, I trust it"', "wait 5", SEND, ENDS)
        self.assertEqual((waits["agentMessages"], waits["agentDraft"]), (0, "say hi"))
        self.assertEqual(done["agentLast"], "hi")
        self.assertEqual(self.panel(*say("say again"), ENDS)[-1]["agentLast"], "again")


def agent(name, **more):
    return "agent " + json.dumps({"name": name, **more})


class RunningAgentsTest(AgentTest):
    """The agents that work behind the answer."""
    TWO = agent("castle", seconds=60) + "|" + agent("farm", seconds=60) + "|say begun"
    BOTH = 'until "agentRunning":["castle: Running the tests","farm: Running the tests"]'

    def test_they_are_listed_after_the_answer_and_each_one_can_be_stopped(self):
        both, one = self.talk(self.TWO, self.BOTH, ENDS, "state", 'click "Stop this agent"', 'until "agentLast":"castle ended"', ENDS)
        self.assertEqual((both["agentAnswering"], both["agentLast"], both["agentSteps"]), (False, "begun", ["Agent done", "Agent done"]))
        self.assertEqual(one["agentRunning"], ["farm: Running the tests"])
        self.assertEqual(len(self.asked("stop_task")), 1)

    def test_claude_goes_on_by_itself_when_one_ends(self):
        done = self.talk(agent("castle", seconds=1) + "|say begun", 'until "agentLast":"castle ended"', ENDS)[-1]
        self.assertEqual((done["agentRunning"], done["agentLines"]), ([], ["person: do t", "text: begun", "text: castle ended"]))

    def test_conversation_of_one_opens_and_escape_goes_back(self):
        opened, back = self.talk(self.TWO, self.BOTH, ENDS, 'click "farm"', "wait 10", "state", "key escape", "wait 5")
        self.assertEqual((opened["agentPage"], opened["agentPageLines"]), ("agent", ["person: Look at all of it.", "text: I look first.", "tool: Bash"]))
        self.assertEqual((back["agentPage"], len(back["agentRunning"])), ("chat", 2))

    def test_another_account_waits_for_them(self):
        self.two_accounts(small=False)
        self.scripts(t=self.TWO)
        waits, now = self.play(*OPEN, *say("do t"), self.BOTH, ENDS, ACCOUNT_ROW, "wait 5", 'click "Studio"', "wait 20", "state", 'click "Change now"', "wait 60", "run agent.focus", "wait 3", *say("told"), 'until "agentMessages":7', ENDS, "state", extra=self.options())
        self.assertEqual((waits["agentLeaving"], len(waits["agentRunning"])), (True, 2))
        self.assertEqual((now["agentLeaving"], now["agentRunning"], now["agentAccount"]), (False, [], "Studio"))
        self.assertIn("castle, farm. They will not report.", now["agentLast"])


class WritingTest(AgentTest):
    def test_commands_are_found_by_their_letters(self):
        listed, chosen = self.panel("type /mc", "wait 5", "state", SEND, "wait 5")
        self.assertEqual(listed["agentList"][0], "MCP servers")
        self.assertEqual((chosen["agentPage"], chosen["agentDraft"]), ("servers", ""))

    def test_commands_of_claude_code_are_in_the_list(self):
        listed = self.panel(*say("say hi"), ENDS, "type /revi", "wait 5")[-1]
        self.assertIn("review", " ".join(listed["agentList"]))

    def test_files_and_entities_are_mentioned(self):
        found, written = self.panel("type look at @spin", 'until "spin.lua"', "state", SEND, "wait 5")
        self.assertEqual(found["agentList"][0], "spin.lua")
        self.assertIn("Spin_Cube", found["agentList"])
        self.assertEqual(written["agentDraft"], "look at @content/Scripts/spin.lua ")

    def test_new_line_and_the_setting_for_ctrl(self):
        self.assertEqual(self.panel("type one", "key shift+enter", "type two", "wait 3")[-1]["agentDraft"], "one\ntwo")
        self.forget()
        state = self.panel("type say one", SEND, "wait 5", "state", "key ctrl+enter", ENDS, extra=("--set", "agent.send-with-ctrl=true"))
        self.assertEqual((state[0]["agentMessages"], state[1]["agentLast"]), (0, "one"))

    def test_selected_entity_goes_to_the_message(self):
        self.assertRegex(self.panel('click "Outliner/Sphere"', "run agent.mention", "wait 5")[-1]["agentDraft"], r'^the entity "Sphere" \(\d+\) $')

    def test_selected_text_is_quoted_for_the_message_or_beside_it(self):
        menu = "right 1400 400", "wait 5"
        quoted, beside = self.panel(*say("say Lamps are warm."), ENDS, "type why", *menu, 'click "Select all"', "wait 5", *menu, 'click "Write about it"', "wait 5", "type 2700", "wait 5", "state",
                                    "key ctrl+a", "key delete", *menu, 'click "Ask beside the conversation"', "wait 5", "type why", "wait 5", extra=PanelTest.SMALL)
        self.assertEqual(quoted["agentDraft"], "why\n> say Lamps are warm.\n> \n> Lamps are warm.\n\n2700")
        self.assertEqual(beside["agentDraft"], "/btw > say Lamps are warm.\n> \n> Lamps are warm.\n\nwhy")

    def test_what_is_not_saved_is_saved_before_claude_reads_the_file(self):
        """Not when another program wrote to it meanwhile, nor when the person does not want it."""
        file = self.folder / "content/Scripts/spin.lua"
        before = file.read_text(encoding="utf-8")
        read = f'tool Read {json.dumps({"file_path": str(file)})}|say end'
        write = "key ctrl+p", "wait 3", "type spin", "wait 3", "key enter", "wait 20", "key ctrl+end", "type -- mine", "wait 5"
        for setting, saves in (("true", True), ("false", False)):
            with self.subTest(autosave=setting):
                file.write_text(before, encoding="utf-8")
                self.forget()
                self.scripts(t=read)
                state = self.play(*write, *OPEN, *say("do t"), ENDS, "state", extra=self.options("--set", f"agent.autosave={setting}"))[-1]
                self.assertEqual((state["agentLast"], state["dirty"]), ("end", not saves))
                self.assertEqual(file.read_text(encoding="utf-8"), before + "-- mine" * saves)
        file.write_text(before, encoding="utf-8")
        self.forget()
        self.scripts(t=f"other {file}|{read}")
        self.play(*write, *OPEN, *say("do t"), ENDS, extra=self.options())
        self.assertEqual(file.read_text(encoding="utf-8"), "-- other")

    def test_errors_of_the_document_are_written_in_the_message(self):
        nothing, broken = self.panel("run agent.fix", "wait 5", "state", "key ctrl+p", "wait 3", "type spin", "wait 3", "key enter", "wait 20", "key ctrl+end", "type local = 1", 'until "problems":1', "run agent.fix", "wait 5")
        self.assertEqual(nothing["agentDraft"], "")
        self.assertRegex(broken["agentDraft"], r"^Fix these problems:\n- content/Scripts/spin\.lua:\d+: .+")

    def test_question_beside_the_conversation_stays_out_of_it(self):
        done = self.panel(*say("say hi"), ENDS, *say("/btw why"), 'until "agentLast":"Beside it: why"')[-1]
        self.assertIn("local: Beside it: why", done["agentLines"][-1])
        self.assertNotIn("Beside", " ".join(self.texts(done["agentSession"])))


class HistoryTest(AgentTest):
    def test_conversations_and_what_was_being_written_come_back(self):
        before = self.talk("say Hello.", ENDS, NEW, "wait 5", *say("say Other."), ENDS, "type not sent yet", "wait 200")[-1]
        after, went_on = self.panel('until "agentLast":"Other."', "state", "key ctrl+a", "key delete", *say("remember"), ENDS)
        self.assertEqual((after["agentTabs"], after["agentSession"], after["agentDraft"], after["agentTitle"]), (2, before["agentSession"], "not sent yet", "About say Other."))
        self.assertIn("Other.", went_on["agentLast"])
        self.assertEqual(went_on["agentSession"], before["agentSession"])

    def test_closed_one_is_found_by_its_title_and_goes_on(self):
        self.talk("say Lamps.", ENDS, NEW, "wait 5", *say("say Doors."), ENDS)
        self.forget()
        listed, opened = self.panel(HISTORY, 'until "agentHistory":["', "state", "type do", "wait 5", 'click "About do t"', 'until "agentLast":"Lamps."')
        self.assertEqual(sorted(listed["agentHistory"]), ["About do t", "About say Doors."])
        self.assertEqual((opened["agentTabs"], opened["agentTitle"]), (1, "About do t"))

    def test_conversation_that_another_program_uses_goes_on_as_a_copy(self):
        """Two programs that write to the same file would ruin it."""
        first = self.talk("say Lamps.", ENDS)[-1]
        self.forget()
        before = self.transcripts()
        done = self.panel(HISTORY, 'until "agentHistory":["', 'click "About do t"', 'until "agentLast":"Lamps."', *say("remember"), ENDS)[-1]
        self.assertIn("Lamps.", done["agentLast"])
        self.assertNotEqual(done["agentSession"], first["agentSession"])
        self.assertTrue(before.items() <= self.transcripts().items())

    def test_name_and_archive_change_only_the_list(self):
        self.talk("say Lamps.", ENDS, *say("/rename Street"), "wait 200")
        before = self.transcripts()
        self.assertEqual(self.panel(HISTORY, 'until "agentHistory":["')[-1]["agentHistory"], ["Street"])
        gone, back = self.panel(HISTORY, 'until "agentHistory":["', 'move "Street:2"', "wait 3", 'click "Archive. Nothing is deleted"', "wait 5", "state", 'click "Show the archived too (1)"', "wait 5", 'move "Street:2"', "wait 3", 'click "Put it back in the list"', "wait 5")
        self.assertEqual((gone["agentHistory"], back["agentHistory"]), ([], ["Street"]))
        self.assertEqual(self.transcripts(), before)

    def test_fork_knows_all_and_leaves_the_first_as_it_was(self):
        first, fork = self.talk("say Lamps.", ENDS, "state", *say("/fork"), "wait 5", *say("remember"), ENDS)
        self.assertEqual((fork["agentTabs"], fork["agentLast"]), (2, "I know: do t / Lamps."))
        self.assertNotEqual(fork["agentSession"], first["agentSession"])
        self.assertEqual(self.texts(first["agentSession"]), ["do t", "Lamps."])

    def test_going_back_gives_the_message_and_forgets_the_rest(self):
        back, after = self.panel(*say("say one"), ENDS, *say("say two"), ENDS, *say("/rewind"), "wait 5", 'click "Conversation"', "wait 5", "state", "key ctrl+a", "key delete", *say("remember"), ENDS)
        self.assertEqual((back["agentDraft"], back["agentLines"]), ("say two", ["person: say one", "text: one"]))
        self.assertEqual(after["agentLast"], "I know: say one / one")

    def test_going_back_with_the_files_asks_claude_code_for_it(self):
        done = self.panel(*say("say one"), ENDS, *say("/rewind"), "wait 5", 'click "Both"', 'until "agentDraft":"say one"')[-1]
        self.assertEqual((len(self.asked("rewind_files")) > 0, done["agentMessages"]), (True, 0))

    def test_tab_is_marked_as_unread_named_and_closed_with_the_right_button(self):
        menu = 'right "About do t"', "wait 5"
        unread, read, closed = self.talk("say Lamps.", ENDS, NEW, "wait 5", *menu, 'click "Mark as unread"', "wait 5", "state", 'click "About do t"', "wait 5", "state", *menu, 'click "Close"', "wait 5")
        self.assertEqual((unread["agentUnread"], read["agentUnread"], read["agentLast"]), (1, 0, "Lamps."))
        self.assertEqual((closed["agentTabs"], closed["agentMessages"]), (1, 0))

    def test_tab_that_was_closed_opens_again(self):
        closed, back = self.talk("say Lamps.", ENDS, NEW, "wait 5", 'click "About do t"', "wait 5", 'click "Close. The conversation stays in the list"', "wait 5", "state", "run agent.focus", "wait 5", "key ctrl+shift+t", 'until "agentLast":"Lamps."')
        self.assertEqual((closed["agentTabs"], closed["agentMessages"], back["agentTabs"]), (1, 0, 2))


class AccountTest(AgentTest):
    def test_folders_of_this_computer_are_offered_and_added(self):
        self.account(".claude-accounts/spare", **{"in": False})
        self.account(".claude-accounts/studio", used=0.5)
        added = self.panel(*say("/login"), 'until "Claude Code in"', 'until "agentLimits":1', "wait 10", 'click "Add all of them"', 'until "spare out"', 'until "studio in"')[-1]
        self.assertEqual(added["agentAccounts"], ["Claude Code in", "spare out", "studio in"])
        self.assertEqual([each["name"] for each in self.store()["accounts"]], ["Claude Code", "spare", "studio"])

    def test_new_account_has_a_folder_of_its_own_and_logs_in_with_claude_code(self):
        done = self.panel(*say("/login"), 'until "Claude Code in"', 'until "agentLimits":1', "wait 10", 'click "##new"', "type My work", 'click "Add and log in"', 'until "My work in"')[-1]
        self.assertEqual(done["agentAccounts"], ["Claude Code in", "My work in"])
        self.assertEqual([each.name for each in (self.home / ".claude-accounts").iterdir()], ["My work"])

    def test_log_out_asks_first_and_the_message_is_kept(self):
        out = self.panel(*say("/login"), 'until "Claude Code in"', 'until "agentLimits":1', "wait 10", 'click "More about Claude Code"', "wait 5", 'click "Log out..."', "wait 5", "state", 'click "Log out"', 'until "Claude Code out"')
        self.assertEqual((out[0]["agentAccounts"], out[1]["agentAccounts"]), (["Claude Code in"], ["Claude Code out"]))

    def test_name_order_and_the_list(self):
        self.two_accounts()
        def page(*names):  # until its rows do not move any more
            return *say("/login"), f"until {json.dumps(names, separators=(',', ':'))}", 'until "agentLimits":2', "wait 10"
        renamed = self.panel(*page("Main in", "Studio in"), 'click "More about Studio"', "wait 5", 'click "Rename"', "wait 5", "key ctrl+a", "type House", SEND, "wait 5", 'click "More about House"', "wait 5", 'click "Move up"', "wait 100")[-1]
        self.assertEqual((renamed["agentAccounts"], renamed["agentAccount"]), (["House in", "Main in"], "Main"))
        gone = self.panel(*page("House in", "Main in"), 'click "More about House"', "wait 5", 'click "Take it out of this list"', "wait 100")[-1]
        self.assertEqual(gone["agentAccounts"], ["Main in"])
        self.assertTrue((self.home / ".claude-accounts/studio/fake.json").is_file())

    def test_every_conversation_goes_on_with_the_account_that_the_person_chose(self):
        self.two_accounts()
        talk = *say("say Red."), ENDS, NEW, "wait 5", *say("say Blue."), ENDS
        change = ACCOUNT_ROW, "wait 20", 'click "Studio"', "wait 5"
        before, blue, red = self.panel(*talk, "state", *change, *say("remember"), ENDS, "state", 'click "About say Red."', "wait 5", *say("remember | options"), ENDS)
        self.assertEqual((blue["agentAccount"], blue["agentLast"]), ("Studio", "I know: say Blue. / Blue."))
        self.assertIn("text: I know: say Red. / Red.", red["agentLines"])
        self.assertIn("account studio", red["agentLast"])
        self.assertIn("notice: The account is Studio now", red["agentLines"])
        self.assertEqual(len(self.transcripts()), 2)
        self.assertEqual(len(self.transcripts(".claude-accounts/studio")), 2)
        self.assertNotEqual(before["agentSession"], blue["agentSession"])

    def test_files_of_the_first_account_stay_as_they_are(self):
        self.two_accounts()
        self.panel(*say("say Red."), ENDS, "wait 200")
        before = self.transcripts()
        self.panel(ACCOUNT_ROW, "wait 20", 'click "Studio"', "wait 5", *say("remember"), ENDS)
        self.assertEqual(self.transcripts(), before)
        listed = self.panel(HISTORY, 'until "agentHistory":["')[-1]
        self.assertEqual(listed["agentHistory"], ["About say Red."], "the copy takes the place of the first in the list")

    def test_limit_waits_for_the_person_and_nothing_changes_by_itself(self):
        self.two_accounts()
        blocked = self.talk("say One.|limit|say Two.", 'until "agentBlocked":true', 'until "Studio in"', "wait 300")[-1]
        self.assertEqual((blocked["agentAccount"], blocked["agentAnswering"], blocked["agentAccounts"]), ("Main", False, ["Main in full", "Studio in"]))
        self.assertEqual(self.transcripts(".claude-accounts/studio"), {})

    def test_one_click_goes_on_from_the_middle_of_the_answer(self):
        self.two_accounts()
        done = self.talk("say One.|limit|say Two.", 'until "agentBlocked":true', 'until "Studio in"', 'until "agentLimits":2', "wait 30", 'click "Go on with Studio, 20% used"', 'until I know', ENDS)[-1]
        self.assertEqual((done["agentAccount"], done["agentBlocked"]), ("Studio", False))
        self.assertIn("One.", done["agentLast"])
        self.assertEqual([line for line in done["agentLines"] if line.startswith("person")], ["person: do t"], "what the editor said for the person is not theirs")
        self.assertEqual(self.texts(done["agentSession"], ".claude-accounts/studio").count("do t"), 1)

    def test_request_that_got_no_answer_goes_again_exactly_once(self):
        self.two_accounts(used=1, returns=int(time.time()) + 3600)
        done = self.talk("say One.", 'until "agentBlocked":true', 'until "Studio in"', 'until "agentLimits":2', "wait 30", 'click "Go on with Studio, 20% used"', 'until "agentLast":"One."', ENDS)[-1]
        self.assertEqual(done["agentLines"], ["notice: The account is Studio now", "person: do t", "text: One."])
        self.assertEqual(self.texts(done["agentSession"], ".claude-accounts/studio"), ["do t", "One."])

    def test_change_during_an_answer_waits_for_its_end_or_comes_now(self):
        self.two_accounts()
        change = ACCOUNT_ROW, "wait 20", 'click "Studio"', "wait 5"
        leaving, later = self.talk("say begun|pause 1|say end", 'until "agentLast":"begun"', *change, "state", 'until "agentLeaving":false', *say("options"), ENDS)
        self.assertEqual((leaving["agentLeaving"], leaving["agentAnswering"], leaving["agentAccount"]), (True, True, "Studio"))
        self.assertIn("text: end", later["agentLines"])
        self.assertIn("account studio", later["agentLast"])
        self.settle({**self.store(), "account": self.path(".claude"), "projects": {}})
        now = self.talk("say begun|wait", 'until "agentLast":"begun"', *change, 'click "Change now"', 'until I know', ENDS)[-1]
        self.assertIn("begun", now["agentLast"])
        self.assertEqual(self.texts(now["agentSession"], ".claude-accounts/studio").count("do t"), 1)

    def test_change_during_a_question_never_does_the_work_twice(self):
        self.two_accounts()
        change = ACCOUNT_ROW, "wait 20", 'click "Studio"', "wait 5"
        waits, done = self.talk(f"say begun|{LAMP}", ASKS, *change, "state", 'click "Yes"', 'until "agentLeaving":false', *say("remember"), ENDS)
        self.assertEqual((waits["agentWaiting"], waits["agentLeaving"], waits["entities"]), (1, True, 13))
        self.assertEqual((done["entities"], done["agentAccount"]), (14, "Studio"))
        self.settle({**self.store(), "account": self.path(".claude"), "projects": {}})
        now = self.talk(f"say begun|{LAMP}", ASKS, *change, 'click "Change now"', 'until I know', ENDS)[-1]
        self.assertEqual((now["entities"], now["agentWaiting"]), (13, 0))

    def test_message_written_meanwhile_goes_with_the_next_account(self):
        self.two_accounts()
        done = self.talk("say begun|pause 1", 'until "agentLast":"begun"', ACCOUNT_ROW, "wait 20", 'click "Studio"', "wait 5", "run agent.focus", "wait 3", *say("options"), 'until account studio', ENDS)[-1]
        self.assertEqual([each for each in done["agentLines"] if each.startswith("person")], ["person: do t", "person: options"])

    def test_with_no_account_left_the_text_stays(self):
        self.two_accounts()
        self.account(".claude-accounts/studio", used=1, returns=int(time.time()) + 1800)
        blocked, again = self.talk("say One.|limit|say Two.", 'until "agentBlocked":true', 'until "Studio in full"', "wait 5", "state", 'click "Try again with this one"', WORKS, 'until "agentBlocked":true', "wait 5")
        self.assertEqual((blocked["agentAccounts"], blocked["agentLines"][0]), (["Main in full", "Studio in full"], "person: do t"))
        self.assertTrue(again["agentBlocked"])
        names = self.talk("say One.", 'until "agentBlocked":true', 'until "Studio in full"', "wait 5", "names")[-2]["names"]
        self.assertFalse([each for each in names if each[1].startswith("Go on with")])


AUTOMATIC = "Go on with another account when this one reaches its limit"


class AutomaticAccountTest(AgentTest):
    """The conversations go on by themselves at a limit, after the person turned that on."""
    def accounts(self, is_automatic=True, main=None, **others):
        """Main, which is small, and the others in the order of the list."""
        self.account(".claude", **{"used": 0.1, "small": True, **(main or {})})
        for name, values in others.items():
            self.account(f".claude-accounts/{name}", **{"used": 0.2, "small": True, **values})
        folders = {"Main": ".claude", **{name.capitalize(): f".claude-accounts/{name}" for name in others}}
        self.settle({"accounts": [{"name": name, "folder": self.path(folder), "on": True} for name, folder in folders.items()], "account": self.path(".claude"), "automatic": is_automatic})

    def sent(self, name):
        """How many conversations reached this account."""
        return len(self.transcripts(f".claude-accounts/{name}"))

    def test_it_is_off_until_the_person_turns_it_on(self):
        self.accounts(is_automatic=False, studio={})
        off = self.talk("say One.|limit|say Two.", 'until "agentBlocked":true', 'until "Studio in"', "wait 300")[-1]
        self.assertEqual((off["agentAutomatic"], off["agentAccount"], self.sent("studio")), (False, "Main", 0))
        self.account(".claude", used=0.1, small=True)
        done = self.talk("say One.|limit|say Two.", 'until "agentBlocked":true', 'until "Studio in"', "wait 30", 'click "Always do this"', 'until I know', ENDS, "wait 100")[-1]
        self.assertEqual((done["agentAutomatic"], done["agentAccount"], done["agentBlocked"]), (True, "Studio", False))
        self.assertTrue(self.store()["automatic"])

    def test_switch_of_the_page_is_kept_for_the_next_time(self):
        self.accounts(is_automatic=False, studio={})
        page = *say("/login"), 'until ["Main in","Studio in"]', 'until "agentLimits":2', "wait 10", f'click "{AUTOMATIC}"', "wait 100"
        self.assertTrue(self.panel(*page)[-1]["agentAutomatic"])
        self.assertTrue(self.store()["automatic"])
        self.assertFalse(self.panel(*page)[-1]["agentAutomatic"])
        self.assertFalse(self.store()["automatic"])
        blocked = self.talk("say One.|limit|say Two.", 'until "agentBlocked":true', 'until "Studio in"', "wait 300")[-1]
        self.assertEqual((blocked["agentAccount"], self.sent("studio")), ("Main", 0))

    def test_it_goes_on_from_the_middle_with_the_account_that_has_the_most_room(self):
        self.accounts(studio={"used": 0.6}, house={"used": 0.3}, attic={"used": 0.4})
        done = self.talk("say One.|limit|say Two.", 'until I know', ENDS)[-1]
        self.assertEqual((done["agentAccount"], done["agentBlocked"]), ("House", False))
        self.assertIn("notice: Main reached its limit, so this goes on with House. Going on from where it stopped", done["agentLines"])
        self.assertEqual([line for line in done["agentLines"] if line.startswith("person")], ["person: do t"])
        self.assertEqual(self.texts(done["agentSession"], ".claude-accounts/house").count("do t"), 1)
        self.assertEqual((self.sent("studio"), self.sent("attic")), (0, 0))

    def test_other_problems_change_nothing(self):
        self.accounts(main={"used": 0.99}, studio={})
        for text in ("API Error: 529 Overloaded", "API Error: Request rejected (429): too many requests", "something broke"):
            with self.subTest(text=text):
                failed = self.talk(f"say One.|fail {text}", 'until "agentLast":"' + text, ENDS, "wait 200")[-1]
                self.assertEqual((failed["agentAccount"], failed["agentBlocked"], self.sent("studio")), ("Main", False, 0))

    def test_account_that_the_person_left_out_is_not_used(self):
        self.accounts(studio={"used": 0.1}, house={"used": 0.5})
        store = self.store()
        store["accounts"][1]["on"] = False
        self.settle(store)
        self.assertEqual(self.talk("say One.|limit", 'until I know', ENDS)[-1]["agentAccount"], "House")

    def test_request_without_an_answer_goes_once(self):
        self.accounts(main={"used": 1, "returns": int(time.time()) + 3600}, studio={})
        done = self.talk("say One.", 'until "agentLast":"One."', ENDS)[-1]
        self.assertEqual(done["agentLines"], ["notice: Main reached its limit, so this goes on with Studio", "person: do t", "text: One."])
        self.assertEqual(self.texts(done["agentSession"], ".claude-accounts/studio"), ["do t", "One."])

    def test_with_all_at_the_limit_it_stops_and_says_when_the_first_returns(self):
        soon = int(time.time()) + 1800
        self.accounts(studio={"used": 1, "returns": soon + 1800}, house={"used": 1, "returns": soon})
        names, stopped = self.talk("say One.|limit|say Two.", 'until "agentBlocked":true', 'until "agentLimits":3', "wait 300", "names")
        self.assertEqual((stopped["agentAccount"], stopped["agentBlocked"], stopped["agentAnswering"]), ("Main", True, False))
        self.assertEqual((self.sent("studio"), self.sent("house")), (0, 0))
        self.assertIn("Try again with this one", [each[1] for each in names["names"]])
        self.assertEqual(stopped["agentAccounts"], ["Main in full", "Studio in full", "House in full"])

    def test_each_account_is_tried_once_when_they_refuse_with_room_left(self):
        """The worst case for a circle: no account says when it returns, and all go on saying that they have room."""
        self.accounts(main={"refuses": True}, studio={"refuses": True}, house={"refuses": True, "used": 0.3})
        stopped = self.talk("say One.", 'until "agentAccount":"House"', 'until "agentBlocked":true', "wait 400")[-1]
        self.assertEqual((stopped["agentAccount"], stopped["agentBlocked"], stopped["agentAnswering"]), ("House", True, False))
        self.assertEqual((len(self.transcripts()), self.sent("studio"), self.sent("house")), (1, 1, 1))
        self.assertEqual([line for line in stopped["agentLines"] if line.startswith("person")], ["person: do t"])

    def test_two_conversations_at_once_change_together_and_only_once(self):
        self.accounts(studio={}, house={"used": 0.5})
        self.scripts(a="say Red.|pause 1|limit", b="say Blue.|limit")
        done, red = self.panel(*say("do a"), 'until "agentLast":"Red."', NEW, "wait 5", *say("do b"), 'until "agentAccount":"Studio"', 'until "agentWorkingTabs":0', "wait 200", "state", 'click "About do a"', "wait 5")
        self.assertEqual((done["agentAccount"], done["agentTabs"], done["agentWorkingTabs"]), ("Studio", 2, 0))
        self.assertEqual((self.sent("studio"), self.sent("house")), (2, 0))
        for state, word in ((done, "Blue."), (red, "Red.")):
            self.assertIn(word, state["agentLast"])
            self.assertFalse(state["agentBlocked"])
            self.assertEqual(sum(line.startswith("notice") for line in state["agentLines"]), 1, state["agentLines"])

    def test_account_that_is_logged_out_is_passed_over(self):
        self.accounts(studio={"used": 0, "in": False}, house={"used": 0.7})
        done = self.talk("say One.|limit", 'until I know', ENDS)[-1]
        self.assertEqual((done["agentAccount"], self.sent("studio")), ("House", 0))
        self.assertIn("Studio out", done["agentAccounts"])

    def test_login_that_expired_is_the_last_choice_and_stops_there(self):
        self.accounts(studio={"expired": True}, house={"used": 0.7})
        self.assertEqual(self.talk("say One.|limit", 'until I know', ENDS)[-1]["agentAccount"], "House")
        self.accounts(studio={"expired": True})
        names, stopped = self.talk("say One.|limit", 'until "Studio out"', "wait 300", "names")
        self.assertEqual((stopped["agentAccount"], stopped["agentAnswering"], stopped["agentBlocked"]), ("Studio", False, False))
        self.assertIn("Log in", [each[1] for each in names["names"]])
        self.assertIn("problem: OAuth token has expired · Please run /login", stopped["agentLines"])


class PanelTest(AgentTest):
    def test_panel_goes_to_the_middle_and_back(self):
        middle, side = self.panel("run agent.window", "wait 10", *say("seen"), ENDS, "state", "run agent.window", "wait 10")
        self.assertEqual((middle["document"], middle["agentLast"]), ("Agent", "[Open in the editor: content/Maps/main.uzscene]"))
        self.assertEqual((side["document"], side["agentLines"]), ("main.uzscene", middle["agentLines"]))

    DETAILS, SMALL, WIDE = "Agent###AgentScene+Details", ("--size", "1600x1000"), ("--size", "2560x1300")

    def test_small_window_gets_it_as_a_tab_with_the_details(self):
        first, selected, hidden, back, closed = self.panel("state", 'click "Outliner/Sphere"', "wait 5", "state", "click 1240 53", "wait 5", "state",
                                                           "run tools.agent", "wait 5", "state", "run tools.agent", "wait 5", extra=self.SMALL)
        self.assertIn(self.DETAILS, first["cards"])
        self.assertTrue(first["agentSeen"])
        self.assertEqual((selected["selected"], selected["agentSeen"]), ("Level / Sphere", True))
        self.assertEqual((hidden["agentSeen"], back["agentSeen"], closed["agentSeen"]), (False, True, False))
        self.assertIn("Details", closed["cards"])

    def test_wide_window_gives_it_a_column(self):
        state, = self.panel(extra=self.WIDE)
        self.assertIn("Details", state["cards"])
        self.assertTrue(state["agentSeen"])

    def test_place_that_the_person_chose_is_there_the_next_time(self):
        layout = ["--layout", self.base / "layout.ini"]
        swapped, = self.panel('click "More"', "wait 5", 'click "Give it a column of its own"', "wait 5", extra=[*self.SMALL, *layout])
        self.assertIn("Details", swapped["cards"])
        again, tab = self.play("wait 10", "state", 'click "More"', "wait 5", 'click "Put it with the details"', "wait 5", "state", extra=self.options(*self.SMALL, *layout))
        self.assertEqual((again["agentSeen"], "Details" in again["cards"]), (True, True))
        self.assertIn(self.DETAILS, tab["cards"])
        for size in (self.SMALL, self.WIDE):
            self.assertIn(self.DETAILS, self.play("wait 10", "state", extra=self.options(*size, *layout))[0]["cards"])

    def test_arrangement_made_again_keeps_the_tab(self):
        state, = self.panel("run view.reset-layout", "wait 15", *OPEN, "wait 10", extra=self.SMALL)
        self.assertIn(self.DETAILS, state["cards"])
        self.assertTrue(state["agentSeen"])

    def test_document_without_details_shows_it_in_a_column(self):
        code, scene = self.panel("key ctrl+p", "wait 3", "type spin", "wait 3", "key enter", "wait 20", "state", 'click "main.uzscene"', "wait 15", extra=self.SMALL)
        self.assertTrue(code["agentSeen"])
        self.assertNotIn("Agent###Agent", "".join(code["cards"]))
        self.assertEqual((scene["agentSeen"], self.DETAILS in scene["cards"]), (True, True))

    def test_pages_open_and_escape_goes_back_to_the_message(self):
        for command, page in (("/context", "context"), ("/mcp", "servers"), ("/usage", "accounts"), ("/rewind", "rewind")):
            with self.subTest(command=command):
                self.forget()
                opened, back = self.panel(*say("say hi"), ENDS, *say(command), "wait 5", "state", "key escape", "wait 5", "type back")
                self.assertEqual((opened["agentPage"], back["agentPage"], back["agentDraft"]), (page, "chat", "back"))

    def test_server_that_failed_is_connected_again(self):
        self.panel(*say("say hi"), ENDS, *say("/mcp"), 'wait 100', 'click "Connect again"', "wait 100")
        self.assertEqual(self.asked("mcp_reconnect"), [{"subtype": "mcp_reconnect", "serverName": "weather"}])


if __name__ == "__main__":
    unittest.main()
