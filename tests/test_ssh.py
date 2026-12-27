"""The passphrases of SSH keys: typed once in the editor, they open the key for every git that the editor starts, until they
expire or are locked, and they never reach a file, the log or a program that is not ssh.

There is no network: git push goes through the ssh of Git to fake_ssh_server.py, which writes into a repository of the test. It
only lets the key in after a signature, so a push that works had the passphrase. Everything stays in zig-out/tests.
"""
import importlib.util
import json
import os
from pathlib import Path
import secrets
import shutil
import subprocess
import sys
import unittest
from unittest import mock

from editor import FolderTest, nexteditor, wait_until

SERVER = Path(__file__).resolve().parent / "fake_ssh_server.py"
TOOL = ".nexteditor/tools/ssh_try.py"
# Run by the editor as a child, as an agent or the terminal runs git. A file of the folder says what each run does.
SCRIPT = r'''"""ssh try"""
import json, os, re, subprocess, time
from pathlib import Path

here = Path(__file__).resolve().parents[2]
conf = json.loads((here / "ssh.json").read_text(encoding="utf-8"))
results = here / "results.jsonl"
run = len(results.read_text(encoding="utf-8").splitlines()) + 1 if results.exists() else 1
key = Path(conf["key"])
result = {}


def program(line, seconds=60, **variables):
    done = subprocess.run(line, stdin=subprocess.DEVNULL, capture_output=True, encoding="utf-8", env=dict(os.environ, **variables), timeout=seconds)
    return done.returncode, done.stdout, done.stderr


for step in conf["runs"][run - 1]:
    if step in ("push", "stop"):
        ssh = f"ssh -F none -i '{key.as_posix()}' -o IdentitiesOnly=yes -o StrictHostKeyChecking={conf['hosts']} -o UserKnownHostsFile='{key.parent.as_posix()}/hosts' -o ProxyCommand='{conf['server']}'"
        git = ["git", "-c", "user.name=t", "-c", "user.email=t@example.com"]
        program([*git, "commit", "-q", "--allow-empty", "-m", f"run {run}"])
        push = [*git, "push", f"git@local:{conf['remote']}", f"HEAD:refs/heads/run{run}"]
        if step == "push":
            result["push"] = program(push, GIT_SSH_COMMAND=ssh)
            continue
        asking = subprocess.Popen(push, stdin=subprocess.DEVNULL, env=dict(os.environ, GIT_SSH_COMMAND=ssh))
        time.sleep(4)  # somebody stops it while ssh asks
        subprocess.run(["taskkill", "/F", "/T", "/PID", str(asking.pid)], capture_output=True)
    elif step == "add":
        agent, socket = str(Path(conf["tools"]) / "ssh-agent.exe"), (here / "agent.sock").as_posix()  # one of the test
        own = {"SSH_AUTH_SOCK": socket, "SSH_AGENT_PID": re.search(r"SSH_AGENT_PID=(\d+)", program([agent, "-a", socket, "-s"])[1])[1]}
        result["add"] = program([str(Path(conf["tools"]) / "ssh-add.exe"), str(key)], **own)
        program([agent, "-k"], **own)
        result["public"] = program([str(Path(conf["tools"]) / "ssh-keygen.exe"), "-y", "-f", str(key)])
    elif step == "direct":  # what only ssh may do
        ask = [os.environ["SSH_ASKPASS"], f"Enter passphrase for key '{key.as_posix()}': "]
        result["direct"] = [program(ask), program(ask, NEXTEDITOR_SSH_TOKEN="0" * 64), program(ask, NEXTEDITOR_SSH_TOKEN="")]
    elif step == "change":  # the same key with another passphrase
        key.write_bytes((key.parent / "changed").read_bytes())
    elif step == "forget-server":
        (key.parent / "hosts").unlink()
with results.open("a", encoding="utf-8") as file:
    file.write(json.dumps(result) + "\n")
print(f"ssh-test run {run} ended")
'''


def git_tools():
    """The folder of the ssh of Git, beside git.exe."""
    git = shutil.which("git")
    for folder in Path(git).resolve().parents if git else []:
        if (folder / "usr/bin/ssh-add.exe").is_file():
            return folder / "usr/bin"
    return None


TOOLS = git_tools()
RUN, ASKS = f"run {TOOL}", 'until "sshAsks":true'


def answer(typed):
    return "wait 10", f"type {typed}", "key enter"


def ended(run):
    """Also the editor knows that it ended: while the tool runs, its command stops it."""
    return f'until ssh-test run {run} ended","Ssh try is done'


@unittest.skipUnless(TOOLS, "the ssh of Git is not on this computer")
@unittest.skipUnless(importlib.util.find_spec("cryptography"), "the server of the test needs the package cryptography")
class SshVaultTest(FolderTest):
    def prepare(self, *runs, hosts="accept-new"):
        self.passphrase, self.other = "pass-" + secrets.token_hex(8), "pass-" + secrets.token_hex(8)
        self.key = self.place / "home" / ".ssh" / "id_ed25519"
        self.key.parent.mkdir(parents=True)
        keygen = str(TOOLS / "ssh-keygen.exe")
        subprocess.run([keygen, "-q", "-t", "ed25519", "-N", self.passphrase, "-C", "test", "-f", str(self.key)], check=True, capture_output=True)
        changed = self.key.parent / "changed"
        shutil.copy(self.key, changed)
        subprocess.run([keygen, "-q", "-p", "-P", self.passphrase, "-N", self.other, "-f", str(changed)], check=True, capture_output=True)
        self.remote = self.place / "remote.git"
        for line in (["init", "-q", "--bare", str(self.remote)], ["init", "-q", str(self.folder)]):
            subprocess.run(["git", *line], check=True, capture_output=True)
        server = " ".join(f'"{Path(each).as_posix()}"' for each in (sys.executable, SERVER, f"{self.key}.pub", self.key.parent / "server", Path(shutil.which("git")).parent))
        self.write("ssh.json", json.dumps({"tools": str(TOOLS), "key": str(self.key), "remote": self.remote.as_posix(), "server": server, "hosts": hosts, "runs": runs}))
        self.write(TOOL, SCRIPT)

    def results(self):
        file = self.folder / "results.jsonl"
        return [json.loads(line) for line in file.read_text(encoding="utf-8").splitlines()] if file.exists() else []

    def pushed(self):
        done = subprocess.run(["git", "-C", str(self.remote), "for-each-ref", "--format=%(refname:short)"], capture_output=True, encoding="utf-8", check=True)
        return done.stdout.split()

    def asks(self, states):
        return [(state["sshAsks"], state["sshKept"]) for state in states]

    def assert_never_written(self, *said):
        """Not in a file of the folder, of the store or of the reports, and not in what the editor or a program said."""
        words = [self.passphrase, self.other]
        self.assertTrue([path for path in self.store.rglob("*") if path.is_file()], "the editor kept nothing, so there is nothing to look at")
        written = [path for path in self.place.rglob("*") if path.is_file() and path.parent != self.key.parent and any(word.encode() in path.read_bytes() for word in words)]
        self.assertEqual(written, [])
        for word in words:
            self.assertNotIn(word, json.dumps([said, self.results()]))

    def test_typed_once_opens_the_key_until_it_is_locked(self):
        self.prepare(["push"], ["push"], ["push"])
        states = self.play_remembering(RUN, ASKS, "state", *answer(self.passphrase), ended(1), "state", RUN, ended(2), "state",
                                       "run ssh.lock", RUN, ASKS, "state", "key escape", ended(3), "state", "names")
        self.assertEqual(self.asks(states[:5]), [(True, 0), (False, 1), (False, 1), (True, 0), (False, 0)])
        self.assertEqual([each["push"][0] == 0 for each in self.results()], [True, True, False], self.results())
        self.assertEqual(self.pushed(), ["run1", "run2"])
        self.assert_never_written(states)

    def test_unlocked_before_the_first_push(self):
        self.prepare(["push"])
        with mock.patch.dict(os.environ, USERPROFILE=str(self.place / "home")):
            states = self.play_remembering("run ssh.unlock", ASKS, "state", *answer(self.passphrase), 'until "sshKept":1', "state", RUN, ended(1), "state")
        self.assertEqual(self.asks(states), [(True, 0), (False, 1), (False, 1)])
        self.assertEqual(self.pushed(), ["run1"])
        self.assert_never_written(states)

    def test_wrong_passphrase_is_refused_before_it_is_kept(self):
        self.prepare(["push"])
        states = self.play_remembering(RUN, ASKS, *answer("not-" + self.passphrase), "see Unlock", "wait 3000", "state", *answer(self.passphrase), ended(1), "state")
        self.assertEqual(self.asks(states), [(True, 0), (False, 1)])
        self.assertEqual(self.pushed(), ["run1"])
        self.assert_never_written(states)

    def test_passphrase_expires(self):
        self.prepare(["push"], ["push"])
        states = self.play_remembering(RUN, ASKS, *answer(self.passphrase), ended(1), "until expired and was forgotten", "state", RUN, ASKS, "key escape", ended(2), "state",
                                       extra=["--set", "ssh.unlock-hours=0.001"])
        self.assertEqual(self.asks(states), [(False, 0), (False, 0)])
        self.assertIn("An SSH passphrase expired and was forgotten. The next push asks for it again", states[0]["lines"])
        self.assertEqual(self.pushed(), ["run1"])
        self.assert_never_written(states)

    def test_kept_passphrase_that_stops_working_is_forgotten(self):
        self.prepare(["push"], ["change", "push"])
        states = self.play_remembering(RUN, ASKS, *answer(self.passphrase), ended(1), RUN, ASKS, "state", *answer(self.other), ended(2), "state")
        self.assertEqual(self.asks(states), [(True, 0), (False, 1)])
        self.assertEqual(sum("went to ssh.exe" in line for line in states[-1]["lines"]), 3)  # one push, the one that failed, and the new one
        self.assertEqual(self.pushed(), ["run1", "run2"])
        self.assert_never_written(states)

    def test_unknown_server_asks_the_person(self):
        self.prepare(["push"], ["forget-server", "push"], ["forget-server", "push"], hosts="ask")
        states = self.play_remembering(RUN, ASKS, *answer("yes"), 'until "sshAsks":false', ASKS, *answer(self.passphrase), ended(1),
                                       RUN, ASKS, "state", *answer("yes"), ended(2), RUN, ASKS, *answer("no"), ended(3), "state")
        self.assertEqual(self.asks(states), [(True, 1), (False, 1)])
        self.assertEqual(self.pushed(), ["run1", "run2"])
        self.assert_never_written(states)

    def test_only_ssh_gets_an_answer(self):
        self.prepare(["push"], ["direct"], ["add"])
        states = self.play_remembering(RUN, ASKS, *answer(self.passphrase), ended(1), RUN, ended(2), "state",
                                       RUN, ASKS, "state", "key escape", 'until "sshAsks":false', ASKS, "state", "key escape", ended(3), "state")
        self.assertEqual(self.asks(states), [(False, 1), (True, 1), (True, 1), (False, 1)])
        _, direct, others = self.results()
        self.assertEqual([(code, out) for code, out, _ in direct["direct"]], [(1, "")] * 3)
        for words, (_, _, said) in zip(("only the ssh", "the secret is wrong", "only runs inside"), direct["direct"], strict=True):
            self.assertIn(words, said)
        self.assertNotIn(0, [others["add"][0], others["public"][0]])
        self.assert_never_written(states)

    def test_stopped_push_takes_its_question_away(self):
        self.prepare(["stop"], ["stop"], ["push"])
        states = self.play_remembering(RUN, ASKS, ended(1), 'until "sshAsks":false', "state",
                                       # The rest of a passphrase never goes to what is behind the box, so it stays while there is something typed.
                                       RUN, ASKS, "wait 10", f"type {self.passphrase}", ended(2), "wait 3000", "state", "key enter", 'until "sshKept":1', RUN, ended(3), "state")
        self.assertEqual(self.asks(states), [(False, 0), (True, 0), (False, 1)])
        self.assertEqual(self.pushed(), ["run3"])
        self.assert_never_written(states)

    def test_agent_neither_reads_nor_answers(self):
        self.prepare(["push"], ["push"], ["push"])
        steps = [RUN, ASKS, *answer(self.passphrase), ended(1), "until the test ended"]
        editor = self.start(*[word for step in steps for word in ("--step", step)])
        wait_until(lambda: json.dumps(editor.log()).count("Ssh try is done") == 1, problem="the first push never ended")
        editor.command(TOOL)
        wait_until(lambda: json.dumps(editor.log()).count("Ssh try is done") == 2, problem="the second push never ended")
        said = [getattr(editor, name)() for name in ("status", "log", "window", "documents", "settings")]
        self.assertIn("The passphrase of id_ed25519 went to ssh.exe", json.dumps(said))
        editor.command("ssh.lock")
        editor.command(TOOL)

        def is_refused():
            try:
                editor.window_input(steps=["wait 1"])
            except nexteditor.EditorError as error:
                return "only the person types" in str(error)
            return False

        wait_until(is_refused, problem="an agent could type while the editor asks for a passphrase")
        self.assertEqual(self.pushed(), ["run1", "run2"])
        self.assert_never_written(said)
