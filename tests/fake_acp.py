"""Fake generic Agent Client Protocol (ACP) CLI for NextEditor tests.

Speaks ACP v1 JSON-RPC 2.0 over stdio using `configOptions` (the schema used by OpenCode,
Gemini, Kimi, and other standard ACP agents).
"""
import json
import os
import sys


def send(obj):
    sys.stdout.write(json.dumps(obj) + "\n")
    sys.stdout.flush()


def notify_update(session_id, update):
    send({"jsonrpc": "2.0", "method": "session/update", "params": {"sessionId": session_id, "update": update}})


def main():
    session_id = "acp-ses-1"
    pending_prompt_id = None
    pending_text = ""

    for raw in sys.stdin:
        line = raw.strip()
        if not line:
            continue
        try:
            msg = json.loads(line)
        except json.JSONDecodeError:
            continue

        method = msg.get("method", "")
        msg_id = msg.get("id")
        params = msg.get("params") or {}

        # Response to our session/request_permission
        if not method and msg_id is not None and pending_prompt_id is not None:
            outcome = ((msg.get("result") or {}).get("outcome") or {}).get("outcome", "cancelled")
            if outcome == "selected":
                notify_update(session_id, {"sessionUpdate": "tool_call_update", "toolCallId": "acp-tc-1", "status": "completed", "content": [{"type": "text", "text": "ok"}]})
                notify_update(session_id, {"sessionUpdate": "agent_message_chunk", "content": {"type": "text", "text": "ACP Done."}})
            else:
                notify_update(session_id, {"sessionUpdate": "tool_call_update", "toolCallId": "acp-tc-1", "status": "failed", "content": [{"type": "text", "text": "denied"}]})
                notify_update(session_id, {"sessionUpdate": "agent_message_chunk", "content": {"type": "text", "text": "ACP Refused."}})
            send({"jsonrpc": "2.0", "id": pending_prompt_id, "result": {"stopReason": "end_turn"}})
            pending_prompt_id = None
            continue

        if method == "initialize":
            send({
                "jsonrpc": "2.0",
                "id": msg_id,
                "result": {
                    "protocolVersion": 1,
                    "agentCapabilities": {"loadSession": True},
                    "agentInfo": {"name": "FakeACP", "version": "1.0"},
                },
            })
        elif method in ("session/new", "session/load"):
            if params.get("sessionId"):
                session_id = params["sessionId"]
            send({
                "jsonrpc": "2.0",
                "id": msg_id,
                "result": {
                    "sessionId": session_id,
                    "configOptions": [
                        {
                            "id": "model",
                            "name": "Model",
                            "category": "model",
                            "type": "select",
                            "currentValue": "acp/fast",
                            "options": [
                                {"value": "acp/fast", "name": "ACP Fast"},
                                {"value": "acp/pro", "name": "ACP Pro"},
                            ],
                        },
                        {
                            "id": "mode",
                            "name": "Session Mode",
                            "category": "mode",
                            "type": "select",
                            "currentValue": "build",
                            "options": [
                                {"value": "build", "name": "Build", "description": "Default build mode"},
                                {"value": "plan", "name": "Plan", "description": "Read-only planning mode"},
                            ],
                        },
                    ],
                },
            })
            notify_update(session_id, {
                "sessionUpdate": "available_commands_update",
                "availableCommands": [{"name": "review", "description": "Review changes"}],
            })
        elif method in ("session/set_config_option", "session/set_model", "session/set_mode"):
            send({"jsonrpc": "2.0", "id": msg_id, "result": {}})
        elif method == "session/cancel":
            if pending_prompt_id is not None:
                send({"jsonrpc": "2.0", "id": pending_prompt_id, "result": {"stopReason": "cancelled"}})
                pending_prompt_id = None
        elif method == "session/prompt":
            blocks = params.get("prompt") or []
            pending_text = "\n".join(b.get("text", "") for b in blocks if isinstance(b, dict) and b.get("type") == "text")
            if "ask_perm" in pending_text:
                pending_prompt_id = msg_id
                notify_update(session_id, {"sessionUpdate": "tool_call", "toolCallId": "acp-tc-1", "title": "Bash", "rawInput": {"command": "echo hi"}})
                send({
                    "jsonrpc": "2.0",
                    "id": 9001,
                    "method": "session/request_permission",
                    "params": {
                        "sessionId": session_id,
                        "toolCall": {"toolCallId": "acp-tc-1", "title": "Bash", "rawInput": {"command": "echo hi"}},
                        "options": [
                            {"optionId": "allow_once", "kind": "allow_once", "name": "Allow"},
                            {"optionId": "reject_once", "kind": "reject_once", "name": "Reject"},
                        ],
                    },
                })
                continue

            notify_update(session_id, {"sessionUpdate": "agent_thought_chunk", "content": {"type": "text", "text": "Thinking via ACP."}})
            if "show_env" in pending_text:
                reply = f"ENV={os.environ.get('OPENCODE_CONFIG_DIR', '')}"
            elif "[Conversation handoff from" in pending_text:
                reply = f"HANDOFF_OK: {pending_text.splitlines()[0]}"
            else:
                reply = f"ACP reply: {pending_text.strip()}"
            notify_update(session_id, {"sessionUpdate": "agent_message_chunk", "content": {"type": "text", "text": reply}})
            send({"jsonrpc": "2.0", "id": msg_id, "result": {"stopReason": "end_turn"}})


if __name__ == "__main__":
    main()
