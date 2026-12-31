"""The MCP servers that the person gives to the agents of other makers: python/nexteditor_given.py. These checks need no editor."""
import _winapi
import json
import msvcrt
import os
import subprocess
import sys
import threading
import unittest

from editor import ROOT, FolderTest
import fake_given
import nexteditor

BRIDGE = ROOT / "python/nexteditor_given.py"
SERVER = ROOT / "tests/fake_given.py"
KEY = "sk-invented-" + "0a1b2c3d4e5f6a7b"  # in two parts, so that nothing takes it for a true one
ALREADY_THERE = 535


class Editor:
    """Answers server_call as the editor does, on the pipe of this process. `says` is True, or the words of a no."""

    def __init__(self):
        self.asked, self.says, self.gate = [], True, threading.Event()
        self.gate.set()
        self.pipe = self.place()
        threading.Thread(target=self.listen, daemon=True).start()

    @staticmethod
    def place():
        return _winapi.CreateNamedPipe(f"{nexteditor.PIPES}\\{nexteditor.PREFIX}{os.getpid()}", 3, 8, 255, 1 << 16, 1 << 16, 0, 0)

    def listen(self):
        while True:
            try:
                _winapi.ConnectNamedPipe(self.pipe)
            except OSError as problem:
                if problem.winerror != ALREADY_THERE:
                    self.pipe = self.place()
                    continue
            now, self.pipe = self.pipe, self.place()
            threading.Thread(target=self.serve, args=(now,), daemon=True).start()

    def serve(self, pipe):
        with open(msvcrt.open_osfhandle(pipe, 0), "r+b", buffering=0) as other:
            line = b""
            while not line.endswith(b"\n"):
                block = other.read(1 << 16)
                if not block:
                    return
                line += block
            asked = json.loads(line)
            if asked["method"] == "server_call":
                self.asked.append(asked)
                self.gate.wait(20)
            other.write(json.dumps({"result": True} if self.says is True and asked["method"] == "server_call" else {"error": str(self.says)}).encode() + b"\n")
            other.read(1)  # until it leaves


class GivenServersTest(FolderTest):
    @classmethod
    def setUpClass(cls):
        cls.editor = Editor()

    def setUp(self):
        super().setUp()
        self.editor.asked, self.editor.says = [], True
        self.config, self.got = self.place / ".claude.json", self.place / "got"

    def stdio(self, **more):
        return {"command": sys.executable, "args": ["-B", str(SERVER)], "env": {"FAKE_KEY": KEY, "FAKE_GIVEN": str(self.got)}, **more}

    def settle(self, scope="user", **servers):
        if scope == "project":
            return self.write(".mcp.json", json.dumps({"mcpServers": servers}))
        self.config.write_text(json.dumps({"mcpServers": servers} if scope == "user" else {"projects": {str(self.folder).upper(): {"mcpServers": servers}}}), encoding="utf-8")

    def listed(self):
        done = subprocess.run([sys.executable, "-B", BRIDGE, "--list", "--config", self.config, "--folder", self.folder], capture_output=True, encoding="utf-8", timeout=30)
        self.assertEqual((done.returncode, done.stderr), (0, ""))
        self.assertNotIn(KEY, done.stdout)
        return {each["name"]: each for each in json.loads(done.stdout)}

    def bridge(self, scope="user", mark=None, variables=None):
        line = [sys.executable, "-B", str(BRIDGE), "--name", "things", "--scope", scope, "--config", str(self.config), "--folder", str(self.folder), "--mark", mark or self.listed()["things"]["mark"]]
        self.assertNotIn(KEY, " ".join(line))
        env = {**os.environ, "NEXTEDITOR": str(os.getpid()), "NEXTEDITOR_CONVERSATION": "c-1", **(variables or {})}
        process = subprocess.Popen(line, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, encoding="utf-8", env=env)
        self.addCleanup(process.communicate)
        self.addCleanup(process.kill)
        return process

    def talk(self, *messages, **options):
        """What the agent gets for these messages, by their number. A text goes as it is."""
        process = self.bridge(**options)
        answers, others = {}, []
        for number, message in enumerate(messages):
            line = message if isinstance(message, str) else json.dumps({"jsonrpc": "2.0", "id": number, **message})
            process.stdin.write(line + "\n")
            process.stdin.flush()
            while number not in answers and '"id"' in line:
                told = json.loads(process.stdout.readline())
                if told.get("id", "") is None:
                    others.append(told)
                    break
                if "id" in told:
                    answers[told["id"]] = told
                else:
                    others.append(told)
        said, errors = process.communicate(timeout=30)
        self.assertEqual((process.returncode, errors), (0, ""))
        self.assertNotIn(KEY, said + json.dumps([answers, others]))
        self.others = others
        return answers

    @staticmethod
    def call(tool, **given):
        return {"method": "tools/call", "params": {"name": tool, "arguments": given}}

    @staticmethod
    def text(answer):
        return answer["result"]["content"][0]["text"], answer["result"]["isError"]

    def test_the_list_has_no_value(self):
        self.settle(things=self.stdio(args=["--api-key", KEY, f"--token={KEY}", "--header", f"Authorization: Bearer {KEY}", KEY, "--port", "80", "@modelcontextprotocol/server-2025", "${HOME_OF_IT}"]), web={"type": "http", "url": f"https://me:{KEY}@example.com/mcp?key={KEY}", "headers": {"X-Key": KEY}},
                    old={"type": "sse", "url": "https://example.com"}, **{"a b": self.stdio(), "nexteditor": self.stdio(), "helped": {"url": "https://example.com", "headersHelper": "x"}, "half": {"args": []}})
        found = self.listed()
        self.assertEqual(found["things"]["starts"], f"{sys.executable} --api-key ... --token=... --header ... ... --port 80 @modelcontextprotocol/server-2025 ${{HOME_OF_IT}}")
        self.assertEqual((found["things"]["names"], found["things"]["variables"], found["things"]["scope"]), (["FAKE_GIVEN", "FAKE_KEY"], ["HOME_OF_IT"], "user"))
        self.assertEqual((found["web"]["starts"], found["web"]["names"]), ("https://example.com/mcp?...", ["X-Key"]))
        self.assertEqual({name for name, each in found.items() if each["problem"]}, {"old", "a b", "nexteditor", "helped", "half"})
        self.config.write_text("{" + KEY, encoding="utf-8")
        self.assertEqual(self.listed()[""]["problem"], ".claude.json is not JSON")

    def test_a_mark_is_of_what_starts(self):
        def marks(scope, server):
            self.settle(scope, things=server)
            return self.listed()["things"]["mark"]
        for scope in ("user", "local", "project"):
            with self.subTest(scope):
                first = marks(scope, self.stdio())
                self.assertEqual(first, marks(scope, self.stdio()))
                self.assertNotEqual(first, marks(scope, self.stdio(args=["other.py"])))
                self.assertNotEqual(first, marks(scope, self.stdio(env={"FAKE_KEY": KEY, "OTHER": "1"})))
                self.assertEqual(first == marks(scope, self.stdio(env={"FAKE_KEY": "2", "FAKE_GIVEN": str(self.got)})), scope != "project")
                self.config.unlink(missing_ok=True)

    def test_a_program_answers_after_a_yes(self):
        self.settle("local", things=self.stdio())
        twice = '{"jsonrpc":"2.0","id":3,"method":"tools/list","method":"tools/call","params":{"name":"echo","arguments":{"a":1}}}'
        answers = self.talk({"method": "initialize", "params": {}}, {"method": "tools/list"}, self.call("has_key"), twice, scope="local")
        self.assertEqual(len(answers[1]["result"]["tools"]), 3)
        self.assertEqual(self.text(answers[2]), (fake_given.hashed(KEY), False))
        self.assertEqual(self.text(answers[3]), ('{"a": 1}', False))
        self.assertEqual([(each["conversation"], each["parameters"]) for each in self.editor.asked], [("c-1", {"server": "things", "tool": "has_key", "input": {}}), ("c-1", {"server": "things", "tool": "echo", "input": {"a": 1}})])
        self.assertEqual(self.others, [], "a list of messages does not go on")

    def test_nothing_reaches_it_without_a_yes(self):
        self.settle(things=self.stdio())
        self.editor.says = "The person said no"
        batch = json.dumps([{"jsonrpc": "2.0", "id": 9, **self.call("echo")}])
        answers = self.talk(self.call("echo", a=1), batch, {"method": "tools/call", "params": {"name": "echo\nx"}})
        self.assertEqual(self.text(answers[0]), ("The person said no", True))
        self.assertEqual([each["error"]["code"] for each in self.others], [-32700])
        self.assertIn("no right name", answers[2]["error"]["message"])
        self.assertIn("only for an agent", self.text(self.talk(self.call("echo"), variables={"NEXTEDITOR_CONVERSATION": "", "NEXTEDITOR": "none"})[0])[0])
        self.assertFalse(self.got.exists() and "tools/call" in self.got.read_text(encoding="utf-8"))

    def test_a_call_that_was_taken_back_does_not_run(self):
        self.settle(things=self.stdio())
        self.editor.gate.clear()
        self.addCleanup(self.editor.gate.set)
        process = self.bridge()
        for message in ({"id": 1, **self.call("echo", a=1)}, {"method": "notifications/cancelled", "params": {"requestId": 1}}, {"id": 2, "method": "tools/list"}):
            process.stdin.write(json.dumps({"jsonrpc": "2.0", **message}) + "\n")
            process.stdin.flush()
        self.assertEqual(json.loads(process.stdout.readline())["id"], 2, "a call that waits holds nothing else")
        self.editor.gate.set()
        process.stdin.write(json.dumps({"jsonrpc": "2.0", "id": 3, **self.call("echo", a=3)}) + "\n")
        process.stdin.flush()
        self.assertEqual(json.loads(process.stdout.readline())["id"], 3)
        process.communicate(timeout=30)
        self.assertNotIn('"a": 1', self.got.read_text(encoding="utf-8"))

    def test_another_mark_starts_nothing(self):
        self.settle("project", things=self.stdio())
        mark = self.listed()["things"]["mark"]
        self.settle("project", things=self.stdio(env={"FAKE_KEY": KEY + "x", "FAKE_GIVEN": str(self.got)}))
        answers = self.talk({"method": "initialize"}, self.call("echo"), scope="project", mark=mark)
        self.assertIn("It changed after the person turned it on", answers[0]["error"]["message"])
        self.assertIn("It changed", answers[1]["error"]["message"])
        self.assertFalse(self.got.exists())
        self.settle("project")
        self.assertIn("not there any more", self.talk({"method": "initialize"}, scope="project", mark=mark)[0]["error"]["message"])

    def test_names_are_filled_from_the_variables(self):
        server = self.stdio(args=["-B", "${FAKE_PLACE:-nowhere}/fake_given.py"], env={"FAKE_KEY": "${FAKE_SECRET}", "FAKE_GIVEN": "${FAKE_NONE:-" + str(self.got) + "}"})
        self.settle("project", things=server)
        variables = {"FAKE_PLACE": str(SERVER.parent), "FAKE_SECRET": KEY}
        self.assertEqual(self.text(self.talk(self.call("has_key"), scope="project", variables=variables)[0]), (fake_given.hashed(KEY), False))
        self.assertIn("The variable FAKE_SECRET is not set", self.talk({"method": "initialize"}, scope="project", variables={"FAKE_PLACE": str(SERVER.parent)})[0]["error"]["message"])

    def test_one_that_ends_or_never_starts_is_an_error(self):
        self.settle(things=self.stdio())
        self.assertIn("It ended with code 7", self.talk(self.call("breaks"))[0]["error"]["message"])
        self.settle(things={"command": "no-such-program-" + KEY})
        self.assertIn("Its program was not found", self.talk({"method": "initialize"})[0]["error"]["message"])

    def test_http(self):
        seen = []
        server = fake_given.serve(KEY, seen)
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        for path in ("json", "events", "moves", "closed"):
            with self.subTest(path):
                seen.clear()
                self.settle(things={"type": "http", "url": f"http://127.0.0.1:{server.server_address[1]}/{path}", "headers": {"Authorization": f"Bearer {KEY}"}})
                answers = self.talk({"method": "initialize"}, {"method": "tools/list"}, self.call("echo", a=1))
                if path in ("moves", "closed"):
                    self.assertIn("code 302" if path == "moves" else "code 401", answers[0]["error"]["message"])
                    self.assertEqual({each[0] for each in seen}, {f"/{path}"}, "the key goes to no other address")
                    continue
                self.assertEqual((len(answers[1]["result"]["tools"]), self.text(answers[2])), (3, ('{"a": 1}', False)))
                self.assertEqual((seen[-1][1]["Mcp-Session-Id"], seen[-1][1]["Mcp-Protocol-Version"]), ("s-1", "2025-06-18"))
        server.shutdown()
        server.server_close()
        self.assertIn("It cannot be reached", self.talk({"method": "initialize"})[0]["error"]["message"])


if __name__ == "__main__":
    unittest.main()
