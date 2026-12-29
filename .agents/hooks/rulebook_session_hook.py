"""Antigravity lifecycle hook adapter for Rulebook session journaling.

Translates Antigravity's camelCase protojson hook payloads into the Claude Code
snake_case format expected by @hivehub/rulebook's `hook-main.js session`, and
maps any response back to strict Antigravity protojson so unknown keys never
cause deserialization errors.
"""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys

EVENT_MAP = {
    "SessionStart": "SessionStart",
    "PreInvocation": "UserPromptSubmit",
    "PostToolUse": "PostToolUse",
    "Stop": "Stop",
}


def find_hook_main(cwd: str = "") -> str | None:
    env_path = os.environ.get("RULEBOOK_HOOK_MAIN", "")
    if env_path and os.path.isfile(env_path):
        return env_path

    rel = os.path.join("@hivehub", "rulebook", "dist", "cli", "hook-main.js")
    candidates: list[str] = []

    if cwd:
        candidates.append(os.path.join(cwd, "node_modules", rel))

    npm_bin = shutil.which("npm")
    if npm_bin:
        try:
            done = subprocess.run(
                [npm_bin, "root", "-g"],
                capture_output=True,
                text=True,
                timeout=4,
            )
            global_root = done.stdout.strip()
            if global_root:
                candidates.append(os.path.join(global_root, rel))
        except Exception:
            pass

    for env_key, subparts in (
        ("APPDATA", ("npm", "node_modules")),
        ("NVM_SYMLINK", ("node_modules",)),
        ("HOME", (".npm-global", "lib", "node_modules")),
    ):
        base = os.environ.get(env_key, "")
        if base:
            candidates.append(os.path.join(base, *subparts, rel))

    for path in candidates:
        if os.path.isfile(path):
            return path
    return None


def translate_payload(payload: dict) -> tuple[str, dict | None]:
    agy_event = payload.get("hookEventName") or ""
    rb_event = EVENT_MAP.get(agy_event)
    if not rb_event:
        return agy_event, None

    if agy_event == "PreInvocation" and payload.get("invocationNum", 0) != 0:
        return agy_event, None

    cwd = payload.get("cwd") or ""
    if not cwd:
        workspaces = payload.get("workspacePaths") or []
        if isinstance(workspaces, list) and workspaces:
            cwd = workspaces[0]

    adapted: dict = {
        "session_id": payload.get("conversationId") or "",
        "hook_event_name": rb_event,
        "cwd": cwd,
        "transcript_path": payload.get("transcriptPath") or "",
    }

    if agy_event == "PreInvocation":
        adapted["prompt"] = payload.get("lastUserInput") or ""
    elif agy_event == "PostToolUse":
        tool_call = payload.get("toolCall") or {}
        tool_name = tool_call.get("name") or ""
        adapted["tool_name"] = "AskUserQuestion" if tool_name == "ask_question" else tool_name
        adapted["tool_input"] = tool_call.get("args") or {}
    elif agy_event == "Stop":
        adapted["stop_hook_active"] = bool(payload.get("continuationActive", False))
        adapted["reason"] = payload.get("terminationReason") or ""

    return agy_event, adapted


def format_output(agy_event: str, stdout: str) -> dict:
    if agy_event == "Stop":
        return {"decision": "allow"}
    if agy_event == "PostToolUse":
        return {}

    raw = stdout.strip()
    if not raw:
        return {}

    message = ""
    for line in raw.splitlines():
        try:
            obj = json.loads(line)
        except json.JSONDecodeError:
            continue
        if isinstance(obj, dict):
            sys_msg = obj.get("systemMessage")
            if isinstance(sys_msg, str) and sys_msg:
                message = sys_msg
                break
            hook_out = obj.get("hookSpecificOutput")
            if isinstance(hook_out, dict):
                ctx = hook_out.get("additionalContext")
                if isinstance(ctx, str) and ctx:
                    message = ctx
                    break

    if message and agy_event in ("SessionStart", "PreInvocation"):
        return {
            "injectSteps": [
                {
                    "systemMessage": {
                        "systemMessage": message,
                    }
                }
            ]
        }
    return {}


def main() -> int:
    raw = sys.stdin.read()
    if not raw.strip():
        return 0

    try:
        payload = json.loads(raw)
    except json.JSONDecodeError:
        return 0

    if not isinstance(payload, dict):
        return 0

    agy_event, adapted = translate_payload(payload)
    if adapted is None:
        if agy_event == "Stop":
            print(json.dumps({"decision": "allow"}))
        else:
            print("{}")
        return 0

    node = shutil.which("node")
    hook_main = find_hook_main(adapted.get("cwd", ""))
    if not node or not hook_main:
        if agy_event == "Stop":
            print(json.dumps({"decision": "allow"}))
        else:
            print("{}")
        return 0

    try:
        done = subprocess.run(
            [node, hook_main, "session"],
            input=json.dumps(adapted).encode("utf-8"),
            capture_output=True,
            timeout=8,
        )
        stdout = done.stdout.decode("utf-8", errors="replace")
    except Exception:
        stdout = ""

    print(json.dumps(format_output(agy_event, stdout)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
