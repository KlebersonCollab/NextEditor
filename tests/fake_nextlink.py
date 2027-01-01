"""Stands for nextlink in the tests of the host: it speaks the lines of link/README.md and connects with nothing.

FAKE_NEXTLINK names its folder. There it writes each order that it gets to got.jsonl, and each start with its command line. The test
writes what else it has to do to orders.jsonl, one object in each line:
  {"say": {...}}                 says this line
  {"fall": true}                 ends at once, as a program that broke
  {"answers": {"<do>": [...]}}   says these lines to an order from now on, and not its usual ones. An empty list is silence,
                                 and null brings the usual ones back
  {"do": "fetch", ...}           does what it usually does for this order of the host, such as one that got silence
  {"change": {"change": ...}}    what an owner on another computer did. The key "me" is the one of this computer
The list of the network is in list.json, so it is there after a start too. The fake checks no right and no signature of the list.
For the records of assets it has signatures of its own: see sign.

wires.json has the folders of other ones by the ids of their computers: what is sent to these comes out there, while they run.
"""
import _winapi
import hashlib
import json
import msvcrt
import os
from pathlib import Path
import sys
import threading
import time

ROOM = Path(os.environ["FAKE_NEXTLINK"])
LIST = ROOM / "list.json"
NETWORK, LETTERS, WRONG = "ab" * 32, "K7QM-4TZP-9XWD-2HNC", "wrong password"
answers, kept, lock = {}, {}, threading.RLock()
me = ""


def put(line):
    with lock:
        sys.stdout.write(json.dumps(line, ensure_ascii=False) + "\n")
        sys.stdout.flush()


def say(what, /, **fields):
    put({"is": what, **fields})


def add(name, order):
    """One more line of a file that stays open: 20 thousand offers would open it as often, which took longer than all that is tested."""
    with lock:
        if name not in kept:
            kept[name] = open(ROOM / name, "a", encoding="utf-8")
        kept[name].write(json.dumps(order, ensure_ascii=False) + "\n")
        kept[name].flush()


def note(order):
    add("got.jsonl", order)


def known():
    return json.loads(LIST.read_text(encoding="utf-8")) if LIST.exists() else None


def change(what, **fields):
    """One more change in the list, as the door gives it, and the lines that say so."""
    now = known() or {"network": NETWORK, "number": 0, "persons": []}
    now["number"] += 1
    persons = now["persons"]
    if what in ("make", "add"):
        pc = {"id": fields["key"], "pc": fields["pc"], "number": now["number"]}
        if person := next((each for each in persons if each["person"] == fields["person"]), None):
            person["pcs"].append(pc)
        else:
            persons.append({"person": fields["person"], "name": fields["name"], "role": "owner" if what == "make" else "member", "pcs": [pc]})
    elif what == "remove":
        for person in persons:
            person["pcs"] = [pc for pc in person["pcs"] if pc["id"] != fields["key"]]
        now["persons"] = [person for person in persons if person["pcs"]]
    elif what in ("second", "not-second"):
        next(each for each in persons if each["person"] == fields["person"])["role"] = "second" if what == "second" else "member"
    elif what == "takes-over":
        by = fields.get("by", me)
        now["persons"] = [{**each, "role": "owner" if any(pc["id"] == by for pc in each["pcs"]) else each["role"]} for each in persons if each["role"] != "owner"]
    LIST.write_text(json.dumps(now), encoding="utf-8")
    members([{"number": now["number"], "change": what, "by": me, "time": int(time.time()), **fields}])


def members(changes=()):
    now = known() or {"network": NETWORK, "number": 0, "persons": []}
    mine = next((each["person"] for each in now["persons"] if any(pc["id"] == me for pc in each["pcs"])), None)
    say("members", **now, me=mine, **({"changes": list(changes)} if changes else {}))


def sign(key, record):
    """Stands for the signature of these bytes by this computer."""
    return hashlib.sha256((key + record).encode()).hexdigest() * 2


def send(order):
    wires = ROOM / "wires.json"
    if to := json.loads(wires.read_text(encoding="utf-8")).get(order["to"]) if wires.exists() else None:
        with open(Path(to) / f"wire-{me}.jsonl", "a", encoding="utf-8") as file:
            file.write(json.dumps({"say": {"is": "came", "id": me, "line": order["line"]}}) + "\n")


def read(path):
    """Opened as the true one does, so that the host may hold the file meanwhile."""
    handle = _winapi.CreateFile(str(path), _winapi.GENERIC_READ, 7, 0, _winapi.OPEN_EXISTING, 0, 0)  # 7: others may read, write and delete
    with open(msvcrt.open_osfhandle(handle, os.O_RDONLY), "rb") as file:
        return file.read()


def offer(order):
    """offers.jsonl has what this one may give, for the fakes of the other computers."""
    add("offers.jsonl", order)


def offered(room, file):
    """Where that computer has this file for this one. The last order of each path counts, and one without `to` is for all."""
    places = {}
    if (room / "offers.jsonl").exists():
        for line in (room / "offers.jsonl").read_text(encoding="utf-8").splitlines():
            if (order := json.loads(line))["file"] == file:
                places[order["path"]] = order["do"] == "offer" and me in order.get("to", [me])
    return [path for path, is_offered in places.items() if is_offered]


def fetch(order):
    """From the older file when it is the same, or whole from the first one that has it."""
    file, part, wires = order["file"], order["part"], json.loads((ROOM / "wires.json").read_text(encoding="utf-8"))
    places = [(None, order["old"])] if "old" in order else []
    for pc in order["from"]:
        places += [(pc, path) for path in offered(Path(wires[pc]), file)]
    for pc, path in places:
        try:
            data = read(path)
        except OSError:
            continue
        if hashlib.sha256(data).hexdigest() == file:
            if len(data) != order["size"]:
                return say("failed", what="fetch", file=file, part=part, why="not-this-size")
            Path(part).write_bytes(data)
            say("piece-count", file=file, part=part, have=1, of=1)
            offer({"do": "offer", "file": file, "path": part, **{key: order[key] for key in ("to",) if key in order}})
            return say("whole", file=file, part=part, size=len(data), had=int(pc is None), **{"from": {pc: 1} if pc else {}})
        if pc:
            say("gone", file=file, id=pc)
    return say("failed", what="fetch", file=file, part=part, why="nobody-has-it")


def usual(order):
    do = order["do"]
    if do == "send":
        send(order)
    elif do in ("offer", "withdraw"):
        offer(order)
    elif do == "fetch":
        fetch(order)
    elif do == "stop":
        say("failed", what="fetch", file=order["file"], part=order["part"], why="stopped")
    elif do == "sign-records":
        say("signed-records", batch=order["batch"], signs=[sign(me, each) for each in order["records"]])
    elif do == "check-records":
        say("checked-records", batch=order["batch"], good=[each["sign"] == sign(each["key"], each["bytes"]) for each in order["records"]])
    elif do == "hash":
        try:
            content = read(order["path"])
            say("hashed", path=order["path"], file=hashlib.sha256(content).hexdigest(), size=len(content))
        except OSError as why:
            say("failed", what="hash", path=order["path"], why=str(why))
    elif do == "open":
        say("is-open", id=me, port=order.get("port") or 41000, version="fake", protocol=1)
        say("relay", on=True)
        say("door", on=True)
    elif do == "make":
        if order["password"] == WRONG:
            say("failed", what="make", why="wrong-password")
        else:
            change("make", key=me, person=order["person"], name=order["name"], pc=order["pc"])
            say("made")
    elif do == "members":
        members()
    elif do == "new-code":
        say("code", letters=LETTERS)
    elif do == "stop-code":
        say("no-code")
    elif do == "answer":
        if "person" in order:
            change("add", key="cd" * 32, person=order["person"], name="Bia", pc="STUDIO-02")
        say("answered", knock=order["knock"], yes="person" in order)
    elif do == "change":
        change(order["change"], **{key: value for key, value in order.items() if key not in ("do", "change")})
        say("changed")
    elif do == "enter":
        say("knocked", knock="0c" * 16, number="418205", network=NETWORK, relay="https://relay.example.com", by="ef" * 32, name="Rui")


def files():
    return [ROOM / "orders.jsonl", *ROOM.glob("wire-*.jsonl")]


def obey(done):
    """Reads what the test wants, after these bytes of each file."""
    def read(file, done):
        """The whole lines after these bytes, and where they end."""
        if not file.exists():
            return [], done
        with open(file, "rb") as text:
            text.seek(done)
            new = text.read()
        whole = new.rfind(b"\n") + 1
        return new[:whole].split(b"\n")[:-1], done + whole

    while True:
        orders = []
        for file in files():
            lines, done[file] = read(file, done.get(file, 0))
            orders += map(json.loads, lines)
        for order in orders:
            if "say" in order:
                put(order["say"])
            if "do" in order:
                usual(order)
            if "fall" in order:
                os._exit(1)
            if "change" in order:
                what = order["change"].pop("change")
                change(what, **{key: me if value == "me" and key != "person" else value for key, value in order["change"].items()})
            for do, lines in order.get("answers", {}).items():
                answers.pop(do, None) if lines is None else answers.update({do: lines})
        time.sleep(0.02)


# Before anybody can know that it runs: what the test wants after that would be taken for what was wanted from the one before
done = {file: file.stat().st_size for file in files() if file.exists()}
note({"started": os.getpid(), "line": sys.argv})
if (ROOM / "falls").exists():  # each start breaks at once
    sys.exit(1)
if (ROOM / "answers.json").exists():  # from the start on
    answers.update(json.loads((ROOM / "answers.json").read_text(encoding="utf-8")))
threading.Thread(target=obey, args=(done,), daemon=True).start()
for text in sys.stdin:
    asked = json.loads(text)
    note(asked)
    if asked["do"] == "open":
        me = hashlib.sha256(asked["key"].encode()).hexdigest()
    for reply in answers.get(asked["do"], ()):
        put(reply)
    if asked["do"] not in answers:
        usual(asked)
