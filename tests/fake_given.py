"""A small MCP server for the checks of nexteditor_given.py. FAKE_GIVEN names the file for each message that it gets. Its tools: "echo"
gives its input back, "has_key" the hash of FAKE_KEY, "breaks" ends it. It writes its key to its errors, which nobody may show.
With serve() it speaks http in the process of the test: /json, /events, /moves (to /json) and /closed, which wants another key."""
import hashlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
import sys
import threading

TOOLS = [{"name": name, "description": f"The tool {name}", "inputSchema": {"type": "object"}} for name in ("echo", "has_key", "breaks")]


def hashed(text):
    return hashlib.sha256(text.encode()).hexdigest()


def answer(message, key):
    method, parameters = message["method"], message.get("params") or {}
    if method == "initialize":
        return {"protocolVersion": "2025-06-18", "capabilities": {"tools": {}}, "serverInfo": {"name": "fake", "version": "1"}}
    if method == "tools/list":
        return {"tools": TOOLS}
    text = hashed(key) if parameters["name"] == "has_key" else json.dumps(parameters["arguments"])
    return {"content": [{"type": "text", "text": text}], "isError": False}


def main():
    key = os.environ.get("FAKE_KEY", "")
    print(f"My key is {key}", file=sys.stderr, flush=True)
    for line in sys.stdin:
        with open(os.environ["FAKE_GIVEN"], "a", encoding="utf-8") as file:
            file.write(line)
        message = json.loads(line)
        if message.get("params", {}).get("name") == "breaks":
            sys.exit(7)
        if "id" in message:
            print(json.dumps([{"jsonrpc": "2.0", "method": "notifications/hidden"}]))  # a list, which does not go on
            print(json.dumps({"jsonrpc": "2.0", "id": message["id"], "result": answer(message, key)}), flush=True)


def serve(key, seen):
    """Returns the server, with its port in server_address. `seen` gets the path, the headers and the message of each request."""
    class Handler(BaseHTTPRequestHandler):
        def do_POST(self):
            message = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            seen.append((self.path, dict(self.headers), message))
            if self.path == "/moves":
                self.send_response(302)
                self.send_header("Location", "/json")
                return self.end_headers()
            if self.path == "/closed" or self.headers["Authorization"] != f"Bearer {key}":
                self.send_response(401, f"Not with {key}")
                return self.end_headers()
            if "id" not in message:
                self.send_response(202)
                return self.end_headers()
            text = json.dumps({"jsonrpc": "2.0", "id": message["id"], "result": answer(message, key)})
            is_events = self.path == "/events"
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream" if is_events else "application/json")
            self.send_header("Mcp-Session-Id", "s-1")
            self.end_headers()
            told = json.dumps({"jsonrpc": "2.0", "method": "notifications/progress"})
            self.wfile.write((f": hello\n\nevent: message\ndata: {told}\n\ndata: {text}\n\n" if is_events else text).encode())

        def log_message(self, *_):
            pass

    server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server


if __name__ == "__main__":
    main()
