"""Antigravity PreToolUse guard: block OS-level schedulers.

Mirrors the OS-scheduler `permissions.deny` rules from .claude/settings.json
using Antigravity's camelCase protojson PreToolUse contract.
"""

from __future__ import annotations

import json
import re
import sys

BLOCKED_COMMAND_RE = re.compile(
    r"(?i)(?:"
    r"\bcrontab\b"
    r"|\b(?:at|batch)\s+"
    r"|\bsystemctl\b[^\n]*\.timer\b"
    r"|\bsystemd-run\b[^\n]*--on-"
    r"|\blaunchctl\s+(?:load|bootstrap|enable|submit|kickstart)\b"
    r"|\bschtasks\b"
    r"|\b(?:Register|New|Set|Enable)-ScheduledTask\b"
    r"|\bRegister-ScheduledJob\b"
    r")"
)

BLOCKED_PATH_RE = re.compile(
    r"(?i)(?:"
    r"^/etc/crontab$"
    r"|^/etc/cron"
    r"|^/etc/anacrontab$"
    r"|^/var/spool/cron/"
    r"|/LaunchAgents/[^/]+\.plist$"
    r"|/LaunchDaemons/[^/]+\.plist$"
    r"|^/etc/systemd/.*\.timer$"
    r"|^/usr/lib/systemd/.*\.timer$"
    r"|/\.config/systemd/user/.*\.timer$"
    r")"
)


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

    command = args.get("CommandLine") or args.get("command") or ""
    if isinstance(command, str) and command and BLOCKED_COMMAND_RE.search(command):
        print(
            json.dumps(
                {
                    "decision": "deny",
                    "reason": "OS-level schedulers (cron, systemd timers, launchd, schtasks) are forbidden; scheduling lives in the app.",
                }
            )
        )
        return 0

    path = args.get("Path") or args.get("path") or ""
    if isinstance(path, str) and path:
        normalized = path.replace("\\", "/")
        if BLOCKED_PATH_RE.search(normalized):
            print(
                json.dumps(
                    {
                        "decision": "deny",
                        "reason": "Editing OS scheduler configuration files is forbidden; scheduling lives in the app.",
                    }
                )
            )

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
