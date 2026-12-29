"""Antigravity PreToolUse guard: protect rulebook task scaffolding.

Mirrors .claude/hooks/protect-task-scaffolding.sh using Antigravity's
camelCase protojson PreToolUse contract.

Rule: `.rulebook/tasks/<id>/proposal.md` and `.metadata.json` must be created
by `rulebook_task` (MCP) or `rulebook task create`, never by hand. Editing
them once the task exists is allowed.
"""

from __future__ import annotations

import json
import os
import re
import sys

TASK_FILE_RE = re.compile(r"(?:^|/)\.rulebook/tasks/[^/]+/(?:proposal\.md|\.metadata\.json)$")


def main() -> int:
    raw = sys.stdin.read()
    if not raw.strip():
        return 0

    try:
        payload = json.loads(raw)
    except json.JSONDecodeError:
        return 0

    tool_call = payload.get("toolCall") or {}
    args = tool_call.get("args") or {}
    path = args.get("Path") or args.get("path") or ""
    if not isinstance(path, str) or not path:
        return 0

    normalized = path.replace("\\", "/")
    if TASK_FILE_RE.search(normalized) and not os.path.isfile(path):
        print(
            json.dumps(
                {
                    "decision": "deny",
                    "reason": (
                        "Tasks are created with their content (why, what, items) via "
                        "rulebook_task (MCP) or `rulebook task create`, not by hand. "
                        "Once the task exists, editing its files is allowed."
                    ),
                }
            )
        )

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
