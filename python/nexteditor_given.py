"""A MCP server that the person turned on for the agents of other makers (docs/specs/mcp-servers.md).

The agent starts this program and never the server itself. So the values of keys stay in the file where Claude Code keeps them: they
are not in a command line of the editor or of the agent, and no answer, error or log of this program has them. It reads the server
from there, starts it or speaks http with it, and asks the editor before each use of a tool, which asks the person.

    nexteditor_given.py --name NAME --scope user|local|project --config FILE --folder FOLDER --mark MARK
    nexteditor_given.py --list --config FILE --folder FOLDER

FILE is the .claude.json of the account. The servers of a project are in the .mcp.json of FOLDER. With --list it prints which servers
there are, without the values of anything that can be a key.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import threading
from urllib import error, parse, request
import winreg

import nexteditor

SCOPES = ("local", "project", "user")  # the first one with a name counts, as in Claude Code
NAME = re.compile(r"[A-Za-z0-9_-]{1,64}")
TOOL = re.compile(r"[A-Za-z0-9_.-]{1,128}")
VARIABLE = re.compile(r"\$\{([A-Za-z_][A-Za-z0-9_]*)(?::-([^}]*))?\}")
LIKE_A_KEY = re.compile(r"key|token|secret|pass|pwd|auth|credential|bearer|cookie|session|private", re.I)
LIKE_CHANCE = re.compile(r"(?=.*[0-9])(?=.*[A-Za-z])[A-Za-z0-9_+=.-]{20,}")
FAILED, NOT_JSON = -32000, -32700
LONGEST_ANSWER = 600  # seconds without a byte of a server that is asked through http
GOODBYE = 3  # seconds for a server to end by itself


class Problem(Exception):
    """Why a server does not work, in words without a value of it."""


# ─── What the files say ──────────────────────────────────────────────────────

def read(file):
    try:
        text = Path(file).read_text(encoding="utf-8-sig")
    except FileNotFoundError:
        return {}
    except (OSError, ValueError):
        raise Problem(f"{Path(file).name} could not be read") from None
    try:
        found = json.loads(text)
    except ValueError:
        raise Problem(f"{Path(file).name} is not JSON") from None
    return found if isinstance(found, dict) else {}


def servers_of(scope, config, folder):
    """The servers of one scope by their name, as the file has them."""
    found = read(Path(folder) / ".mcp.json" if scope == "project" else config)
    if scope == "local":
        here = os.path.normcase(os.path.normpath(folder))
        projects = found.get("projects")
        found = next((each for path, each in (projects.items() if isinstance(projects, dict) else ()) if os.path.normcase(os.path.normpath(path)) == here and isinstance(each, dict)), {})
    servers = found.get("mcpServers")
    return {name: server for name, server in servers.items() if isinstance(server, dict)} if isinstance(servers, dict) else {}


def type_of(server):
    return server.get("type") or ("http" if "url" in server else "stdio")


def why_not(name, server):
    """Why a server of Claude Code is not for other agents, empty when it is."""
    texts = [*server.get("args", []), *server.get("env", {}).values(), *server.get("headers", {}).values()] if all(
        isinstance(server.get(part, kind()), kind) for part, kind in (("args", list), ("env", dict), ("headers", dict))) else [None]
    if not NAME.fullmatch(name) or name == "nexteditor":
        return "Its name can have only letters, digits, - and _, and not be that of the editor"
    if type_of(server) not in ("stdio", "http"):
        return f"Servers of the type {str(type_of(server))[:20]} work only in Claude Code"
    if "headersHelper" in server:
        return "It gets its headers from a program, which only Claude Code starts"
    if not all(isinstance(each, str) for each in (*texts, server.get("url" if type_of(server) == "http" else "command"))):
        return "Its definition is not complete"
    if type_of(server) == "http" and parse.urlsplit(server["url"]).scheme not in ("http", "https") and not server["url"].startswith("${"):
        return "Its address does not begin with http"
    return ""


def mark_of(scope, server):
    """Tells if the server is still the one that the person turned on. The values are in it only for a project, whose file other people change."""
    seen = [type_of(server), server.get("command"), server.get("args"), server.get("url")]
    for part in ("env", "headers"):
        values = server.get(part) or {}
        seen.append(values if scope == "project" else sorted(values))
    return hashlib.sha256(json.dumps(seen, sort_keys=True).encode()).hexdigest()


def variables_in(server):
    return sorted({found[1] for found in VARIABLE.finditer(json.dumps(server))})


def without_key(address):
    parts = parse.urlsplit(address)
    return parse.urlunsplit((parts.scheme, parts.netloc.rpartition("@")[2], parts.path, "...", "") if parts.query else (parts.scheme, parts.netloc.rpartition("@")[2], parts.path, "", ""))


def shown(arguments):
    """The arguments for the person, with ... for what looks like a key."""
    texts, hides = [], False
    for each in arguments:
        name, sign, _ = each.partition("=")
        if hides:
            text = "..."
        elif sign and LIKE_A_KEY.search(name):
            text = name + "=..."
        elif "://" in each:
            text = without_key(each)
        elif LIKE_CHANCE.fullmatch(each) or (LIKE_A_KEY.search(each) and re.search(r"[\s:]", each)):
            text = "..."
        else:
            text = each
        hides = not hides and not sign and each.startswith("-") and (each == "-H" or each == "--header" or bool(LIKE_A_KEY.search(each)))
        texts.append(text)
    return texts


def listed(config, folder):
    """All servers, without a value. A file that cannot be read is one line with its problem."""
    lines = []
    for scope in SCOPES:
        try:
            found = servers_of(scope, config, folder)
        except Problem as problem:
            lines.append({"name": "", "scope": scope, "problem": str(problem)})
            continue
        for name, server in found.items():
            line = {"name": name, "scope": scope, "problem": why_not(name, server)}
            if not line["problem"]:
                starts = without_key(server["url"]) if type_of(server) == "http" else " ".join(shown([server["command"]]) + shown(server.get("args", [])))
                line |= {"starts": starts, "type": type_of(server), "names": sorted([*server.get("env", {}), *server.get("headers", {})]), "variables": variables_in(server), "mark": mark_of(scope, server), "lacks": lacking(server, folder)}
            lines.append(line)
    return lines


def lacking(server, folder):
    """Why a server would not start now, empty when it would."""
    try:
        for each in (*server.get("args", []), *server.get("env", {}).values(), *server.get("headers", {}).values(), server.get("url", "")):
            filled(each)
        if type_of(server) == "stdio":
            program_of(server, folder, {**os.environ, **{name: filled(value) for name, value in server.get("env", {}).items()}})
    except Problem as problem:
        return str(problem)
    return ""


def variable_of_person(name):
    """Many agents start a server with only a few variables, so the others come from Windows."""
    if name in os.environ:
        return os.environ[name]
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, "Environment") as key:
            value, kind = winreg.QueryValueEx(key, name)
            return winreg.ExpandEnvironmentStrings(value) if kind == winreg.REG_EXPAND_SZ else str(value)
    except OSError:
        return None


def filled(text):
    def value(found):
        there = variable_of_person(found[1])
        if there is None and found[2] is None:
            raise Problem(f"The variable {found[1]} is not set")
        return there or found[2] or ""
    return VARIABLE.sub(value, text)


def program_of(server, folder, env):
    named = filled(server["command"])
    program = shutil.which(named, path=env.get("PATH")) or shutil.which(str(Path(folder) / named))
    if not program:
        raise Problem("Its program was not found")
    return program


# ─── The two ways to a server ────────────────────────────────────────────────

def object_of(text):
    """One JSON object, or nothing. A list of them, or a value that JSON does not have, could hide something from who looks at each message."""
    def refuse(value):
        raise ValueError(value)
    try:
        found = json.loads(text, parse_constant=refuse)
    except (ValueError, RecursionError):
        return None
    return found if isinstance(found, dict) else None


def line_of(message):
    return json.dumps(message, ensure_ascii=False)  # written anew, so that a name that was there twice is there once


class Program:
    """A server that is a program of this computer."""

    def __init__(self, server, folder, take, ends):
        env = {name: value for name, value in os.environ.items() if not name.upper().startswith("NEXTEDITOR")}
        env |= {name: filled(value) for name, value in server.get("env", {}).items()}
        program = program_of(server, folder, env)
        try:
            # What it writes as errors can have its keys, so nobody gets that.
            self.process = subprocess.Popen([program, *map(filled, server.get("args", []))], cwd=folder, env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, creationflags=subprocess.CREATE_NO_WINDOW)
        except (OSError, ValueError):
            raise Problem("Its program did not start") from None
        self.turn = threading.Lock()
        self.reader = threading.Thread(target=self.hear, args=(take, ends), daemon=True)
        self.reader.start()

    def hear(self, take, ends):
        for line in self.process.stdout:
            if message := object_of(line):
                take(message)
        ends(f"It ended with code {self.process.wait()}")

    def send(self, message):
        try:
            with self.turn:
                self.process.stdin.write(line_of(message).encode() + b"\n")
                self.process.stdin.flush()
        except (OSError, ValueError):
            raise Problem("It does not run any more") from None

    def close(self):
        try:
            self.process.stdin.close()
            self.process.wait(GOODBYE)
        except (OSError, subprocess.TimeoutExpired):
            subprocess.run(["taskkill", "/F", "/T", "/PID", str(self.process.pid)], capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW)


class NoOtherAddress(request.HTTPRedirectHandler):
    """A key is only for the address that the person gave it to."""

    def redirect_request(self, *_):
        return None


class Address:
    """A server that is asked through http."""

    def __init__(self, server, take):
        self.url = filled(server["url"])
        if parse.urlsplit(self.url).scheme not in ("http", "https"):
            raise Problem("Its address does not begin with http")
        self.headers = {name: filled(value) for name, value in server.get("headers", {}).items()}
        self.take, self.opener, self.session = take, request.build_opener(NoOtherAddress), {}

    def send(self, message):
        headers = {**self.headers, **self.session, "Content-Type": "application/json", "Accept": "application/json, text/event-stream"}
        try:
            with self.opener.open(request.Request(self.url, line_of(message).encode(), headers), timeout=LONGEST_ANSWER) as answer:
                if session := answer.headers.get("Mcp-Session-Id"):
                    self.session["Mcp-Session-Id"] = session
                for text in self.parts(answer):
                    if part := object_of(text):
                        version = part.get("result", {}).get("protocolVersion") if message.get("method") == "initialize" and isinstance(part.get("result"), dict) else None
                        if isinstance(version, str) and re.fullmatch(r"[0-9-]+", version):
                            self.session["MCP-Protocol-Version"] = version
                        self.take(part)
        except error.HTTPError as problem:
            problem.close()
            more = ". It needs a login, which only Claude Code has, or another key" if problem.code in (401, 403) else ". It sends to another address" if 300 <= problem.code < 400 else ""
            raise Problem(f"It answered with the code {problem.code}{more}") from None
        except (OSError, ValueError, error.URLError):  # the text can have a header or the address
            raise Problem("It cannot be reached") from None

    @staticmethod
    def parts(answer):
        if answer.headers.get_content_type() != "text/event-stream":
            yield answer.read()
            return
        lines = []
        for line in answer:
            line = line.decode("utf-8", "replace").rstrip("\r\n")
            if line.startswith("data:"):
                lines.append(line[5:].removeprefix(" "))
            elif not line and lines:
                yield "\n".join(lines)
                lines = []

    def close(self):
        pass


# ─── Between the agent and the server ────────────────────────────────────────

class Bridge:
    def __init__(self, given):
        self.given, self.turn, self.waiting, self.open = given, threading.Lock(), set(), {}
        self.server, self.problem = None, ""
        try:
            server = servers_of(given.scope, given.config, given.folder).get(given.name)
            if server is None:
                raise Problem("It is not there any more")
            if why := why_not(given.name, server):
                raise Problem(why)
            if mark_of(given.scope, server) != given.mark:
                raise Problem("It changed after the person turned it on. The person looks at it in the page MCP servers and turns it on again")
            self.server = Program(server, given.folder, self.take, self.end) if type_of(server) == "stdio" else Address(server, self.take)
        except Problem as problem:
            self.problem = str(problem)

    def tell(self, message):
        with self.turn:
            sys.stdout.write(line_of(message) + "\n")
            sys.stdout.flush()

    def take(self, message):
        """What the server says goes on to the agent."""
        if "method" not in message:
            self.open.pop(json.dumps(message.get("id")), None)
        self.tell(message)

    def fail(self, number, why):
        self.open.pop(json.dumps(number), None)
        self.tell({"jsonrpc": "2.0", "id": number, "error": {"code": FAILED, "message": f"The MCP server {self.given.name} does not work. {why}"}})

    def end(self, why):
        self.problem = why
        for number in list(self.open.values()):
            self.fail(number, why)

    def pass_on(self, message):
        asks = "method" in message and "id" in message
        if asks:
            self.open[json.dumps(message["id"])] = message["id"]
        try:
            if self.problem:
                raise Problem(self.problem)
            self.server.send(message)
            if asks and isinstance(self.server, Address) and json.dumps(message["id"]) in self.open:
                raise Problem("It gave no answer")
        except Problem as problem:
            if asks:
                self.fail(message["id"], str(problem))

    def use(self, message):
        """A use of a tool, which the server gets only after a yes of the editor."""
        number, why = json.dumps(message["id"]), self.why_not_now(message["params"])
        if number not in self.waiting:
            return  # the agent does not wait for it any more
        self.waiting.discard(number)
        if why:
            return self.tell({"jsonrpc": "2.0", "id": message["id"], "result": {"content": [{"type": "text", "text": why}], "isError": True}})
        self.pass_on(message)

    def why_not_now(self, parameters):
        try:
            editor = nexteditor.Editor(int(os.environ["NEXTEDITOR"]), "MCP server " + self.given.name)
            try:
                editor.conversation = os.environ["NEXTEDITOR_CONVERSATION"]
                return "" if editor.call("server_call", server=self.given.name, tool=parameters["name"], input=parameters["arguments"]) is True else "The editor did not say yes"
            finally:
                editor.disconnect()
        except nexteditor.EditorError as problem:
            return str(problem)
        except (KeyError, ValueError, OSError):
            return "This server works only for an agent that the editor started"

    def hear(self, message):
        method, parameters = message.get("method"), message.get("params")
        if method == "tools/call":
            given = {"arguments": {}, **parameters} if isinstance(parameters, dict) else {}
            if "id" not in message:
                return
            if not isinstance(given.get("name"), str) or not TOOL.fullmatch(given["name"]) or not isinstance(given["arguments"], dict):
                return self.fail(message["id"], "The call has no right name or no right input")
            if self.problem:
                return self.pass_on(message)  # the person is not asked about what cannot run
            self.waiting.add(json.dumps(message["id"]))
            threading.Thread(target=self.use, args=({**message, "params": given},), daemon=True).start()
            return
        if method == "notifications/cancelled" and isinstance(parameters, dict):
            self.waiting.discard(json.dumps(parameters.get("requestId")))
        self.pass_on(message)


def main():
    parser = argparse.ArgumentParser(allow_abbrev=False)
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--scope", choices=SCOPES)
    for name in ("name", "config", "folder", "mark"):
        parser.add_argument("--" + name, default="")
    given = parser.parse_args()
    sys.stdin.reconfigure(encoding="utf-8", errors="replace")
    sys.stdout.reconfigure(encoding="utf-8", newline="\n")
    if given.list:
        return print(json.dumps(listed(given.config, given.folder), ensure_ascii=False))
    bridge = Bridge(given)
    for line in sys.stdin:
        if message := object_of(line):
            bridge.hear(message)
        elif line.strip():
            bridge.tell({"jsonrpc": "2.0", "id": None, "error": {"code": NOT_JSON, "message": "Each line is one JSON object"}})
    if bridge.server:
        bridge.server.close()


if __name__ == "__main__":
    main()
