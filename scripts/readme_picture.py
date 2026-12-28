"""Makes the picture of the editor in the README: docs/images/editor.png.

Build first (zig build), then: python scripts/readme_picture.py
NEXTEDITOR_PROGRAM names another build. The editor is hidden. The project, the conversation and the account are invented
and live in zig-out/readme: nothing of the person who runs it is in the picture.

The same file stands for Claude Code: started with arguments it is the program of tests/fake_claude.py, with the story below.
"""
import json
from pathlib import Path
import shutil
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parent.parent
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "tests"))
import editor  # noqa: E402 - found through the line above
import fake_claude  # noqa: E402

PLACE = ROOT / "zig-out/readme"
PROJECT, STORE, HOME = PLACE / "demo/tidewatch", PLACE / "demo/store", PLACE / "demo/home"
PICTURE = ROOT / "docs/images/editor.png"

TITLE = "High tide shows one hour late"
QUESTION = "The chart shows high water one hour late in summer. Find out why and fix it."
FOLLOW_UP = "Will saved forecasts need a migration?"
REPLY = "No. They are saved in **UTC** and that stays as it is. Only the way they are shown changes, so old forecasts come out right too."
MODEL = {"value": "claude-sonnet-5-6", "displayName": "Sonnet 5.6", "description": "For the daily work", "supportedEffortLevels": ["low", "medium", "high"], "supportsAutoMode": True}
THOUGHT = "The times are stored in UTC and the chart adds the offset of the station. Where does that offset come from?"
ANSWER = """Found it: the offset of each station was **read once, in January**, so it never knew about summer time.

```ts
export function localTime(at: Date, zone: string) {
  return new Intl.DateTimeFormat("en-GB", {
    timeZone: zone,
    timeStyle: "short",
  }).format(at);
}
```

| Station | Before | Now |
| --- | --- | --- |
| Porto Azul | 15:42 | 14:42 |
| Cape Wren | 09:18 | 08:18 |
| Sandpiper Bay | 21:05 | 20:05 |

Six agents are finishing the rest: the nights when the clocks change, the API, the chart, the tests, the docs and a review of it all."""

# What each agent does: its name, its type, what it was asked, its tokens (new, from the cache, written) and its steps.
# A step is a sentence, or a tool with its input and its result. Without a result the agent is still at it.
AGENTS = [
    ("tide-model", "general-purpose", "Cover the nights when clocks change", (18400, 61000, 3900), [
        "Two nights of the year have 23 and 25 hours. I check both.",
        ("Grep", {"pattern": "utcOffset", "path": "src"}, "src/stations.ts:14\nsrc/api/routes.ts:22"),
        ("Read", {"file_path": "src/forecast/tides.ts"}, None)]),
    ("api-routes", "backend-developer", "Send the time zone from the API", (9600, 38000, 2100), [
        "The route still sends a number of hours.",
        ("Edit", {"file_path": "src/api/routes.ts", "old_string": "offset: station.utcOffset,", "new_string": "zone: station.zone,"}, "done")]),
    ("chart-ui", "frontend-developer", "Draw the axis in station time", (27100, 84000, 6400), [
        "The labels of the axis are built in two places.",
        ("Read", {"file_path": "src/ui/TideChart.tsx"}, None)]),
    ("test-runner", "tester", "Run the suite", (6200, 22000, 850), [
        ("Bash", {"command": "npm test -- tides", "description": "Runs the tide tests"}, None)]),
    ("docs-writer", "documentation-writer", "Note the time zones", (8800, 29000, 1700), [
        ("Read", {"file_path": "docs/stations.md"}, None)]),
    ("reviewer", "code-reviewer", "Review the change", (14300, 52000, 1200), [
        ("Bash", {"command": "git diff --stat", "description": "Reads the change"}, None)]),
]

# The invented project: what is committed, and then what was changed or is new.
FILES = {
    ".gitignore": "node_modules/\ndist/\n",
    "README.md": "# Tidewatch\n\nTide forecasts for small harbours.\n",
    "package.json": '{\n  "name": "tidewatch",\n  "private": true,\n  "scripts": { "test": "vitest run", "dev": "tsx src/api/server.ts" }\n}\n',
    "tsconfig.json": '{ "compilerOptions": { "strict": true } }\n',
    "docs/stations.md": "# Stations\n",
    "src/stations.ts": "export interface Station {\n  id: string;\n  zone: string;\n}\n",
    "src/api/routes.ts": "export const routes = [];\n",
    "src/api/server.ts": "export const port = 4040;\n",
    "src/forecast/surf.ts": "export const swell = 1.2;\n",
    "src/forecast/tides.ts": "export const tides = [];\n",
    "src/ui/TideChart.tsx": "export function TideChart() {\n  return null;\n}\n",
    "tests/tides.test.ts": "import { test } from 'vitest';\n",
}
CHANGED = {
    "src/forecast/tides.ts": """import { Station } from "../stations";

// One tide repeats every 12 h 25 min.
const PERIOD = 12.42 * 60 * 60 * 1000;

export interface HighWater {
  at: Date;
  height: number; // metres
  local: string;
}

/** The next high waters of a station. */
export function highWaters(
  station: Station,
  from: Date,
  count = 4,
): HighWater[] {
  const first = nextPeak(station, from);
  return Array.from({ length: count }, (_, i) => {
    const at = new Date(first + i * PERIOD);
    const local = localTime(at, station.zone);
    const height = heightAt(station, at);
    return { at, height, local };
  });
}

export function localTime(at: Date, zone: string) {
  return new Intl.DateTimeFormat("en-GB", {
    timeZone: zone,
    timeStyle: "short",
  }).format(at);
}

function nextPeak(station: Station, from: Date) {
  const since = from.getTime() - station.epoch;
  const cycles = Math.ceil(since / PERIOD);
  return station.epoch + cycles * PERIOD;
}

function heightAt(station: Station, at: Date) {
  const days = at.getTime() / 86_400_000;
  // Spring tides follow the moon: 14.8 days.
  const spring = Math.cos((2 * Math.PI * days) / 14.8);
  const share = (1 + spring) / 2;
  return station.mean + station.range * share;
}
""",
    "src/api/routes.ts": "export const routes = [{ path: '/tides' }];\n",
    "src/ui/TideChart.tsx": "export function TideChart() {\n  return <svg />;\n}\n",
    "src/forecast/cache.ts": "export const cache = new Map();\n",
}


SEND = fake_claude.send


def send(message):
    """The answer of the story was longer than the two lines that tests/fake_claude.py counts."""
    event = message.get("event") or {}
    if use := event.get("usage") or (event.get("message") or {}).get("usage"):
        use.update(input_tokens=12, cache_creation_input_tokens=9800, cache_read_input_tokens=34200, output_tokens=2600)
    SEND(message)


class Agent(fake_claude.Agent):
    """An agent of the story, which goes on working until the editor closes."""
    def run(self):
        _, _, _, (new, cached, written), steps = self.order["story"]
        for number, step in enumerate(steps):
            time.sleep(0.15)
            use = {"id": f"msg_{self.task}_{number}", "input_tokens": 2, "cache_creation_input_tokens": new // len(steps), "cache_read_input_tokens": cached // len(steps), "output_tokens": written // len(steps)}
            if isinstance(step, str):
                self.message("assistant", [{"type": "text", "text": step}], **use)
                continue
            name, given, result = step
            tool = f"toolu_{time.time_ns()}"
            self.message("assistant", [{"type": "tool_use", "id": tool, "name": name, "input": given}], **use)
            self.tell("task_progress", description=name, last_tool_name=name, usage={"total_tokens": new, "tool_uses": number + 1, "duration_ms": 10})
            if result is not None:
                self.message("user", [{"type": "tool_result", "tool_use_id": tool, "is_error": False, "content": result}])
        self.is_stopped.wait(120)


class Claude(fake_claude.Claude):
    def script_of(self, messages):
        self.told = ""
        texts = [part.get("text") for message in messages for part in message["message"]["content"]]
        return "nothing", "reply" if FOLLOW_UP in texts else "story"

    def on_generate_session_title(self, _):
        self.transcript.name("ai-title", "aiTitle", TITLE)
        return {"title": TITLE}

    def step(self, opened, line):
        if line == "reply":
            return self.say(REPLY)
        self.say(THOUGHT, "thinking")
        self.use("Grep", {"pattern": "utcOffset|timeZone", "path": "src", "answer": "src/stations.ts\nsrc/api/routes.ts"}, False, False)
        self.use("Edit", {"file_path": "src/forecast/tides.ts", "old_string": "return format(at, station.utcOffset);", "new_string": "return localTime(at, station.zone);", "answer": "done"}, False, False)
        for story in AGENTS:
            self.start(story)
        self.rest(2)
        self.say(ANSWER)

    def start(self, story):
        name, kind, asked = story[:3]
        tool, told = f"toolu_{time.time_ns()}", {"name": name, "description": asked, "subagent_type": kind, "prompt": asked + "."}
        self.answer([{"type": "tool_use", "id": tool, "name": "Agent", "input": told}])
        agent = Agent(self, tool, {"name": name, "story": story})
        self.agents[agent.task] = agent
        agent.tell("task_started", description=asked, task_type="local_agent", subagent_type=kind, prompt=told["prompt"], is_backgrounded=True)
        self.tell_result(tool, "It works in the background.", {"isAsync": True, "status": "async_launched", "agentId": agent.task, "description": asked})
        agent.start()
        self.rest(0.8)


def write(folder, files):
    for name, text in files.items():
        file = folder / name
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text(text, encoding="utf-8", newline="\n")


def prepare():
    """The invented project with its history in git, the account and the store of the editor, all new."""
    editor.remove(PLACE / "demo")
    write(PROJECT, FILES)

    def git(*words):
        subprocess.run(["git", "-C", str(PROJECT), "-c", "user.name=Robin Vale", "-c", "user.email=robin@example.com", "-c", "core.autocrlf=false",
                        "-c", "commit.gpgsign=false", "-c", "core.hooksPath=no-hooks", *words], check=True, capture_output=True)

    git("init", "--initial-branch=main")
    git("add", "--all")
    git("commit", "--message=First forecast")
    write(PROJECT, CHANGED)
    account = HOME / ".claude"
    write(account, {"fake.json": json.dumps({"in": True, "email": "robin@example.com", "used": 0.42, "week": 0.18})})
    write(STORE, {"assistant.json": json.dumps({"accounts": [{"name": "Personal", "folder": account.as_posix(), "on": True}], "account": account.as_posix()})})


def make():
    prepare()
    shot = PLACE / "editor.png"
    shot.unlink(missing_ok=True)
    options = ["--settings", str(STORE), "--claude", str(Path(__file__).resolve()), "--accounts", str(HOME), "--size", "2400x1350", "--scale", "1.4"]
    for setting in ("agent.cpu-limit=0", "agent.memory-limit=0", "agent.program-limit=0", "code.text-size=13", f"agent.model={MODEL['value']}"):
        options += ["--set", setting]
    steps = sys.modules[__name__].STEPS
    states = editor.play(*steps, f"shot {shot}", "wait 10", "state", "names", folder=PROJECT, extra=options, seconds=120)
    (PLACE / "state.json").write_text(json.dumps(states, indent=1), encoding="utf-8")
    PICTURE.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(shot, PICTURE)
    print(f"{PICTURE} ({PICTURE.stat().st_size // 1024} kB), made with {editor.PROGRAM}")


STEPS = (
    "open src/api/routes.ts", "open src/ui/TideChart.tsx", "open src/forecast/tides.ts", "wait 10",
    "run agent.focus", "wait 10",
    f"type {QUESTION}", "key enter",
    'until "agentAnswering":false', "wait 20",
    "drag 465 700 415 700", "wait 10",  # the edge of the side bar
    'drag "##workbench/##group-edge" 1265 700', "wait 20",
    "run agent.focus", "wait 10", f"type {FOLLOW_UP}", "key enter", 'until "agentLast":"No.', 'until "agentAnswering":false', "wait 30",
    "drag 2150 770 2150 645", "move 1200 700", "wait 120",  # the mouse away, so that no line stays lit  # the line between the agents and their steps
)


if __name__ == "__main__":
    if len(sys.argv) == 1:
        make()
    else:
        for stream in (sys.stdin, sys.stdout, sys.stderr):
            stream.reconfigure(encoding="utf-8")
        fake_claude.send = send
        fake_claude.MODELS.insert(1, MODEL)
        if sys.argv[1] == "auth":
            fake_claude.authenticate(sys.argv[2])
        else:
            Claude().run()
