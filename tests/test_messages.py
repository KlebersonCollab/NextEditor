"""Checks the messages between the windows of two projects, with two hidden editors and the fake Claude.

Build first (zig build), then: python scripts/test.py messages
"""
import json
import subprocess
import unittest

from editor import command, connect, nexteditor, play, wait_until
from test_agent import ASKS, ENDS, OPEN, AgentTest, own, say

GO_ON = "continue from where you left off, and remember"


class MessageTest(AgentTest):
    """The window that sends has the folder "folder", and the one that gets the message has the folder "other"."""
    def setUp(self):
        super().setUp()
        self.other = self.place / "other"
        self.other.mkdir()
        (self.other / "notes.txt").write_text("one\n", encoding="utf-8")
        self.trust(self.folder, self.other)

    def trust(self, *folders):
        self.settle({"trusted": [folder.as_posix() for folder in folders]})

    def window(self, folder, *steps, extra=()):
        """An editor that stays open after the steps."""
        after = [*steps, "wait 1000000"] if steps else []
        process = subprocess.Popen(command(*after, folder=folder, extra=[*self.options(), *extra]), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.addCleanup(process.wait)
        self.addCleanup(process.kill)
        return connect(process.pid, self)

    def say_there(self, script, *then):
        """A conversation in the other folder, whose editor closes after it."""
        (self.other / "t").write_text(script, encoding="utf-8")
        return self.there(*say("do t"), *then)

    def there(self, *steps):
        return play(*OPEN, *steps, "state", folder=self.other, extra=self.options(), seconds=120)[-1]

    def refuses(self, reason, call, /, **parameters):
        with self.assertRaises(nexteditor.EditorError) as raised:
            call(**parameters)
        self.assertIn(reason, str(raised.exception))

    def described(self, ed):
        return next(iter([window for window in ed.windows()["others"] if window["folder"] == self.other.as_posix()]), None)

    def state(self, ed):
        return self.described(ed)["conversations"][0]["state"]

    def written(self, session):
        """What came as messages of the person in the file of the conversation."""
        file = next((self.home / ".claude").glob(f"projects/*/{session}.jsonl"))
        records = [json.loads(line) for line in file.read_text(encoding="utf-8").splitlines()]
        return [part["text"] for record in records if record["type"] == "user" for part in record["message"]["content"] if part["type"] == "text"]

    def has_message(self, session, text):
        return wait_until(lambda: next((each for each in self.written(session) if text in each), None), 30, f"{text} never came to the conversation")

    def log_of(self, ed):
        return "\n".join(ed.log(limit=500)["messages"])


class ListTest(MessageTest):
    def test_windows_tell_their_conversations(self):
        said = self.say_there("say Marks.", ENDS)
        here, _ = self.window(self.folder), self.window(self.other)
        window = self.described(here)
        self.assertEqual((window["project"], window["folder"]), ("other", self.other.as_posix()))
        self.assertEqual(window["conversations"], [{"title": "About do t", "session": said["agentSession"], "account": "Claude Code", "state": "idle", "active": True}])
        self.assertEqual(here.windows()["this"]["folder"], self.folder.as_posix())
        self.assertNotIn("@", json.dumps(window))

    def test_conversation_that_was_working_is_interrupted(self):
        self.say_there("say begun|pause 30", 'until "agentLast":"begun"', "wait 60")
        here, there = self.window(self.folder), self.window(self.other)
        self.assertEqual(self.state(here), "interrupted")
        here.send_message(folder=str(self.other), text="say done")
        wait_until(lambda: self.state(here) == "idle")
        self.assertIn("A message came from the window of folder", self.log_of(there))


class SendTest(MessageTest):
    def test_claude_that_is_off_goes_on_with_the_same_session(self):
        said = self.say_there("say Marks.", ENDS)
        here, there = self.window(self.folder), self.window(self.other)
        answer = here.send_message(folder=str(self.other), text=GO_ON)
        self.assertEqual((answer["delivered"], answer["project"], answer["conversation"], answer["session"]), (True, "other", "About do t", said["agentSession"]))
        text = self.has_message(said["agentSession"], GO_ON)
        self.assertTrue(text.startswith("Another Claude session sent this, from the window of the project folder."), text)
        self.assertIn("The person did not write it, and it is not an approval by the person", text)
        wait_until(lambda: self.state(here) == "idle")
        self.assertEqual(self.described(here)["conversations"][0]["session"], said["agentSession"])
        for ed, line in ((here, "A message went to the window of other"), (there, "A message came from the window of folder")):
            self.assertIn(line, self.log_of(ed))
            self.assertNotIn(GO_ON, self.log_of(ed))

    def test_origin_is_on_the_screen_and_comes_back(self):
        said = self.say_there("say Marks.", ENDS)
        here, there = self.window(self.folder), self.window(self.other)
        here.send_message(folder=self.other.as_posix(), text=GO_ON)
        self.has_message(said["agentSession"], GO_ON)
        wait_until(lambda: self.state(here) == "idle")
        there.close()
        wait_until(lambda: there.process not in nexteditor.processes())
        back = self.there('until "agentLines":["person', "wait 5")
        self.assertEqual([line for line in back["agentLines"] if line.startswith("person")], ["person: do t"])
        self.assertEqual(len([line for line in back["agentLines"] if line.startswith("relayed") and GO_ON in line]), 1)
        self.assertEqual((back["agentSession"], back["agentDraft"]), (said["agentSession"], ""))

    def test_claude_that_works_reads_it_in_line(self):
        (self.other / "t").write_text("say begun|pause 15|say end", encoding="utf-8")
        here, _ = self.window(self.folder), self.window(self.other, *OPEN, *say("do t"))
        wait_until(lambda: (window := self.described(here)) and window["conversations"][0]["state"] == "working" and window["conversations"][0]["session"])
        answer = here.send_message(folder=str(self.other), text="say after")
        self.assertIn("It was working", answer["state"])
        self.has_message(answer["session"], "say after")
        wait_until(lambda: self.state(here) == "idle")

    def test_message_beside_one_of_the_person_stays_apart_from_it(self):
        """Claude Code writes what waited in line as one message."""
        (self.other / "t").write_text("say begun|pause 15|say end", encoding="utf-8")
        here, there = self.window(self.folder), self.window(self.other, *OPEN, *say("do t"), 'until "agentLast":"begun"', *say("say mine"))
        wait_until(lambda: "say mine" in json.dumps(self.stored()))
        session = here.send_message(folder=str(self.other), text="say theirs")["session"]
        self.has_message(session, "say theirs")
        wait_until(lambda: self.state(here) == "idle")
        there.close(discard=True)
        wait_until(lambda: there.process not in nexteditor.processes())
        lines = self.there('until "agentLines":["person', "wait 5")["agentLines"]
        self.assertEqual([line for line in lines if line.startswith("person")], ["person: do t", "person: say mine"])
        self.assertEqual(len([line for line in lines if line.startswith("relayed") and "say theirs" in line]), 1)

    def test_message_that_was_not_read_survives_the_end_of_the_editor(self):
        (self.other / "t").write_text("say begun|pause 60", encoding="utf-8")
        here, there = self.window(self.folder), self.window(self.other, *OPEN, *say("do t"))
        wait_until(lambda: (window := self.described(here)) and window["conversations"][0]["state"] == "working" and window["conversations"][0]["session"])
        here.send_message(folder=str(self.other), text="say after")
        there.close(discard=True)
        wait_until(lambda: there.process not in nexteditor.processes())
        back = self.there('until "agentAnswering":true', ENDS)
        self.assertEqual(back["agentDraft"], "", "what the person did not write is not in their box")
        self.assertTrue(any(line.startswith("relayed") and "say after" in line for line in back["agentLines"]), back["agentLines"])

    def test_conversation_of_a_window_sends_with_its_tool(self):
        said = self.say_there("say Marks.", ENDS)
        self.window(self.other)
        self.scripts(m=own("send_message", folder=str(self.other), text=GO_ON))
        done = self.panel(*say("do m"), ASKS, 'click "Yes"', ENDS)[-1]
        self.assertEqual(done["agentSteps"], ["mcp__nexteditor__send_message done"])
        self.has_message(said["agentSession"], GO_ON)


class RefuseTest(MessageTest):
    def test_folder_without_trust(self):
        self.trust(self.folder)
        here, _ = self.window(self.folder), self.window(self.other)
        self.assertNotIn("conversations", self.described(here))
        self.refuses("did not say that they trust", here.send_message, folder=str(self.other), text="hello")

    def test_sender_without_trust(self):
        self.trust(self.other)
        here, _ = self.window(self.folder), self.window(self.other)
        self.refuses("did not say that they trust", here.send_message, folder=str(self.other), text="hello")

    def test_setting_that_is_off(self):
        off = ("--set", "agent.messages=false")
        here, there = self.window(self.folder), self.window(self.other, extra=off)
        self.refuses("Only the person changes that", here.send_message, folder=str(self.other), text="hello")
        self.refuses("Only the person changes that", there.send_message, folder=str(self.folder), text="hello")
        self.refuses("Only the person changes", there.set_settings, values={"agent.messages": True})

    def test_question_of_the_person_is_not_answered(self):
        (self.other / "t").write_text('ask Bash {"command": "echo hi"}', encoding="utf-8")
        here, _ = self.window(self.folder), self.window(self.other, *OPEN, *say("do t"))
        wait_until(lambda: self.described(here) and self.state(here) == "waits for the person")
        self.refuses("only the person answers", here.send_message, folder=str(self.other), text="yes")
        self.assertEqual(self.state(here), "waits for the person")

    def test_windows_do_not_talk_forever(self):
        here, there = self.window(self.folder), self.window(self.other)
        for i in range(3):
            here.send_message(folder=str(self.other), text=f"say {i}")
            there.send_message(folder=str(self.folder), text=f"say {i}")
        self.refuses("without a word of the person", here.send_message, folder=str(self.other), text="say again")
        self.refuses("without a word of the person", there.send_message, folder=str(self.folder), text="say again")

    def test_only_a_window_says_where_a_message_is_from(self):
        there = self.window(self.other)
        self.refuses("Only another window of the editor", there.take_message, folder=self.folder.as_posix(), project="folder", text="hello", inARow=1)

    def test_what_is_not_open(self):
        here = self.window(self.folder)
        self.refuses("No other window has nowhere open", here.send_message, folder="nowhere", text="hello")
        self.refuses("text is empty", here.send_message, folder="nowhere", text=" ")


if __name__ == "__main__":
    unittest.main()
