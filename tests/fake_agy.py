"""Minimal fake Antigravity ACP stdio server for NextEditor E2E tests.

Speaks the subset of ACP JSON-RPC 2.0 used by src/agent/agy_link.cpp.
Supports:
  fake_agy.py acp --stdio
"""

from __future__ import annotations

import json
import sys


def emit(obj: dict) -> None:
    sys.stdout.write(json.dumps(obj) + "\n")
    sys.stdout.flush()


def notify(session_id: str, update: dict) -> None:
    emit(
        {
            "jsonrpc": "2.0",
            "method": "session/update",
            "params": {"sessionId": session_id, "update": update},
        }
    )


def main() -> int:
    session_id = "fake-session-001"
    current_mode = "default"
    current_model = "fake-model-a"
    pending_prompt_id = None
    received_methods: list[str] = []

    for raw in sys.stdin:
        raw = raw.strip()
        if not raw:
            continue
        try:
            msg = json.loads(raw)
        except json.JSONDecodeError:
            continue

        method = msg.get("method")
        rpc_id = msg.get("id")
        params = msg.get("params") or {}

        if method:
            received_methods.append(method)

        if method == "initialize":
            emit(
                {
                    "jsonrpc": "2.0",
                    "id": rpc_id,
                    "result": {
                        "protocolVersion": 1,
                        "agentInfo": {"name": "fake-agy", "version": "1.0"},
                    },
                }
            )
            continue

        if method in ("session/new", "session/load"):
            if method == "session/load" and params.get("sessionId"):
                session_id = params["sessionId"]
            emit(
                {
                    "jsonrpc": "2.0",
                    "id": rpc_id,
                    "result": {
                        "sessionId": session_id,
                        "models": {
                            "currentModelId": current_model,
                            "availableModels": [
                                {"modelId": "fake-model-a", "name": "Fake Model A"},
                                {"modelId": "fake-model-b", "name": "Fake Model B"},
                            ],
                        },
                        "modes": {
                            "currentModeId": current_mode,
                            "availableModes": [
                                {"id": "default", "name": "Default", "description": "Ask first"},
                                {"id": "accept-edits", "name": "Accept edits", "description": "Auto edit"},
                                {"id": "plan", "name": "Plan", "description": "Plan only"},
                            ],
                        },
                    },
                }
            )
            notify(
                session_id,
                {
                    "sessionUpdate": "available_commands_update",
                    "availableCommands": [
                        {"name": "review", "description": "Review changes", "input": {"hint": "[file]"}},
                    ],
                },
            )
            continue

        if method == "session/set_model":
            current_model = params.get("modelId") or current_model
            emit({"jsonrpc": "2.0", "id": rpc_id, "result": {}})
            continue

        if method == "session/set_mode":
            current_mode = params.get("modeId") or current_mode
            notify(session_id, {"sessionUpdate": "current_mode_update", "currentModeId": current_mode})
            emit({"jsonrpc": "2.0", "id": rpc_id, "result": {}})
            continue

        if method == "session/set_config_option":
            emit({"jsonrpc": "2.0", "id": rpc_id, "result": {}})
            continue

        if method == "session/cancel":
            if pending_prompt_id is not None:
                emit(
                    {
                        "jsonrpc": "2.0",
                        "id": pending_prompt_id,
                        "result": {"stopReason": "cancelled"},
                    }
                )
                pending_prompt_id = None
            continue

        if method == "session/prompt":
            pending_prompt_id = rpc_id
            notify(session_id, {"sessionUpdate": "session_info_update", "title": "Fake ACP Chat"})
            notify(
                session_id,
                {
                    "sessionUpdate": "agent_thought_chunk",
                    "content": {"type": "text", "text": "Thinking..."},
                },
            )
            notify(
                session_id,
                {
                    "sessionUpdate": "agent_message_chunk",
                    "content": {"type": "text", "text": "Checking file."},
                },
            )
            notify(
                session_id,
                {
                    "sessionUpdate": "tool_call",
                    "toolCallId": "tc-1",
                    "title": "Edit",
                    "rawInput": {"file_path": "main.cpp"},
                },
            )
            emit(
                {
                    "jsonrpc": "2.0",
                    "id": 9001,
                    "method": "session/request_permission",
                    "params": {
                        "sessionId": session_id,
                        "reason": "Need edit approval",
                        "toolCall": {
                            "toolCallId": "tc-1",
                            "title": "Edit",
                            "rawInput": {"file_path": "main.cpp"},
                        },
                        "options": [
                            {"optionId": "allow_once_id", "kind": "allow_once", "name": "Allow once"},
                            {"optionId": "allow_always_id", "kind": "allow_always", "name": "Always allow"},
                            {"optionId": "reject_once_id", "kind": "reject_once", "name": "Deny"},
                        ],
                    },
                }
            )
            continue

        # Response to session/request_permission
        if rpc_id == 9001 and "result" in msg:
            outcome = (msg.get("result") or {}).get("outcome") or {}
            option_id = outcome.get("optionId", "")
            failed = option_id == "reject_once_id" or outcome.get("outcome") == "cancelled"
            notify(
                session_id,
                {
                    "sessionUpdate": "tool_call_update",
                    "toolCallId": "tc-1",
                    "status": "failed" if failed else "completed",
                    "content": [{"type": "text", "text": "denied" if failed else f"ok:{option_id}"}],
                },
            )
            notify(
                session_id,
                {
                    "sessionUpdate": "usage_update",
                    "usage": {
                        "inputTokens": 120,
                        "cachedInputTokens": 30,
                        "outputTokens": 45,
                        "thoughtTokens": 15,
                        "totalTokens": 165,
                        "maxTokens": 100000,
                    },
                },
            )
            notify(
                session_id,
                {
                    "sessionUpdate": "agent_message_chunk",
                    "content": {"type": "text", "text": " Done."},
                },
            )
            if pending_prompt_id is not None:
                emit(
                    {
                        "jsonrpc": "2.0",
                        "id": pending_prompt_id,
                        "result": {
                            "stopReason": "end_turn",
                            "usage": {
                                "inputTokens": 120,
                                "outputTokens": 45,
                                "totalTokens": 165,
                                "maxTokens": 100000,
                            },
                            "_meta": {"antigravity": {"receivedMethods": received_methods}},
                        },
                    }
                )
                pending_prompt_id = None
            continue

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
