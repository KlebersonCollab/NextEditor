"""The table of models: which model an agent begins with, by the kind of its work, and a stronger one for work that failed twice.

Claude Code runs this before it starts an agent, before it sends a message to one and when one ends its turn, because the editor gives
it as a hook, with
nexteditor_model.py <count|on> <file of the counts> <kind=model>... [judge=on]
With "count" it only writes down what it would have done. With "on" it also answers with the model of the table, and only when it is a
smaller one than the agent would get, because auto mode checks each changed call again. A call that names a model, a type that fixes one,
and everything in doubt stay as they are. The words of the task are looked at here and are not kept: a line of the counts has the
kind of work, the models, the id of the call and how the agent ended. It asks no model, except the small one for decisions when the
person turned that on, and when it fails the call goes on as it was.
"""
from datetime import UTC, datetime
import json
import os
from pathlib import Path
import re
import sys
from threading import Thread
import time

FAMILIES = ("haiku", "sonnet", "opus", "fable")  # by the price, the smallest first
FREE_TYPES = ("", "general-purpose", "claude", "Explore")  # of Claude Code itself, without a model of their own
KINDS = ("search", "docs", "mechanical", "tests")  # a task with two of them counts as the last
TAIL = 512 * 1024  # of a conversation, to find the model of its last answer
LONGEST_WAIT = 0.5  # seconds for the answer that has the call
FIRST = 600  # letters of the order that say what it is about
FAILURES = 2  # of the same work, and then a stronger model begins it again
LONGEST_BRIEF, LONGEST_ERROR, LONGEST_WORDS, MOST_FILES = 4000, 1500, 800, 20  # letters of what the stronger one is told
LONGEST_DECISION = 1.0  # seconds for the answer of the small model
PAUSE = 3600  # seconds without a question after one that nobody answered, because each can put a notice on the screen
SURE = 0.8


def words(text):
    return re.compile(rf"\b(?:{text})\b", re.IGNORECASE)


# In English and in Portuguese: what is written in another language keeps its model. One of these keeps it, whatever else the task is.
HARD = words(r"architect\w*|design\w*|secure\w*|security|vulnerab\w*|review\w*|audit\w*|risk\w*|debug\w*|diagn[oó]s\w*|investig\w*|root cause|races?|deadlocks?|crash\w*|leaks?|migra\w*|decid\w*|plan|why|"
             r"arquitet\w*|seguran\w*|revis\w*|riscos?|causa raiz|depura\w*|vazamentos?|planej\w*|plano|por que")
HARD_ORDER = words(r"architecture|security|vulnerab\w*|root cause|race conditions?|deadlocks?|passwords?|payments?|arquitetura|segurança|causa raiz|senhas?|pagamentos?")
BUILDS = words(r"implement\w*|build|develop\w*|refactor\w*|rewrite|redesign\w*|port|integrate\w*|integration|features?|optimi[sz]e|constru\w*|desenvolv\w*|refator\w*|reescrev\w*|integra\w*|funcionalidades?|otimiz\w*")
CHANGES = words(r"fix\w*|repair\w*|add|change|update|edit|write|create|remove|delete|replace|improve|make|"
                r"corrig\w*|consert\w*|adicion\w*|mudar|alterar|atualiz\w*|editar|escrever|criar|remover|apagar|trocar|melhorar|fazer")
PATTERNS = {
    "tests": words(r"tests?|testes?|test suite"),
    "docs": words(r"docs?|documentation|readme|changelog|release notes|typos?|documentação|documentar"),
    "mechanical": words(r"renam(?:e|ing)|reformat|sort (?:the )?(?:imports|includes)|bump (?:the )?versions?|renomear|reformatar"),
}
SEARCH = re.compile(r"\s*(?:find|search|locate|list|look up|read|summari[sz]e|research|collect|count|explore|map|"
                    r"buscar|procurar|encontrar|localizar|listar|ler|resumir|pesquisar|levantar|contar|explorar|mapear)\b", re.IGNORECASE)
NUMBER = re.compile(r"\s*r\d+[\w-]*\s*:")  # of the request in the journal of Rulebook, before the words
# An order to change something, in a task that is called a search.
ORDERED = re.compile(r"(?:^\s*|:\s*|\b(?:then|and|to|depois|e|para)\s+)(?:implement|fix|repair|edit|refactor|rewrite|rename|delete|"
                     r"implement[ae]r?|corrij[ae]|corrigir|consert[ae]r?|edit[ae]r?|refator[ae]r?|apague|apagar)\b", re.IGNORECASE)
FORBIDDEN = words(r"not|never|don't|without|não|nunca|sem")
# What is said to an agent, or of its work, when the work was not good.
BAD = words(r"fail\w*|broken|breaks|errors?|wrong|incorrect\w*|redo|(?:does not|doesn't|do not|don't|did not|didn't) (?:work|compile|build|pass)|"
            r"falh\w*|quebr\w*|erros?|errad\w*|incorret\w*|refaz\w*|refaça|não (?:funcion|compil|pass)\w*")
# Not "not finished": agents say that when they hand over because they are long, and that is no failure.
GAVE_UP = words(r"(?:could not|couldn't|unable to|was not able to|cannot) (?:finish|complete|fix|solve|repair|do it|make it)|still fail\w*|"
                r"não consegui (?:terminar|concluir|corrigir|resolver|consertar|fazer)|ainda falha\w*")
CHECKS = words(r"tests?|pytest|unittest|build|lint\w*|checks?|type-?check|tsc|vitest|jest|clippy|msbuild|ninja|make|cmake")
READERS = re.compile(r"\s*(?:grep|rg|ls|dir|cat|head|tail|sed|awk|find|git|cd|echo|wc|type|get-\w+|select-\w+)\b", re.IGNORECASE)
LINES = {
    "search": "Only looking for something or reading it, with no change",
    "docs": "Only documentation or texts",
    "mechanical": "Only a mechanical change, such as a new name in many files",
    "tests": "Only tests: to write, run or repair them",
}
MORE = "Something larger or harder than that"


def kinds_of(type, description, order):
    """The lines of the table that fit, with "rest" for what keeps its model. Two of them mean that a part of the task is in doubt."""
    description = NUMBER.sub("", description, count=1)
    if HARD.search(description) or HARD_ORDER.search(order[:FIRST]):
        return ["rest"]
    kinds = []
    for part in re.split(r"[,;+&]|\band\b|\bthen\b", description):
        if not part.strip():
            continue
        found = next((kind for kind, pattern in PATTERNS.items() if pattern.search(part)), None)
        if BUILDS.search(part):
            return ["rest"]
        if SEARCH.match(part) and not CHANGES.search(part):
            found = "search"
        if not found and (type != "Explore" or CHANGES.search(part)):
            found = "rest"
        kinds.append(found or "search")
    known = [kind for kind in kinds if kind != "rest"]
    kind = max(known, key=KINDS.index, default="search" if type == "Explore" and not kinds else "rest")
    if kind == "search" and any(ORDERED.search(each) and not FORBIDDEN.search(each) for each in re.split(r"[.;\n]", order)):
        return ["rest"]
    return [kind, "rest"] if known and len(known) < len(kinds) else [kind]


def family_of(model):
    return next((family for family in FAMILIES if family in str(model or "").lower()), None)


def answers_of(file):
    """The last answers in the file of a conversation, the newest first."""
    with file.open("rb") as lines:
        lines.seek(max(0, lines.seek(0, os.SEEK_END) - TAIL))
        for line in reversed(lines.read().split(b"\n")):
            if b'"assistant"' not in line:
                continue
            try:
                message = json.loads(line).get("message")
            except ValueError:  # the first can be a part of a line
                continue
            if isinstance(message, dict) and message.get("role") == "assistant" and family_of(message.get("model")):
                yield family_of(message["model"]), line


def model_of(asked):
    """The model of the conversation, or of the agent, that starts this one: it is the one that the new agent would get."""
    file, call, until = Path(asked["transcript_path"]), str(asked.get("tool_use_id", "")).encode(), time.monotonic() + LONGEST_WAIT
    if asked.get("agent_id"):
        file = file.with_suffix("") / "subagents" / f"agent-{asked['agent_id']}.jsonl"
    while True:
        try:
            model, line = next(answers_of(file), (None, b""))
        except OSError:
            model, line = None, b""
        # Claude Code writes the answer with this call a moment later. The one before it can be of another model, or there is none.
        if call in line or time.monotonic() > until:
            return model
        time.sleep(0.02)


def is_free(type, folder):
    """Whether an agent of this type takes the model of who starts it. False also for a type that is not found, such as one of a plugin."""
    account = Path(os.environ.get("CLAUDE_CONFIG_DIR") or Path.home() / ".claude")
    for place in (*(each / ".claude" for each in (folder, *folder.parents)), account):
        for file in sorted((place / "agents").rglob("*.md")):
            head = re.match(r"---\s*\n(.*?)\n---", file.read_text(encoding="utf-8-sig", errors="replace"), re.DOTALL)
            fields = dict(re.findall(r"^(name|model):[ \t]*[\"']?([^\"'\r\n]*)", head[1], re.MULTILINE)) if head else {}
            if fields.get("name", "").strip() == type:
                return fields.get("model", "").strip() in ("", "inherit")
    return type in FREE_TYPES


def stamp(before=0):
    return datetime.fromtimestamp(time.time() - before, UTC).strftime("%Y-%m-%dT%H:%M:%SZ")


def is_only(kind, description, folder):
    """Asks the small model for decisions if a task with a part in doubt is only of this kind. None when it does not say so in time."""
    import nexteditor_mcp  # only here, because it takes longer than all the rest
    host, said = nexteditor_mcp.Host(folder), []

    def ask():
        try:
            asked = {"questions": ["Which of these is all of the work of this task?"], "about": NUMBER.sub("", description, count=1).strip(), "options": [LINES[kind], MORE]}
            said.append(host.call("judge", asked)["answers"][0])
        except (nexteditor_mcp.nexteditor.EditorError, ValueError, KeyError, IndexError, TypeError):
            pass
    asking = Thread(target=ask, daemon=True)
    asking.start()
    asking.join(LONGEST_DECISION)
    return said[0].get("answer") == LINES[kind] and said[0].get("confidence", 0) >= SURE if said else None


def may_ask(table, counts):
    """Whether the person turned it on, the host is there, and the last question of the hour had an answer."""
    if table.get("judge") != "on" or any(line.get("decided") == "nothing" and line.get("time", "") > stamp(PAUSE) for line in counts):
        return False
    import nexteditor_mcp
    return nexteditor_mcp.Host(None).is_open()


def choose(asked, table, isOn, counts):
    """What is counted of this call, with the model of the table in "to" when it is a smaller one."""
    task = asked["tool_input"]
    type, description = str(task.get("subagent_type") or ""), str(task.get("description") or "")
    counted = {"time": stamp(), "call": asked.get("tool_use_id", "")}
    kind, *doubt = kinds_of(type, description, str(task.get("prompt") or ""))
    if task.get("model") or os.environ.get("CLAUDE_CODE_SUBAGENT_MODEL") or not is_free(type, Path(asked["cwd"])):
        return counted | {"kind": "named" if task.get("model") else "fixed", "work": "rest" if doubt else kind}
    now, to = model_of(asked), table.get(kind)
    isSmaller = to in FAMILIES and now and FAMILIES.index(to) < FAMILIES.index(now)
    if doubt:
        counted["doubt"] = kind
        isOnly = is_only(kind, description, asked["cwd"]) if isOn and isSmaller and may_ask(table, counts) else False
        if isOn and isSmaller and table.get("judge") == "on" and isOnly is not False:
            counted["decided"] = "only" if isOnly else "nothing"
        kind = kind if isOnly else "rest"
    counted |= {"kind": kind, "from": now or ""}
    return counted | ({"to": to} if isSmaller and kind != "rest" else {})


# ─── Work that failed ───────────────────────────────────────────────────────

def counted_in(file):
    """The last lines of the counts, the oldest first."""
    try:
        with open(file, "rb") as counts:
            counts.seek(max(0, counts.seek(0, os.SEEK_END) - TAIL))
            lines = counts.read().split(b"\n")
    except OSError:
        return []
    found = []
    for line in lines:
        try:
            each = json.loads(line)
        except ValueError:
            continue
        if isinstance(each, dict):
            found.append(each)
    return found


def agents_of(asked):
    """The agents of this conversation, the oldest first: what Claude Code keeps of each, with its file in "file"."""
    found = []
    for file in (Path(asked["transcript_path"]).with_suffix("") / "subagents").glob("agent-*.meta.json"):
        try:
            found.append((file.stat().st_mtime, json.loads(file.read_text(encoding="utf-8")) | {"id": file.name[6:-10], "file": file.with_name(file.name[:-10] + ".jsonl")}))
        except (OSError, ValueError, TypeError):  # it is being written
            continue
    return [agent for _, agent in sorted(found, key=lambda each: each[0])]


def name_of_work(description):
    return " ".join(re.findall(r"\w+", NUMBER.sub("", str(description or ""), count=1).lower()))


def records_of(file):
    """Every message in the file of an agent, the oldest first, as its role and the parts of its content."""
    with file.open(encoding="utf-8", errors="replace") as lines:
        for line in lines:
            try:
                message = json.loads(line).get("message")
            except (ValueError, AttributeError):
                continue
            if isinstance(message, dict):
                content = message.get("content")
                yield message.get("role"), [{"type": "text", "text": content}] if isinstance(content, str) else [part for part in content or [] if isinstance(part, dict)]


def is_check(command):
    return any(CHECKS.search(part) and not READERS.match(part) for part in re.split(r"&&|\|\||[;|\n]", command))


def text_of(content):
    return content if isinstance(content, str) else "\n".join(str(part.get("text", "")) for part in content or [] if isinstance(part, dict))


def look_at(file):
    """What an agent was asked, which files it changed, what its last failed check said in its last turn, and its last words."""
    order, files, error, said, commands = "", [], "", "", {}
    for role, parts in records_of(file):
        for part in parts:
            kind, given = part.get("type"), part.get("input") if isinstance(part.get("input"), dict) else {}
            if kind == "text" and role == "user":
                order, error = order or str(part.get("text", "")), ""  # a message begins a turn
            elif kind == "text":
                said = str(part.get("text", ""))
            elif kind == "tool_use" and part.get("name") == "SubagentHandback":
                said = str(given.get("message", ""))
            elif kind == "tool_use":
                if place := given.get("file_path") if part.get("name") in ("Edit", "MultiEdit", "Write", "NotebookEdit") else None:
                    files = [each for each in files if each != place] + [place]
                if is_check(str(given.get("command", ""))):
                    commands[part.get("id")] = str(given["command"])
            elif kind == "tool_result" and part.get("tool_use_id") in commands:
                text = text_of(part.get("content"))
                # Only what ran: a command that was refused says nothing about the work.
                error = f"{commands[part['tool_use_id']][:200]}\n{text}" if part.get("is_error") and text.startswith("Exit code") else ""
    return order, files, error, said


def stands_of(calls, counts):
    """How often the work of these calls failed since a stronger model has it, if one has it, and what was said of that already."""
    failures, isRaised, isTold = 0, False, False
    for line in counts:
        if line.get("call") not in calls:
            continue
        if line.get("raised"):
            failures, isRaised, isTold = 0, True, False
        failures += line.get("ended") == "failed" or bool(line.get("back"))
        isTold |= bool(line.get("told"))
    return failures, isRaised, isTold


def stronger_than(model, kind):
    """The next step up, which is never over Opus: more than that is for the person to choose."""
    return {"haiku": "sonnet" if kind == "search" else "opus", "sonnet": "opus"}.get(model)


class Again:
    """Work that comes back: a message to an agent that ended, or a new agent with the same task."""

    def __init__(self, asked, description, counts, agents, words):
        same = [agent for agent in agents if name_of_work(agent.get("description")) == name_of_work(description)] if name_of_work(description) else []
        self.calls = [agent.get("toolUseId") for agent in same]
        self.last = same[-1] if same else None
        self.new = []
        self.failures, self.isRaised, self.isTold, self.model, self.to = 0, False, False, None, None
        if not same:
            return
        ends = [line for line in counts if line.get("call") in self.calls and ("ended" in line or "back" in line or "kind" in line)]
        # A failed end counts already, and an agent that still works did not come back.
        if ends and ends[-1].get("ended") == "done" and BAD.search(words[:FIRST]):
            self.new = [{"time": stamp(), "call": ends[-1]["call"], "back": True}]
        self.failures, self.isRaised, self.isTold = stands_of(self.calls, [*counts, *self.new])
        if self.failures >= FAILURES or self.isRaised:
            self.model = next(answers_of(self.last["file"]), (None, b""))[0]
            kind = kinds_of(str(self.last.get("agentType") or ""), str(description), "")[0]
            self.to = None if self.isRaised else stronger_than(self.model, kind)

    def brief(self, prompt):
        """For the stronger model: what was asked, what was changed and what failed, and not the old conversation."""
        order, files, error, said = look_at(self.last["file"])
        parts = [prompt, f"[From the editor NextEditor] An agent with {self.model.title()} had this task and it failed {self.failures} times. Its changes are in the folder. Look at them and at the error first, and look for the cause."]
        if order and order[:FIRST] not in prompt:
            parts.append("What it was asked:\n" + order[:LONGEST_BRIEF])
        if files:
            parts.append("Files it changed: " + ", ".join(files[-MOST_FILES:]))
        if error:
            parts.append("The last check that failed:\n" + (error if len(error) <= LONGEST_ERROR else error[:200] + "\n...\n" + error[200 - LONGEST_ERROR:]))
        if said:
            parts.append("What it said at the end:\n" + said[:LONGEST_WORDS])
        return "\n\n".join(parts)


ASK_PERSON = "This work failed again with the stronger model. Do not begin it once more: tell the person what fails, and go on with what does not need it."


def before_agent(asked, table, isOn, counts):
    """The lines to count when an agent starts, and the answer to Claude Code."""
    task = asked["tool_input"]
    counted = choose(asked, table, isOn, counts)
    counted["changed"] = isOn and "to" in counted
    answer, lines = ({"updatedInput": task | {"model": counted["to"]}} if counted["changed"] else {}), [counted]
    bad = {line.get("call") for line in counts if line.get("ended") or line.get("back")}
    again = Again(asked, task.get("description"), counts, agents_of(asked), f"{task.get('description')} {task.get('prompt')}") if bad else None
    if not again or not (again.failures or again.isRaised):
        return lines, answer
    counted["of"] = next(line["call"] for line in [*counts, *again.new] if line.get("call") in again.calls)
    lines = [*again.new, counted]
    if again.failures >= FAILURES or again.isRaised:  # it was too hard for a small model, so it gets none again
        counted["changed"], answer = False, {}
        counted.pop("to", None)
        now = counted.get("from")
        if isOn and again.isRaised and now and again.model and FAMILIES.index(now) < FAMILIES.index(again.model):
            answer["updatedInput"] = task | {"model": again.model}
    if again.failures < FAILURES:
        return lines, answer
    if again.isRaised:
        if isOn and not again.isTold:
            counted["told"], answer["additionalContext"] = True, ASK_PERSON
        return lines, answer
    if not again.to:
        return lines, answer
    counted["up"] = again.to
    named = family_of(task.get("model"))
    if not isOn or counted["kind"] == "fixed" or (task.get("model") and (not named or FAMILIES.index(named) <= FAMILIES.index(again.model))):
        return lines, answer
    counted["raised"] = True
    return lines, {"updatedInput": task | {"model": task.get("model") or again.to, "prompt": again.brief(str(task.get("prompt") or ""))}}


def before_message(asked, isOn, counts):
    """The same for a message to an agent: its model cannot be changed, so the conversation is told once to begin a new one."""
    to, agents = asked["tool_input"].get("to"), agents_of(asked) if counts else []
    agent = next((each for each in reversed(agents) if to and to in (each["id"], each.get("name"))), None)
    if not agent:
        return [], {}
    again = Again(asked, agent.get("description"), counts, agents, text_of(asked["tool_input"].get("message")))
    isFree = not os.environ.get("CLAUDE_CODE_SUBAGENT_MODEL") and is_free(str(agent.get("agentType") or ""), Path(asked["cwd"]))
    if again.failures < FAILURES or again.isTold or not (again.to and isFree or again.isRaised):
        return again.new, {}
    lines = [*again.new, {"time": stamp(), "call": agent.get("toolUseId"), "told": True} | ({"up": again.to} if again.to else {})]
    if not isOn:
        return lines, {}
    if again.isRaised:
        return lines, {"additionalContext": ASK_PERSON}
    return lines, {"permissionDecision": "deny", "permissionDecisionReason": f"This work failed {again.failures} times with {again.model.title()}, and an agent keeps its model. Begin a new agent with the same description, \"{agent.get('description')}\", "
                   f"and without a model: it gets {again.to.title()}, and the editor adds the brief of before, the changed files and the error, so write only what is new. If this agent has to have it all the same, send the message again."}


def after_agent(asked):
    """How an agent ended its turn: failed when its last check did, or when it says so itself."""
    file = Path(asked["agent_transcript_path"])
    call = json.loads(file.with_suffix(".meta.json").read_text(encoding="utf-8")).get("toolUseId")
    _, _, error, said = look_at(file)
    return [{"time": stamp(), "call": call, "ended": "failed" if error or GAVE_UP.search(str(asked.get("last_assistant_message") or "") + "\n" + said) else "done"}] if call else []


def main(position, file, *lines):
    asked = json.loads(sys.stdin.buffer.read())
    table, isOn, answer = dict(line.lower().split("=", 1) for line in lines), position == "on", {}
    if asked.get("hook_event_name") == "SubagentStop":
        counted = after_agent(asked)
    elif asked.get("tool_name") == "SendMessage":
        counted, answer = before_message(asked, isOn, counted_in(file))
    else:
        counted, answer = before_agent(asked, table, isOn, counted_in(file))
    if answer:
        print(json.dumps({"hookSpecificOutput": {"hookEventName": "PreToolUse"} | answer}), flush=True)
    if counted:
        with open(file, "a", encoding="utf-8") as counts:
            counts.write("".join(json.dumps(each) + "\n" for each in counted))


if __name__ == "__main__":
    try:
        main(*sys.argv[1:])
    except (OSError, ValueError, KeyError, TypeError, AttributeError):  # the agent starts as it was asked
        pass
