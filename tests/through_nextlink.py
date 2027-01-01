"""The true nextlink for one PC of a test, with somebody at it who asks it for more than the host does. Each line that the test writes to
orders.jsonl in the folder of FAKE_NEXTLINK goes to it as an order, and what it says is in said.jsonl too. NEXTLINK is the program.
"""
import os
from pathlib import Path
import subprocess
import sys
import threading
import time

ROOM = Path(os.environ["FAKE_NEXTLINK"])
link = subprocess.Popen([os.environ["NEXTLINK"], *sys.argv[1:]], stdin=subprocess.PIPE, stdout=subprocess.PIPE, creationflags=subprocess.CREATE_NO_WINDOW)
lock = threading.Lock()


def order(line):
    with lock:
        link.stdin.write(line)
        link.stdin.flush()


def from_host():
    for line in sys.stdin.buffer:
        order(line)
    link.stdin.close()


def from_test():
    done = 0
    while True:
        text = (ROOM / "orders.jsonl").read_bytes()[done:] if (ROOM / "orders.jsonl").exists() else b""
        for line in text[: text.rfind(b"\n") + 1].splitlines(keepends=True):
            done += len(line)
            order(line)
        time.sleep(0.02)


for work in (from_host, from_test):
    threading.Thread(target=work, daemon=True).start()
with open(ROOM / "said.jsonl", "ab") as said:
    for line in link.stdout:
        said.write(line)
        said.flush()
        sys.stdout.buffer.write(line)
        sys.stdout.buffer.flush()
os._exit(link.wait())
