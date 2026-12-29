"""Checks the menu of the model below the message box when there is a key of OpenRouter: the models of Claude and those of OpenRouter are
in one list, and a model of Claude goes back to the account of before. A server on this computer stands for OpenRouter, and the key is
invented.

Build first (zig build), then: python scripts/test.py model_menu
"""
from editor import wait_until
from test_agent import ENDS, AgentTest, say
from test_other_models import FakeOpenRouter, done, text, write_key
from test_services import new_key

MENU = 'click "The model, and how much it thinks"', "wait 20"
OTHER, EFFORT = "MiniMax M3", "As the model does by itself"
HAS_KEY = 'until "agentOtherKey":true', "wait 5"


class ModelMenuTest(AgentTest):
    def setUp(self):
        super().setUp()
        self.service, self.key = FakeOpenRouter(self), new_key()

    def options(self, *extra):
        return [*super().options(), "--host", f"--openrouter {self.service.address}", *extra]

    def panel(self, *steps, extra=()):
        """What each "state" said, and apart from it the names of each "names"."""
        said = super().panel(*steps, extra=extra)
        self.names = [[name for _, name, *_ in each["names"]] for each in said if "names" in each]
        return [each for each in said if "names" not in each]

    def test_one_list_has_the_models_of_both_and_goes_back(self):
        write_key(self.store, self.key)
        other, claude = self.panel(*MENU, *HAS_KEY, "names", f'click "{OTHER}"', "wait 5", *say("model Hi"), ENDS, "state",
                                   *MENU, "names", 'click "Opus"', "wait 5", *say("options"), ENDS)
        before, during = self.names
        self.assertLess(before.index("Opus"), before.index(OTHER))
        self.assertLess(before.index(OTHER), before.index(EFFORT))
        self.assertEqual((other["agentLast"], other["agentOther"]), ("Hello there", "OpenRouter \u00b7 MiniMax M3 \u00b7 $0.0123"))
        self.assertIn("Opus", during)
        self.assertIn("MiniMax M4", during)
        self.assertNotIn(EFFORT, during)
        self.assertEqual((claude["agentOther"], claude["agentModel"]), ("", "opus"))
        self.assertRegex(claude["agentLast"], "^model opus, .* account .claude$")
        self.assertEqual(len(self.service.asked), 1)

    def test_without_a_key_nothing_is_added(self):
        self.panel(*MENU, "wait 200", "names")
        self.assertIn("Opus", self.names[0])
        self.assertIn(EFFORT, self.names[0])
        self.assertEqual([name for name in self.names[0] if "MiniMax" in name or "OpenRouter" in name], [])

    def test_it_goes_back_to_the_account_of_before_also_after_a_restart(self):
        self.two_accounts()
        write_key(self.store, self.key)
        self.settle({**self.stored(), "account": self.path(".claude-accounts/studio")})
        self.assertEqual(self.panel(*MENU, *HAS_KEY, f'click "{OTHER}"', "wait 5", *say("model Hi"), ENDS)[-1]["agentAccount"], "OpenRouter")
        self.settle({**self.stored(), "account": self.path(".claude")})  # chosen in another project meanwhile
        said = self.panel(*MENU, *HAS_KEY, 'click "Haiku"', "wait 5", *say("options"), ENDS)[-1]
        self.assertEqual((said["agentAccount"], said["agentOther"]), ("Studio", ""))
        self.assertRegex(said["agentLast"], "^model haiku, .* account studio$")

    def test_an_answer_of_openrouter_ends_before_claude_goes_on(self):
        write_key(self.store, self.key)
        chosen = self.place / "chosen.png"  # the picture tells the service that Claude was chosen
        self.service.answer = 200, [text("Hello "), lambda: wait_until(chosen.is_file), text("there"), done()]
        said = self.panel(*MENU, *HAS_KEY, f'click "{OTHER}"', "wait 5", *say("model Hi"), 'until "agentAnswering":true', *MENU, 'click "Opus"', "wait 10", f"shot {chosen.as_posix()}", ENDS, *say("options"), ENDS)[-1]
        self.assertEqual(self.asked("set_model", ".claude-openrouter"), [], "no model of Claude is asked of the process of the other one")
        self.assertIn("text: Hello there", said["agentLines"])
        self.assertRegex(said["agentLast"], "^model opus, .* account .claude$")

    def test_all_of_it_can_be_reached_in_a_small_window(self):
        write_key(self.store, self.key)
        said = self.panel(*MENU, *HAS_KEY, f'move "{OTHER}"', "wheel -20", "wait 5", 'click "High"', "wait 5", *MENU, 'click "Opus"', "wait 5", extra=("--size", "1000x600", "--set", "appearance.scale=150"))[-1]
        self.assertEqual((said["agentModel"], said["agentEffort"]), ("opus", "high"))
