"""Stands for a window of the editor in the tests of the host: it only says if a button was pressed there.

Each line of its input is the number of a press that the person made. It counts once, as in a true window. It prints "ready" when its
pipe is there, and "ok" when it has a number.
"""
import _winapi
import json
import msvcrt
import os
import sys
import threading

PIPE = rf"\\.\pipe\NextEditor-{os.getpid()}"
ALREADY_THERE, ALREADY_LEFT = 535, 232  # codes of Windows for a program that connected sooner, or went sooner
BOTH_WAYS, NO_OTHER_COMPUTER, PLACES, SIZE = 3, 8, 255, 1 << 16

pressed, lock = set(), threading.Lock()


def answer(request):
    if request["method"] != "service_press":
        return {"error": f"There is no operation {request['method']}"}
    with lock:
        press = request["parameters"]["press"]
        is_pressed = press in pressed
        pressed.discard(press)
    return {"result": {"isPressed": is_pressed}}


def serve(pipe):
    with open(msvcrt.open_osfhandle(pipe, 0), "r+b", buffering=0) as other:
        line = b""
        while block := other.read(SIZE):
            line += block
            if line.endswith(b"\n"):
                request, line = json.loads(line), b""
                other.write(json.dumps(answer(request)).encode() + b"\n")


def place():
    return _winapi.CreateNamedPipe(PIPE, BOTH_WAYS, NO_OTHER_COMPUTER, PLACES, SIZE, SIZE, 0, 0)


def listen(pipe):
    while True:
        try:
            _winapi.ConnectNamedPipe(pipe)
        except OSError as problem:
            if problem.winerror not in (ALREADY_THERE, ALREADY_LEFT):
                raise
        following = place()  # before the answer, or after a short request the pipe would not be there for a moment
        threading.Thread(target=serve, args=(pipe,), daemon=True).start()
        pipe = following


threading.Thread(target=listen, args=(place(),), daemon=True).start()
print("ready", flush=True)
for number in sys.stdin:
    with lock:
        pressed.add(number.strip())
    print("ok", flush=True)
