"""Stands for an SSH server such as GitHub in the checks of the SSH keys: enough of the protocol for the ssh of Git to log in with a
key and run git-receive-pack. It speaks over its input and output, as the ProxyCommand of ssh, so nothing uses the network.

    python fake_ssh_server.py <public key that may log in> <file for the key of the server> <folder of git.exe>
"""
import base64
import hashlib
import hmac
import os
from pathlib import Path
import shlex
import struct
import subprocess
import sys
import threading

from cryptography.hazmat.primitives.asymmetric.ed25519 import (
    Ed25519PrivateKey,
    Ed25519PublicKey,
)
from cryptography.hazmat.primitives.asymmetric.x25519 import (
    X25519PrivateKey,
    X25519PublicKey,
)
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat

VERSION = b"SSH-2.0-FakeServer"
WINDOW, PACKET = 1 << 30, 32768


def text(data):
    return struct.pack(">I", len(data)) + data


def number(value):
    return text(value.to_bytes(value.bit_length() // 8 + 1, "big"))


class Fields:
    def __init__(self, data):
        self.data, self.at = data, 0

    def take(self, size):
        self.at += size
        return self.data[self.at - size:self.at]

    def word(self):
        return struct.unpack(">I", self.take(4))[0]

    def text(self):
        return self.take(self.word())


def read(size):
    data = b""
    while len(data) < size:
        more = os.read(0, size - len(data))
        if not more:
            sys.exit(0)
        data += more
    return data


def write(data):
    while data:
        data = data[os.write(1, data):]


class Wire:
    """The packets of SSH, in the clear until the keys are there."""

    def __init__(self):
        self.reader = self.writer = None
        self.read_key = self.write_key = b""
        self.received = self.sent = 0
        self.lock = threading.Lock()

    def receive(self):
        block = 16 if self.reader else 8
        first = read(block)
        if self.reader:
            first = self.reader.update(first)
        size = struct.unpack(">I", first[:4])[0]
        rest = read(size + 4 - block)
        if self.reader:
            rest = self.reader.update(rest)
            assert read(32) == hmac.digest(self.read_key, struct.pack(">I", self.received) + first + rest, "sha256")
        self.received += 1
        packet = first + rest
        return packet[5:4 + size - packet[4]]

    def send(self, payload):
        with self.lock:
            block = 16 if self.writer else 8
            padding = block - (len(payload) + 5) % block
            padding += block if padding < 4 else 0
            packet = struct.pack(">IB", len(payload) + padding + 1, padding) + payload + bytes(padding)
            check = hmac.digest(self.write_key, struct.pack(">I", self.sent) + packet, "sha256") if self.writer else b""
            write((self.writer.update(packet) if self.writer else packet) + check)
            self.sent += 1


def own_key(file):
    if not file.exists():
        file.write_bytes(os.urandom(32))
    return Ed25519PrivateKey.from_private_bytes(file.read_bytes())


def agree(wire, host_key):
    """The versions and the keys of the connection. Returns the id of the session."""
    write(VERSION + b"\r\n")
    client = b""
    while not client.endswith(b"\n"):
        client += read(1)
    names = [b"curve25519-sha256", b"ssh-ed25519", *[b"aes128-ctr"] * 2, *[b"hmac-sha2-256"] * 2, *[b"none"] * 2, b"", b""]
    ours = b"\x14" + os.urandom(16) + b"".join(map(text, names)) + bytes(5)
    wire.send(ours)
    theirs = wire.receive()
    point = Fields(wire.receive()[1:]).text()
    secret = X25519PrivateKey.generate()
    public = secret.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw)
    shared = number(int.from_bytes(secret.exchange(X25519PublicKey.from_public_bytes(point)), "big"))
    host = text(b"ssh-ed25519") + text(host_key.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw))
    session = hashlib.sha256(b"".join(map(text, (client.strip(), VERSION, theirs, ours, host, point, public))) + shared).digest()
    wire.send(b"\x1f" + text(host) + text(public) + text(text(b"ssh-ed25519") + text(host_key.sign(session))))
    wire.send(b"\x15")
    assert wire.receive() == b"\x15"

    def key(letter, size):
        return hashlib.sha256(shared + session + letter + session).digest()[:size]

    wire.reader = Cipher(algorithms.AES(key(b"C", 16)), modes.CTR(key(b"A", 16))).decryptor()
    wire.writer = Cipher(algorithms.AES(key(b"D", 16)), modes.CTR(key(b"B", 16))).encryptor()
    wire.read_key, wire.write_key = key(b"E", 32), key(b"F", 32)
    return session


def log_in(wire, session, allowed):
    """Only the key that is allowed gets in, and only after it signed."""
    assert Fields(wire.receive()[1:]).text() == b"ssh-userauth"
    wire.send(b"\x06" + text(b"ssh-userauth"))
    while True:
        packet = wire.receive()
        fields = Fields(packet[1:])
        fields.text(), fields.text()
        if fields.text() == b"publickey":
            signs, algorithm, blob = fields.take(1) == b"\x01", fields.text(), fields.text()
            if blob == allowed and not signs:
                wire.send(b"\x3c" + text(algorithm) + text(blob))
                continue
            if blob == allowed:
                signed = text(session) + packet[:1 + fields.at]
                signature, parts = Fields(fields.text()), Fields(allowed)
                signature.text(), parts.text()
                Ed25519PublicKey.from_public_bytes(parts.text()).verify(signature.text(), signed)
                return wire.send(b"\x34")
        wire.send(b"\x33" + text(b"publickey") + b"\x00")


def answer(wire, channel, program):
    while data := program.stdout.read1(PACKET // 2):
        wire.send(struct.pack(">BI", 94, channel) + text(data))
    code = program.wait()
    wire.send(struct.pack(">BI", 98, channel) + text(b"exit-status") + b"\x00" + struct.pack(">I", code))
    wire.send(struct.pack(">BI", 96, channel))
    wire.send(struct.pack(">BI", 97, channel))


def serve(wire, tools):
    """One channel with one command, as git push asks for it."""
    program = channel = None
    while True:
        packet = wire.receive()
        kind, fields = packet[0], Fields(packet[1:])
        if kind == 90:  # open a channel
            fields.text()
            channel = fields.word()
            wire.send(struct.pack(">BIIII", 91, channel, 0, WINDOW, PACKET))
        elif kind == 98:  # a request in the channel
            fields.word()
            name, wants_answer = fields.text(), fields.take(1) == b"\x01"
            if wants_answer:
                wire.send(struct.pack(">BI", 99, channel))
            if name == b"exec":
                verb, folder = shlex.split(fields.text().decode())
                assert verb in ("git-receive-pack", "git-upload-pack")
                program = subprocess.Popen([str(tools / "git.exe"), verb[4:], folder], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
                threading.Thread(target=answer, args=(wire, channel, program), daemon=True).start()
        elif kind == 94:  # data
            fields.word()
            program.stdin.write(fields.text())
            program.stdin.flush()
        elif kind == 96 and program:  # the client has no more to say
            program.stdin.close()
        elif kind in (1, 97):
            return
        elif kind == 80:  # a global request
            fields.text()
            if fields.take(1) == b"\x01":
                wire.send(b"\x52")


def main():
    allowed = base64.b64decode(Path(sys.argv[1]).read_text(encoding="utf-8").split()[1])
    wire = Wire()
    session = agree(wire, own_key(Path(sys.argv[2])))
    log_in(wire, session, allowed)
    serve(wire, Path(sys.argv[3]))


if __name__ == "__main__":
    if sys.platform == "win32":
        import msvcrt
        msvcrt.setmode(0, os.O_BINARY), msvcrt.setmode(1, os.O_BINARY)
    main()
