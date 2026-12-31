"""A language server for the tests. The words "error" and "warning" in a file are its problems.

python fake_lsp.py LOG [mode ...]: what it gets goes to the file LOG, one JSON for each line. Modes:
  falls    says why at its errors and ends at once        silent   never answers
  noise    writes other text before its messages          deaf     reads nothing after it is ready
  child    starts a program that would live on            stays    ignores that it shall end
  old      knows no version of the texts                  none     hears no files
  first    finds problems only when a file opens
A file with the words "end now" ends it, with a reason. The methods test/... do what their name says.
"""
import json
import os
import re
import subprocess
import sys
import threading
import time

LOG, MODES = sys.argv[1], sys.argv[2:]
turn = threading.Lock()
late = set()


def note(what):
    with open(LOG, "a", encoding="utf-8") as file:
        file.write(json.dumps(what) + "\n")


def raw(data):
    with turn:
        sys.stdout.buffer.write(data)
        sys.stdout.buffer.flush()


def framed(message):
    data = json.dumps({"jsonrpc": "2.0", **message}, ensure_ascii=False).encode()
    return b"Content-Length: %d\r\n\r\n" % len(data) + data


def send(**message):
    raw((b"a line that is no message\n" if "noise" in MODES else b"") + framed(message))


def receive():
    size = 0
    while (line := sys.stdin.buffer.readline()) not in (b"\r\n", b""):
        name, _, value = line.decode().partition(":")
        if name.lower() == "content-length":
            size = int(value)
    return json.loads(sys.stdin.buffer.read(size)) if size else None


def units(text):
    return len(text.encode("utf-16-le")) // 2


def check(document, text):
    if "end now" in text:
        print("the file ended it", file=sys.stderr, flush=True)
        os._exit(3)
    found = []
    for number, line in enumerate(text.split("\n")):
        for word in re.finditer("error|warning", line):
            start, end = units(line[: word.start()]), units(line[: word.end()])
            found.append({"range": {"start": {"line": number, "character": start}, "end": {"line": number, "character": end}},
                          "severity": 1 if word[0] == "error" else 2, "source": "fake", "message": f"{word[0]} in {line.strip()}"})
    version = {} if "old" in MODES else {"version": document["version"]}
    send(method="textDocument/publishDiagnostics", params={"uri": document["uri"], **version, "diagnostics": found})


def answer(message):
    method, params = message["method"], message.get("params")
    if method == "initialize":
        if "silent" in MODES:
            return
        sync = 0 if "none" in MODES else {"openClose": True, "change": 1, "save": {"includeText": True}}
        send(id=message["id"], result={"capabilities": {"textDocumentSync": sync, "hoverProvider": True}})
        if "deaf" in MODES:
            time.sleep(60)
    elif method == "textDocument/didOpen" or (method == "textDocument/didChange" and "first" not in MODES):
        document = params["textDocument"]
        check(document, document["text"] if method.endswith("Open") else params["contentChanges"][0]["text"])
    elif method == "shutdown" and "stays" not in MODES:
        send(id=message["id"], result=None)
    elif method == "exit" and "stays" not in MODES:
        sys.exit(0)
    elif method == "test/echo":
        send(id=message["id"], result=params)
    elif method == "test/refuse":
        send(id=message["id"], error={"code": -32000, "message": "I refuse"})
    elif method == "test/late":
        late.add(message["id"])  # its answer comes when nobody wants it any more
    elif method == "$/cancelRequest" and params["id"] in late:
        send(id=params["id"], result="late")
    elif method == "test/ask":
        for number, name in enumerate(["workspace/configuration", "workspace/applyEdit", "client/registerCapability", "test/unknown"]):
            send(id=f"own-{number}", method=name, params={"items": [{}, {}]})
        send(id=message["id"], result=None)
    elif method == "test/say":
        send(method="window/showMessage", params={"type": params["type"], "message": params["text"]})
        send(id=message["id"], result=None)
    elif method == "test/others":
        send(method="textDocument/publishDiagnostics", params={"uri": "file:///C:/not/open.cpp", "diagnostics": []})
        for strange in ([], "text", {"method": 5}, {"method": "textDocument/publishDiagnostics", "params": {"uri": 5, "diagnostics": "x"}}, {"id": 999999, "result": 1}):
            data = json.dumps(strange).encode()
            raw(b"Content-Length: %d\r\n\r\n" % len(data) + data)
        raw(b"Content-Length: 5\r\n\r\n{\"a\":")
        send(id=message["id"], result="still here")
    elif method == "test/broken":
        raw(params["text"].encode())
    elif method == "test/flood":
        block = framed({"method": "$/progress", "params": {"token": 1}}) * 1000
        while True:
            raw(block)
    elif method == "test/fall":
        print("the first line", file=sys.stderr)
        print("the reason of the fall", file=sys.stderr, flush=True)
        os._exit(3)


def main():
    note({"process": os.getpid(), "folder": os.getcwd()})
    if "child" in MODES:
        child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(120)"])
        note({"child": child.pid})
    if "falls" in MODES:
        print("no config found", file=sys.stderr, flush=True)
        sys.exit(1)
    while (message := receive()) is not None:
        note(message)
        if "method" in message:
            answer(message)
    if "stays" in MODES:
        time.sleep(60)


main()
