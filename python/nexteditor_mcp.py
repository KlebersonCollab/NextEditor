"""MCP server of the UzEngine editor, over stdio, for agents such as Claude.

    python editor/python/nexteditor_mcp.py [project]

The editor starts it with --inside for its own agent: then it works only with that editor.

The tools are the operations of the editor ('nexteditor --operations'), and a few that work without one: open an editor,
and run Python. It is a program apart from the editor, so it goes on when the editor closes, breaks or is built again.
Nothing here needs more than Python itself.
"""
import atexit
import json
import os
from pathlib import Path
import subprocess
import sys
import time

import nexteditor

FOLDER = Path(__file__).resolve().parent
PROGRAM = FOLDER.parent / "zig-out/bin/nexteditor.exe"
VERSIONS = ("2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05")
LONGEST_TEXT = 40000
STARTS_IN = 60  # seconds
METHOD_NOT_FOUND, NOT_JSON = -32601, -32700

INSTRUCTIONS = """Controls the UzEngine editor. Start with editor_open, unless the person has the editor open already.
Look before changing: status, entities, components (names and ranges of the values) and assets. Change the scene with edit, many changes
in one call, and look at the result with screenshot. For loops and calculations use python, where the module nexteditor does the same.
The game: play starts it, also with a script of yours, game_input presses keys, game_call calls the functions of uz inside it. For what the
renderer does wrong use diagnose before changing a shader. What has no tool of its own is done as a person does, with window and window_input.
Changes to the scene are not in the file until save, and each edit is one step of undo that the person can take back."""

OWN_TOOLS = [
    {"name": "editor_open",
     "description": "Connects to the editor that has this project open, or starts one. A hidden editor works without a window, closes with this server and loses what was not saved: use it to try things without disturbing the person.",
     "inputSchema": {"type": "object", "properties": {"project": {"type": "string", "description": "The .uzproject or its folder. Without it, the editor that is open"}, "hidden": {"type": "boolean"}}, "additionalProperties": False}},
    {"name": "python",
     "description": "Runs Python with the module nexteditor, in a process of its own that starts in the folder of the project. Returns what it prints. Begin with: import nexteditor; ed = nexteditor.connect(). "
                    "Then ed.add('Point light', name='Lamp', location=[0, 0, 200]), ed.set('Lamp', components={...}), ed.remove(...), ed.entities(type='Static mesh'), ed.get('Lamp'), ed.assets('Mesh'), "
                    "ed.material(path, set), ed.save(), and every other tool as a method with the same parameters. 'with ed.step(\"Label\"):' makes one step of undo of everything inside.",
     "inputSchema": {"type": "object", "properties": {"code": {"type": "string"}, "seconds": {"type": "number", "description": "Longest time that it may run, 60 by default"}}, "required": ["code"], "additionalProperties": False}},
]


def shortened(text):
    return text if len(text) <= LONGEST_TEXT else f"{text[:LONGEST_TEXT]}\n... {len(text) - LONGEST_TEXT} more letters. Ask for less"


def crash_of(process, since):
    """The report of an editor that broke, None when it wrote none. Another editor may break at the same time."""
    reports = [file for folder in ("reports", "reports-of-checks") for file in (PROGRAM.parent / folder / "crashes").glob(f"*_{process}/crash.txt")]
    return next((file for file in reports if file.stat().st_mtime >= since), None)


class Server:
    def __init__(self, project=None, inside=False):
        self.project = project
        self.inside = inside
        self.editor = None
        self.hidden = None
        self.operations = []
        atexit.register(self.end_hidden)

    # ─── The editor ──────────────────────────────────────────────────────────

    def end_hidden(self):
        if self.hidden and self.hidden.poll() is None:
            self.hidden.kill()

    def find_operations(self):
        """What the editor that is built now can do. Without one, only the tools of this server work."""
        if not PROGRAM.is_file():
            return []
        try:
            return json.loads(subprocess.run([str(PROGRAM), "--operations"], capture_output=True, stdin=subprocess.DEVNULL, encoding="utf-8", timeout=20).stdout)
        except (ValueError, OSError, subprocess.TimeoutExpired):
            return []

    def take_operations(self):
        """Tells the agent when an editor that was built again has other tools."""
        found = self.find_operations()
        if found and found != self.operations:
            self.operations = found
            send({"method": "notifications/tools/list_changed"})

    def connected(self):
        """The editor of the last call, or the one that is open now."""
        if not self.editor:
            try:
                self.editor = nexteditor.connect(self.project, client="Agent")
            except nexteditor.EditorError as problem:
                raise nexteditor.EditorError(f"{problem}. Use editor_open with the project") from None
        return self.editor

    def disconnect(self):
        if self.editor:
            self.editor.disconnect()
        self.editor = None

    def call_editor(self, name, parameters):
        editor, before = self.connected(), time.time()
        try:
            return editor.call(name, **parameters)
        except nexteditor.EditorGone as problem:
            self.disconnect()
            for _ in range(20):  # another process writes the report
                if report := crash_of(editor.process, before - 1):
                    raise nexteditor.EditorError(f"{problem}. It broke, and the report is in {report}") from None
                time.sleep(0.1)
            raise nexteditor.EditorError(f"{problem}. Open it again with editor_open") from None

    def editor_open(self, project=None, hidden=False):
        self.take_operations()
        if project and self.project and not nexteditor.is_same(self.project, project):
            self.disconnect()
        self.project = project or self.project
        try:
            return self.connected().status()
        except nexteditor.EditorError:
            self.disconnect()  # it may have closed since the last call
        try:
            return self.connected().status()
        except nexteditor.EditorError:
            if not self.project:
                raise
        self.start(hidden)
        return self.editor.status()

    def start(self, hidden):
        if not PROGRAM.is_file():
            raise nexteditor.EditorError(f"The editor is not built. Run 'zig build' in {FOLDER.parent}")
        if not Path(self.project).exists():
            raise nexteditor.EditorError(f"There is no project at {self.project}")
        self.end_hidden()
        options = ["--hidden", "--size", "1920x1080", "--scale", "1", "--github", "off", "--builder", "own"] if hidden else []
        environment = {name: value for name, value in os.environ.items() if name != "NEXTEDITOR"}
        process = subprocess.Popen([str(PROGRAM), str(Path(self.project).resolve()), *options], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=environment,
                                   creationflags=0 if hidden else subprocess.DETACHED_PROCESS | subprocess.CREATE_NEW_PROCESS_GROUP)
        self.hidden = process if hidden else None
        give_up = time.monotonic() + STARTS_IN
        while time.monotonic() < give_up:
            if process.pid in nexteditor.processes():
                self.editor = nexteditor.connect(process=process.pid, client="Agent")
                return
            if process.poll() is not None:
                raise nexteditor.EditorError(f"The editor ended at the start with code {process.returncode}. 2 means that the project cannot be opened")
            time.sleep(0.05)
        raise nexteditor.EditorError("The editor started, but does not take connections. Its settings may not let other programs control it")

    # ─── Python ──────────────────────────────────────────────────────────────

    def python(self, code, seconds=60):
        environment = {**os.environ, "PYTHONPATH": os.pathsep.join(filter(None, [str(FOLDER), os.environ.get("PYTHONPATH")]))}
        folder = None
        try:
            state = self.call_editor("status", {})
            environment["NEXTEDITOR"], folder = str(state["process"]), state["folder"]
        except nexteditor.EditorError:
            environment.pop("NEXTEDITOR", None)  # a script can also work on files
        try:
            done = subprocess.run([sys.executable, "-X", "utf8", "-"], input=code, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding="utf-8", errors="replace", cwd=folder, env=environment, timeout=seconds)
        except subprocess.TimeoutExpired as late:
            said = late.stdout or ""
            raise nexteditor.EditorError(f"It was ended after {seconds:g} seconds. It had printed:\n" + (said if isinstance(said, str) else said.decode("utf-8", "replace"))) from None
        if done.returncode:
            raise nexteditor.EditorError(f"It ended with code {done.returncode}\n{done.stdout}")
        return done.stdout or "Done. It printed nothing"

    # ─── MCP ─────────────────────────────────────────────────────────────────

    def tools(self):
        self.operations = self.find_operations() or self.operations
        own = [{**tool, "annotations": {"readOnlyHint": False}} for tool in self.own_tools()]
        return own + [{"name": each["name"], "description": each["description"], "inputSchema": each["inputSchema"], "annotations": {"readOnlyHint": each["readOnly"]}} for each in self.operations]

    def own_tools(self):
        return [tool for tool in OWN_TOOLS if tool["name"] != "editor_open"] if self.inside else OWN_TOOLS

    def use(self, name, parameters):
        """The content of the answer of a tool."""
        if name in {tool["name"] for tool in self.own_tools()}:
            result = getattr(self, name)(**parameters)
        else:
            result = self.call_editor(name, parameters)
        content = []
        if isinstance(result, dict) and "png" in result:
            content.append({"type": "image", "data": result.pop("png"), "mimeType": "image/png"})
        text = result if isinstance(result, str) else json.dumps(result, ensure_ascii=False, separators=(",", ":"))
        return content + [{"type": "text", "text": shortened(text)}]

    def answer(self, method, parameters):
        if method == "initialize":
            asked = parameters.get("protocolVersion")
            return {"protocolVersion": asked if asked in VERSIONS else VERSIONS[0], "capabilities": {"tools": {"listChanged": True}},
                    "serverInfo": {"name": "nexteditor", "title": "UzEngine editor", "version": "1.0.0"}, "instructions": INSTRUCTIONS}
        if method == "ping":
            return {}
        if method == "tools/list":
            return {"tools": self.tools()}
        if method == "tools/call":
            try:
                return {"content": self.use(parameters["name"], parameters.get("arguments") or {}), "isError": False}
            except (nexteditor.EditorError, TypeError, OSError) as problem:  # TypeError is a parameter that a tool of this server does not have
                return {"content": [{"type": "text", "text": shortened(str(problem))}], "isError": True}
        raise LookupError(method)


def send(message):
    sys.stdout.write(json.dumps({"jsonrpc": "2.0", **message}, ensure_ascii=False) + "\n")
    sys.stdout.flush()


def main():
    sys.stdin.reconfigure(encoding="utf-8")
    sys.stdout.reconfigure(encoding="utf-8", newline="\n")
    names = [each for each in sys.argv[1:] if each != "--inside"]
    server = Server(names[0] if names else None, inside="--inside" in sys.argv)
    for line in sys.stdin:
        if not line.strip():
            continue
        try:
            message = json.loads(line)
        except ValueError:
            send({"id": None, "error": {"code": NOT_JSON, "message": "This is not JSON"}})
            continue
        if "id" not in message or "method" not in message:
            continue  # a notification, or an answer to something that was never asked
        try:
            send({"id": message["id"], "result": server.answer(message["method"], message.get("params") or {})})
        except LookupError as problem:
            send({"id": message["id"], "error": {"code": METHOD_NOT_FOUND, "message": f"There is no method {problem}"}})


if __name__ == "__main__":
    main()
