"""The passphrases of SSH keys: typed once in the editor, they open the key for every git that the editor starts, until they
expire or are locked, in all the windows and after a restart. They never reach the log, a program that is not ssh, or a file
that Windows did not encrypt.

There is no network: git push goes through the ssh of Git to fake_ssh_server.py, which writes into a repository of the test. It
only lets the key in after a signature, so a push that works had the passphrase. Everything stays in zig-out/tests.
"""
import ctypes
import importlib.util
import json
import os
from pathlib import Path
import secrets
import shutil
import subprocess
import sys
import time
import unittest
from unittest import mock

from editor import PROGRAM, FolderTest, nexteditor, wait_until
from test_agent import ENDS
import test_kept_chat
import test_kept_terminal
from test_update import InstalledTest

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
    if step == "steal":  # what a program of the same user could read out of this one
        (key.parent / f"stolen{run}.json").write_text(json.dumps({name: value for name, value in os.environ.items() if name.startswith("NEXTEDITOR_SSH_")}), encoding="utf-8")
    elif isinstance(step, list):  # the pipe and the secret that these runs had
        for name, of in zip(("NEXTEDITOR_SSH_PIPE", "NEXTEDITOR_SSH_TOKEN"), step):
            os.environ[name] = json.loads((key.parent / f"stolen{of}.json").read_text(encoding="utf-8"))[name]
    elif step in ("push", "stop"):
        ssh = f"ssh -F none -i '{key.as_posix()}' -o IdentitiesOnly=yes -o StrictHostKeyChecking={conf['hosts']} -o UserKnownHostsFile='{key.parent.as_posix()}/hosts' -o ProxyCommand='{conf['server']}'"
        git = ["git", "-c", "user.name=t", "-c", "user.email=t@example.com"]
        program([*git, "commit", "-q", "--allow-empty", "-m", f"run {run}"])
        push = [*git, "push", f"git@local:{conf['remote']}", f"HEAD:refs/heads/run{run}"]
        if step == "push":
            result["push"] = program(push, GIT_SSH_COMMAND=ssh)
            continue
        asking = subprocess.Popen(push, stdin=subprocess.DEVNULL, env=dict(os.environ, GIT_SSH_COMMAND=ssh))
        until = time.monotonic() + 60
        while not (here / "stop.png").exists() and time.monotonic() < until:  # somebody stops it while ssh asks
            time.sleep(0.05)
        (here / "stop.png").unlink()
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
print(f"ssh-test run {run} ended", flush=True)
'''
# Runs in a program that goes on after a restart, and starts the script above each time that the test asks for it.
STARTS = """
import subprocess, sys, time
from pathlib import Path

name = (sys.argv[1:] or ["a"])[0]
print("starts of", name, flush=True)
for number in range(1, 100):
    while not Path(f"{name}{number}.png").exists():
        time.sleep(0.05)
    subprocess.run([sys.executable, TOOL], stdin=subprocess.DEVNULL)
""".replace("TOOL", repr(TOOL))


def git_tools():
    """The folder of the ssh of Git, beside git.exe."""
    git = shutil.which("git")
    for folder in Path(git).resolve().parents if git else []:
        if (folder / "usr/bin/ssh-add.exe").is_file():
            return folder / "usr/bin"
    return None


class Blob(ctypes.Structure):
    _fields_ = (("size", ctypes.c_uint32), ("data", ctypes.c_void_p))


def by_windows(function, raw):
    """CryptProtectData or CryptUnprotectData, which any program of this user can call."""
    text = ctypes.create_string_buffer(raw, len(raw))
    given, made = Blob(len(raw), ctypes.addressof(text)), Blob()
    if not getattr(ctypes.windll.crypt32, function)(ctypes.byref(given), None, None, None, None, 1, ctypes.byref(made)):
        raise ctypes.WinError()
    result = ctypes.string_at(made.data, made.size)
    ctypes.windll.kernel32.LocalFree(ctypes.c_void_p(made.data))
    return result


TOOLS = git_tools()
RUN, ASKS = f"run {TOOL}", 'until "sshAsks":true'


def answer(typed):
    return "wait 10", f"type {typed}", "key enter"


def ended(run):
    """Also the editor knows that it ended: while the tool runs, its command stops it."""
    return f'until ssh-test run {run} ended","Ssh try is done'


@unittest.skipUnless(TOOLS, "the ssh of Git is not on this computer")
@unittest.skipUnless(importlib.util.find_spec("cryptography"), "the server of the test needs the package cryptography")
class SshTest(FolderTest):
    """What the classes here share. The names of the tests are short: ssh cuts the path of a key at 100 characters."""

    def prepare(self, *runs, hosts="accept-new"):
        self.passphrase, self.other = "pass-" + secrets.token_hex(8), "pass-" + secrets.token_hex(8)
        self.key = self.place / "home" / ".ssh" / "id_ed25519"
        self.assertLessEqual(len(self.key.as_posix()), 100, "ssh cuts the path of a key at 100 characters in its question, so the name of the test has to be shorter")
        self.key.parent.mkdir(parents=True)
        keygen = str(TOOLS / "ssh-keygen.exe")
        subprocess.run([keygen, "-q", "-t", "ed25519", "-N", self.passphrase, "-C", "test", "-f", str(self.key)], check=True, capture_output=True)
        changed = self.key.parent / "changed"
        shutil.copy(self.key, changed)
        subprocess.run([keygen, "-q", "-p", "-P", self.passphrase, "-N", self.other, "-f", str(changed)], check=True, capture_output=True)
        self.remote, self.file = self.place / "remote.git", self.store / "ssh-keys.dat"
        self.fill(self.folder, self.remote, runs, hosts)

    def fill(self, folder, remote, runs, hosts="accept-new"):
        for line in (["init", "-q", "--bare", str(remote)], ["init", "-q", str(folder)]):
            subprocess.run(["git", *line], check=True, capture_output=True)
        server = " ".join(f'"{Path(each).as_posix()}"' for each in (sys.executable, SERVER, f"{self.key}.pub", self.key.parent / "server", Path(shutil.which("git")).parent))
        with mock.patch.object(self, "folder", folder):
            self.write("ssh.json", json.dumps({"tools": str(TOOLS), "key": str(self.key), "remote": remote.as_posix(), "server": server, "hosts": hosts, "runs": runs}))
            self.write(TOOL, SCRIPT)

    def other_window(self, *runs):
        """A window with another folder and the same store, which uses the same key."""
        folder, self.other_remote = self.place / "other", self.place / "other.git"
        self.fill(folder, self.other_remote, runs)
        with mock.patch.object(self, "folder", folder):
            return self.start()

    def window_that(self, *steps):
        """The window of the test, which stays open after the steps."""
        return self.start(*[word for step in (*steps, "wait 1000000") for word in ("--step", step)])

    def waits_for(self, editor, text, times=1):
        wait_until(lambda: json.dumps(editor.log(limit=500)).count(text) >= times, problem=f"the log never said: {text}")

    def is_asking(self, editor):
        try:
            editor.window_input(steps=["wait 1"])
        except nexteditor.EditorError as error:
            return "only the person types" in str(error)
        return False

    def in_file(self):
        """What the file has, which Windows opens for this user."""
        lines = by_windows("CryptUnprotectData", self.file.read_bytes()).decode().split("\n")
        self.assertEqual((len(lines), lines[-1]), (5, ""))
        return lines[0], int(lines[1]), int(lines[2]), lines[3]

    def put_in_file(self, typed, until):
        self.store.mkdir(exist_ok=True)
        self.file.write_bytes(by_windows("CryptProtectData", f"{self.key.as_posix()}\n{typed}\n{until}\n{self.passphrase}\n".encode()))

    def results(self):
        file = self.folder / "results.jsonl"
        return [json.loads(line) for line in file.read_text(encoding="utf-8").splitlines()] if file.exists() else []

    def pushed(self, remote=None):
        done = subprocess.run(["git", "-C", str(remote or self.remote), "for-each-ref", "--format=%(refname:short)"], capture_output=True, encoding="utf-8", check=True)
        return done.stdout.split()

    def stolen(self):
        """The variables that the runs with "steal" had, which are beside the key only for the test."""
        return [json.loads(file.read_text(encoding="utf-8")) for file in sorted(self.key.parent.glob("stolen*.json"))]

    def asks(self, states):
        return [(state["sshAsks"], state["sshKept"]) for state in states]

    def assert_never_written(self, *said):
        """Not in a file of the folder, of the store or of the reports, and not in what the editor or a program said."""
        words = [self.passphrase, self.other, *(each["NEXTEDITOR_SSH_TOKEN"] for each in self.stolen())]
        self.assertTrue([path for path in self.store.rglob("*") if path.is_file()], "the editor kept nothing, so there is nothing to look at")
        # The lines that a keeper has no memory for go to a file that nobody else can open. It is there from the start, with nothing in it.
        held = [path for path in self.store.glob("host/keep/*.lines") if path.is_file()]
        self.assertEqual([path.stat().st_size for path in held], [0] * len(held))
        written = [path for path in self.place.rglob("*") if path.is_file() and path not in held and path.parent != self.key.parent and any(word.encode() in path.read_bytes() for word in words)]
        self.assertEqual(written, [])
        for word in words:
            self.assertNotIn(word, json.dumps([said, self.results()]))


@unittest.skipUnless(TOOLS, "the ssh of Git is not on this computer")
@unittest.skipUnless(importlib.util.find_spec("cryptography"), "the server of the test needs the package cryptography")
class SshVaultTest(SshTest):
    def test_typed_once(self):
        self.prepare(["push"], ["push"], ["push"])
        states = self.play_remembering(RUN, ASKS, "state", *answer(self.passphrase), ended(1), "state", RUN, ended(2), "state",
                                       "run ssh.lock", RUN, ASKS, "state", "key escape", ended(3), "state", "names")
        self.assertEqual(self.asks(states[:5]), [(True, 0), (False, 1), (False, 1), (True, 0), (False, 0)])
        self.assertEqual([each["push"][0] == 0 for each in self.results()], [True, True, False], self.results())
        self.assertEqual(self.pushed(), ["run1", "run2"])
        self.assert_never_written(states)

    def test_before_a_push(self):
        self.prepare(["push"])
        with mock.patch.dict(os.environ, USERPROFILE=str(self.place / "home")):
            states = self.play_remembering("run ssh.unlock", ASKS, "state", *answer(self.passphrase), 'until "sshKept":1', "state", RUN, ended(1), "state")
        self.assertEqual(self.asks(states), [(True, 0), (False, 1), (False, 1)])
        self.assertEqual(self.pushed(), ["run1"])
        self.assert_never_written(states)

    def test_pull(self):
        """The Pull of the Source Control asks in the same box, once, and gets the commits."""
        self.prepare()
        other = self.place / "theirs"
        ssh = (f"ssh -F none -i '{self.key.as_posix()}' -o IdentitiesOnly=yes -o StrictHostKeyChecking=accept-new -o UserKnownHostsFile='{self.key.parent.as_posix()}/hosts'"
               f" -o ProxyCommand='{json.loads((self.folder / 'ssh.json').read_text(encoding='utf-8'))['server']}'")

        def git(folder, *arguments):
            subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@example.com", *arguments], cwd=folder, check=True, capture_output=True)

        git(self.folder, "commit", "-q", "--allow-empty", "-m", "First")
        git(self.folder, "remote", "add", "origin", str(self.remote)), git(self.folder, "push", "-q", "-u", "origin", "HEAD:refs/heads/trunk")
        git(self.place, "clone", "-q", "-b", "trunk", str(self.remote), str(other))
        git(self.folder, "remote", "set-url", "origin", f"git@local:{self.remote.as_posix()}"), git(self.folder, "config", "core.sshCommand", ssh)
        pull = "run side.changes", "see side/Pull", 'click "side/Pull"'
        for number in 1, 2:
            (other / f"{number}.txt").write_text("one\n", encoding="utf-8")
            git(other, "add", "--all"), git(other, "commit", "-q", "-m", f"Theirs {number}")
            git(other, "push", "-q", "origin", "HEAD:refs/heads/trunk")
            states = self.play_remembering(*pull, *((ASKS, "state", *answer(self.passphrase)) if number == 1 else ()), f"see side/Theirs {number}", "run side.files", f"see side/{number}.txt", "state")
            self.assertEqual(self.asks(states), [(True, 0), (False, 1)] if number == 1 else [(False, 1)])
            self.assertTrue((self.folder / f"{number}.txt").exists())
        self.assert_never_written(states)

    def test_wrong_one(self):
        self.prepare(["push"])
        states = self.play_remembering(RUN, ASKS, *answer("not-" + self.passphrase), "until Wrong passphrase", "state", *answer(self.passphrase), ended(1), "state")
        self.assertEqual(self.asks(states), [(True, 0), (False, 1)])
        self.assertEqual(self.pushed(), ["run1"])
        self.assert_never_written(states)

    def test_expires(self):
        self.prepare(["push"], ["push"])
        states = self.play_remembering(RUN, ASKS, *answer(self.passphrase), ended(1), "until expired and was forgotten", "state", RUN, ASKS, "key escape", ended(2), "state",
                                       extra=["--set", "ssh.unlock-hours=0.001"])
        self.assertEqual(self.asks(states), [(False, 0), (False, 0)])
        self.assertIn("An SSH passphrase expired and was forgotten. The next push asks for it again", states[0]["lines"])
        self.assertEqual(self.pushed(), ["run1"])
        self.assert_never_written(states)

    def test_kept_but_wrong(self):
        self.prepare(["push"], ["change", "push"])
        states = self.play_remembering(RUN, ASKS, *answer(self.passphrase), ended(1), RUN, ASKS, "state", *answer(self.other), ended(2), "state")
        self.assertEqual(self.asks(states), [(True, 0), (False, 1)])
        self.assertEqual(sum("went to ssh.exe" in line for line in states[-1]["lines"]), 3)  # one push, the one that failed, and the new one
        self.assertEqual(self.pushed(), ["run1", "run2"])
        self.assert_never_written(states)

    def test_unknown_server(self):
        self.prepare(["push"], ["forget-server", "push"], ["forget-server", "push"], hosts="ask")
        states = self.play_remembering(RUN, ASKS, *answer("yes"), 'until "sshQuestion":"ssh.exe: Enter passphrase', *answer(self.passphrase), ended(1),
                                       RUN, ASKS, "state", *answer("yes"), ended(2), RUN, ASKS, *answer("no"), ended(3), "state")
        self.assertEqual(self.asks(states), [(True, 1), (False, 1)])
        self.assertEqual(self.pushed(), ["run1", "run2"])
        self.assert_never_written(states)

    def test_only_ssh(self):
        self.prepare(["push"], ["direct"], ["add"])
        states = self.play_remembering(RUN, ASKS, *answer(self.passphrase), ended(1), RUN, ended(2), "state",
                                       RUN, ASKS, "state", "key escape", 'until "sshQuestion":"ssh-keygen.exe', "state", "key escape", ended(3), "state")
        self.assertEqual(self.asks(states), [(False, 1), (True, 1), (True, 1), (False, 1)])
        _, direct, others = self.results()
        self.assertEqual([(code, out) for code, out, _ in direct["direct"]], [(1, "")] * 3)
        for words, (_, _, said) in zip(("only the ssh", "the secret is wrong", "only runs inside"), direct["direct"], strict=True):
            self.assertIn(words, said)
        self.assertNotIn(0, [others["add"][0], others["public"][0]])
        self.assert_never_written(states)

    def test_stopped_push(self):
        self.prepare(["stop"], ["stop"], ["push"])
        stop = f"shot {(self.folder / 'stop.png').as_posix()}"  # the picture tells the script that ssh asked
        states = self.play_remembering(RUN, ASKS, stop, ended(1), 'until "sshAsks":false', "state",
                                       # The rest of a passphrase never goes to what is behind the box, so it stays while there is something typed.
                                       RUN, ASKS, "wait 10", f"type {self.passphrase}", "wait 5", stop, ended(2), 'until "sshEnded":true', "wait 20", "state", "key enter", 'until "sshKept":1', RUN, ended(3), "state")
        self.assertEqual(self.asks(states), [(False, 0), (True, 0), (False, 1)])
        self.assertEqual(self.pushed(), ["run3"])
        self.assert_never_written(states)

    def test_agent_is_kept_out(self):
        self.prepare(["push"], ["push"], ["push"])
        steps = [RUN, ASKS, *answer(self.passphrase), ended(1), "wait 1000000"]
        editor = self.start(*[word for step in steps for word in ("--step", step)])
        wait_until(lambda: json.dumps(editor.log()).count("Ssh try is done") == 1, problem="the first push never ended")
        editor.command(TOOL)
        wait_until(lambda: json.dumps(editor.log()).count("Ssh try is done") == 2, problem="the second push never ended")
        said = [getattr(editor, name)() for name in ("status", "log", "window", "documents", "settings")]
        self.assertIn("The passphrase of id_ed25519 went to ssh.exe", json.dumps(said))
        editor.command("ssh.lock")
        editor.command(TOOL)
        wait_until(lambda: self.is_asking(editor), problem="an agent could type while the editor asks for a passphrase")
        self.assertEqual(self.pushed(), ["run1", "run2"])
        self.assert_never_written(said)


@unittest.skipUnless(TOOLS, "the ssh of Git is not on this computer")
@unittest.skipUnless(importlib.util.find_spec("cryptography"), "the server of the test needs the package cryptography")
class SshFileTest(SshTest):
    """What is kept, in the one file of all the windows."""

    def test_after_a_restart(self):
        self.prepare(["push"], ["push"], ["push"])
        states = self.play_remembering(RUN, ASKS, *answer(self.passphrase), ended(1), "state")
        kept = self.in_file()
        key, typed, until, passphrase = kept
        self.assertEqual((Path(key), until - typed, passphrase), (self.key, 24 * 3600, self.passphrase))
        self.assertLess(abs(time.time() - typed), 60)
        # Neither a restart, nor a push, nor another number of hours changes the time.
        states += self.play_remembering("state", RUN, ended(2), "state", extra=["--set", "ssh.unlock-hours=12"])
        self.assertEqual(self.asks(states), [(False, 1)] * 3)
        self.assertEqual(self.in_file(), kept)
        clock = time.strftime("%H:%M", time.localtime(until))
        self.assertRegex(json.dumps(states[1]["lines"]), f"SSH key id_ed25519 is unlocked until [A-Za-z ]*{clock}")
        states += self.play_remembering("run ssh.lock", "state", RUN, ASKS, "key escape", ended(3))
        self.assertFalse(self.file.exists())
        self.assertEqual(self.pushed(), ["run1", "run2"])
        self.assert_never_written(states)

    def test_all_windows(self):
        self.prepare(["push"])
        other = self.other_window(["push"], ["push"])
        here = self.window_that(RUN, ASKS, *answer(self.passphrase))
        self.waits_for(other, "SSH key id_ed25519 is unlocked until")
        other.command(TOOL)
        self.waits_for(other, "Ssh try is done")
        self.assertEqual(self.pushed(self.other_remote), ["run1"])
        self.waits_for(here, "Ssh try is done")
        here.command("ssh.lock")
        self.assertFalse(self.file.exists())
        other.command(TOOL)
        wait_until(lambda: self.is_asking(other), problem="the other window still had the passphrase")
        self.waits_for(other, "forgotten in another window")
        self.assertEqual(self.pushed(self.other_remote), ["run1"])
        self.assert_never_written(here.log(limit=500), other.log(limit=500))

    def test_one_answer_for_two(self):
        self.prepare(["push"])
        other = self.other_window(["push"])
        other.command(TOOL)
        wait_until(lambda: self.is_asking(other), problem="the other window never asked")
        here = self.window_that(RUN, ASKS, *answer(self.passphrase))
        for editor, remote in ((here, self.remote), (other, self.other_remote)):
            self.waits_for(editor, "Ssh try is done")
            self.assertEqual(self.pushed(remote), ["run1"])
        self.assertFalse(self.is_asking(other))
        self.assert_never_written(here.log(limit=500), other.log(limit=500))

    def test_forgotten_in_all(self):
        self.prepare(["change", "push"])
        now = int(time.time())
        self.put_in_file(now - 60, now + 600)
        other = self.other_window()
        self.waits_for(other, "SSH key id_ed25519 is unlocked until")
        states = self.play_remembering(RUN, ASKS, "state", "key escape", ended(1))
        self.assertEqual(self.asks(states), [(True, 0)])
        self.waits_for(other, "forgotten in another window")
        self.assertFalse(self.file.exists())

    def test_over_is_deleted(self):
        self.prepare(["push"])
        now, day = int(time.time()), 24 * 3600
        self.put_in_file(now - 60, now - 60 + day)
        self.assertEqual(self.asks(self.play_remembering("state")), [(False, 1)])
        for name, typed, until in (("expired while closed", now - day, now - 1), ("typed later than now", now + 3600, now + 7200), ("longer than a day", now - 60, now + day)):
            with self.subTest(name):
                self.put_in_file(typed, until)
                self.assertEqual(self.asks(self.play_remembering("until expired and was forgotten", "wait 60", "state")), [(False, 0)])
                self.assertFalse(self.file.exists())
        self.put_in_file(now - day, now - 1)
        self.assertEqual(self.asks(self.play_remembering(RUN, ASKS, "state", "key escape", ended(1))), [(True, 0)])

    def test_broken_file(self):
        self.prepare(["push"], ["push"])
        now = int(time.time())
        self.put_in_file(now - 60, now + 600)
        whole = self.file.read_bytes()
        for broken in (whole[:-1] + bytes([whole[-1] ^ 1]), whole[:40], b"\0" * 5000, by_windows("CryptProtectData", b"\n\n9" + b"9" * 40)):
            self.file.write_bytes(broken)
            self.assertEqual(self.asks(self.play_remembering("wait 60", "state")), [(False, 0)])
            self.assertFalse(self.file.exists())
        self.file.write_bytes(b"")
        states = self.play_remembering(RUN, ASKS, *answer(self.passphrase), ended(1), "state")
        self.assertEqual(self.asks(states), [(False, 1)])
        self.assertEqual(self.in_file()[3], self.passphrase)

    def test_unwritable_file(self):
        self.prepare(["push"], ["push"])
        (self.file / "in the way").mkdir(parents=True)
        states = self.play_remembering(RUN, ASKS, *answer(self.passphrase), ended(1), RUN, ended(2), "state")
        self.assertEqual(self.asks(states), [(False, 1)])
        self.assertIn("could not be written, so only this window keeps them", json.dumps(states[-1]["lines"]))
        self.assertEqual(self.pushed(), ["run1", "run2"])
        self.assert_never_written(states)


class KeptSshTest(SshTest):
    """What the classes here share: git runs in a program that goes on when its window restarts or falls."""

    def prepare(self, *runs, **options):
        super().prepare(*runs, **options)
        self.write("starts.py", STARTS)

    def go(self, name, number):
        """A step that lets the program with this name begin its next run."""
        return f"shot {(self.folder / f'{name}{number}.png').as_posix()}"

    def wait_for_runs(self, count):
        wait_until(lambda: len(self.results()) >= count, 60, f"run {count} never ended")

    def codes(self):
        """How each push ended, and why it was refused."""
        reasons = "the secret is wrong", "NextEditor does not answer", "the person did not answer"
        return [each["push"][0] == 0 or next((why for why in reasons if why in each["push"][2]), each["push"]) for each in self.results() if "push" in each]

    def assert_kept_never_says(self, *said):
        """While the keepers run: neither in what they wrote nor in the command line of any program. The window of a test types with --step."""
        self.assertTrue(self.stolen(), "nothing was stolen, so there is no secret to look for")
        ask = "Get-CimInstance Win32_Process | ForEach-Object { $_.CommandLine }"
        lines = subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-Command", ask], capture_output=True, encoding="utf-8", errors="replace", check=True).stdout.splitlines()
        self.assertTrue([line for line in lines if "nexthost.exe" in line and "--keep" in line], "no keeper runs, so this shows nothing")
        words = [self.passphrase, *(each["NEXTEDITOR_SSH_TOKEN"] for each in self.stolen())]
        # Only the name of the program is said, because the others on this computer are of the person.
        self.assertEqual([line[:80] for line in lines if "--step" not in line and any(word in line for word in words)], [])
        self.assert_never_written(said)

    def outside(self, number):
        """A program that the editor did not start, with all that the program of this run had."""
        stolen = json.loads((self.key.parent / f"stolen{number}.json").read_text(encoding="utf-8"))
        return {**os.environ, "SSH_ASKPASS": str(PROGRAM.parent / "nextaskpass.exe"), "SSH_ASKPASS_REQUIRE": "force", **stolen}

    def assert_refused_outside(self, number):
        """Neither its nextaskpass alone nor the true ssh gets something. The second one is the next run."""
        variables, before = self.outside(number), self.pushed()
        alone = subprocess.run([variables["SSH_ASKPASS"], f"Enter passphrase for key '{self.key.as_posix()}': "], env=variables, capture_output=True, encoding="utf-8", timeout=60)
        self.assertEqual((alone.returncode, alone.stdout), (1, ""))
        self.assertIn("the secret is wrong", alone.stderr)
        subprocess.run([sys.executable, TOOL], cwd=self.folder, env=variables, capture_output=True, timeout=90, check=True)
        self.assertEqual((self.codes()[-1], self.pushed()), ("the secret is wrong", before))


class TerminalSshTest(KeptSshTest, test_kept_terminal.KeptTest):
    def starts(self, name):
        return *self.python(f"starts.py {name}"), f"until starts of {name}"

    def begin_starts(self, *steps):
        """A window whose terminal runs the program, and which its file names."""
        window, state = self.window(*self.starts("a"), *steps)
        wait_until(lambda: self.saved().get("born"), 20, "the window did not save its terminal")
        return window, state


@unittest.skipUnless(TOOLS, "the ssh of Git is not on this computer")
@unittest.skipUnless(importlib.util.find_spec("cryptography"), "the server of the test needs the package cryptography")
class KeptTerminalSshTest(TerminalSshTest):
    def test_after_a_fall(self):
        self.prepare(["steal", "push"], ["push"], ["push"], ["push"])
        window, state = self.begin_starts(self.go("a", 1), ASKS, *answer(self.passphrase), "until ssh-test run 1 ended")
        self.end(window)
        states = self.look_at("until starts of a", self.go("a", 2), "until ssh-test run 2 ended", "state", "run ssh.lock", self.go("a", 3), ASKS, "state", *answer(self.passphrase), "until ssh-test run 3 ended", "state",
                              "run ssh.lock", self.go("a", 4), ASKS, "key escape", "until ssh-test run 4 ended", "state")
        self.assertEqual(self.asks(states), [(False, 1), (True, 0), (False, 1), (False, 0)])
        self.assertEqual((self.codes(), self.pushed()), ([True, True, True, "the person did not answer"], ["run1", "run2", "run3"]))
        self.assertIn("The passphrase of id_ed25519 went to ssh.exe", json.dumps(states[0]["lines"]))
        self.assert_never_written(state, states)

    def test_open_in_a_fall(self):
        """The question was in the box of the window that fell, and comes in the box of the next one."""
        self.prepare(["steal", "push"])
        window, state = self.begin_starts(self.go("a", 1), ASKS)
        self.assertEqual(self.asks([state]), [(True, 0)])
        self.end(window)
        time.sleep(2)
        self.assertEqual(self.results(), [], "the question was not open any more, so this shows nothing")
        states = self.look_at(ASKS, "state", *answer(self.passphrase), "until ssh-test run 1 ended", "state")
        self.assertEqual((self.asks(states), self.codes(), self.pushed()), ([(True, 0), (False, 1)], [True], ["run1"]))
        self.assert_never_written(state, states)

    def test_stolen(self):
        self.prepare(["steal", "push"], ["push"], ["push"], ["push"])
        window, _ = self.begin_starts(self.go("a", 1), ASKS, *answer(self.passphrase), "until ssh-test run 1 ended")
        self.assert_refused_outside(1)
        self.assert_kept_never_says()
        self.end(window)
        again, state = self.window("until starts of a", 'until "sshKept":1', "wait 120")
        self.assert_refused_outside(1)
        self.assert_kept_never_says(state)
        (self.folder / "a2.png").touch()  # its own program gets it still
        self.wait_for_runs(4)
        self.assertEqual((self.codes(), self.pushed()), ([True, "the secret is wrong", "the secret is wrong", True], ["run1", "run4"]))
        self.end(again)

    def test_of_another(self):
        """Each kept program has a secret of its own, which is good only at its own pipe and only for itself."""
        self.prepare(["steal", "push"], ["steal"], ["steal"], [[1, 1], "push"], [[2, 1], "push"], [[2, 3], "push"], [[1, 1], "push"], ["push"])
        run = [self.go("b", 1), "until ssh-test run 2 ended", RUN, ended(3)]  # the third is a program that ends with the window
        run += [word for number in (2, 3, 4) for word in (self.go("b", number), f"until ssh-test run {number + 2} ended")]
        states = self.look_at(*self.starts("a"), self.go("a", 1), ASKS, *answer(self.passphrase), "until ssh-test run 1 ended", *self.starts("b"), *run, RUN, ended(7), self.go("b", 5), "until ssh-test run 8 ended", "state")
        self.assertEqual(self.codes(), [True, *["the secret is wrong"] * 4, True])
        self.assertEqual(self.pushed(), ["run1", "run8"])
        self.assertEqual(len({each[name] for each in self.stolen() for name in each}), 6, "two programs had the same pipe or secret")
        self.assertEqual(sum("asked for an SSH passphrase with a wrong secret, and was refused" in line for line in states[-1]["lines"]), 4)
        self.assert_never_written(states)


@unittest.skipUnless(TOOLS, "the ssh of Git is not on this computer")
@unittest.skipUnless(importlib.util.find_spec("cryptography"), "the server of the test needs the package cryptography")
class KeptChatSshTest(KeptSshTest, test_kept_chat.KeptTest):
    def test_conversation(self):
        """The Bash of an agent, whose Claude Code went on after the window fell."""
        self.prepare(["steal", "push"], ["push"], ["push"])
        self.fall("program starts.py|say first", ENDS, self.go("a", 1), ASKS, is_saved=lambda saved: not saved.get("working"))
        window = self.window(ASKS, *answer(self.passphrase), 'until "sshKept":1')
        self.wait_for_runs(1)
        self.assert_refused_outside(1)
        self.assert_kept_never_says()
        self.end(window)
        self.window()
        (self.folder / "a2.png").touch()
        self.wait_for_runs(3)
        self.assertEqual((self.codes(), self.pushed(), self.processes()), ([True, "the secret is wrong", True], ["run1", "run3"], 1))
        self.assert_kept_never_says()


@unittest.skipUnless(TOOLS, "the ssh of Git is not on this computer")
@unittest.skipUnless(importlib.util.find_spec("cryptography"), "the server of the test needs the package cryptography")
class KeptRestartSshTest(InstalledTest, TerminalSshTest):
    """The editor restarts by itself, in a place of its own, while ssh asks."""

    def restarted(self):
        self.prepare(["steal", "push"], ["push"])
        steps = [word for step in ("wait 20", *self.starts("a"), self.go("a", 1), "wait 1000000") for word in ("--step", step)]
        first = self.open(extra=[*self.options()[2:], *steps])
        wait_until(lambda: self.is_asking(first), 40, "the first window never asked")
        wait_until(lambda: self.saved().get("born"), 20, "the window did not save its terminal")
        if self.build.exists():
            wait_until(lambda: "newBuild" in first.status(), 10, "the new build was not seen")
        first.command("app.restart")
        again = self.opened_again([first])
        wait_until(lambda: self.is_asking(again), 30, "the question did not come to the next window")
        now = int(time.time())
        self.put_in_file(now, now + 600)  # as when the person typed it in another window
        self.wait_for_runs(1)
        (self.folder / "a2.png").touch()
        self.wait_for_runs(2)
        self.assertEqual((self.codes(), self.pushed()), ([True, True], ["run1", "run2"]))
        self.assert_kept_never_says(again.log(limit=500))

    def test_restart(self):
        self.restarted()

    def test_new_build(self):
        self.newer_build()
        self.restarted()
        self.assertEqual((self.current / "nexteditor.exe").stat().st_mtime, (self.build / "nexteditor.exe").stat().st_mtime)
