"""The version of the extension of Chrome, which goes up with every change of its files.

    python scripts/extension_version.py        raises the last number, when the files changed

Chrome shows this version, and it is how a person knows which files are there. scripts/extension.sum has the version and the sum of the files it was given to,
and scripts/lint.py refuses files with another sum.
"""
from collections.abc import Iterator
import hashlib
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parent.parent
VERSION = re.compile(rb'("version": ")(\d+(?:\.\d+)*)(")')


def sum_of(folder):
    """Of all the files, without the version and with the same line ends on every computer."""
    total = hashlib.sha256()
    for file in sorted((file for file in folder.rglob("*") if file.is_file()), key=lambda file: file.relative_to(folder).as_posix()):
        raw = file.read_bytes()
        if file.suffix != ".png":
            raw = raw.replace(b"\r\n", b"\n")
        if file == folder / "manifest.json":
            raw = VERSION.sub(rb"\1\3", raw)
        total.update(f"{file.relative_to(folder).as_posix()} {len(raw)}\n".encode() + raw)
    return total.hexdigest()


def problems(root=ROOT) -> Iterator[str]:
    folder = root / "extension"
    version = json.loads((folder / "manifest.json").read_text(encoding="utf-8"))["version"]
    if (root / "scripts/extension.sum").read_text(encoding="utf-8").split() != [version, sum_of(folder)]:
        yield f"extension/manifest.json: the extension changed and its version is still {version}. Raise it: python scripts/extension_version.py"


def raise_version(root=ROOT):
    """Returns the version, which is a new one only when the files are not those of the last one."""
    manifest, kept = root / "extension/manifest.json", root / "scripts/extension.sum"
    raw = manifest.read_bytes()
    version, sum_now = VERSION.search(raw)[2].decode(), sum_of(manifest.parent)
    last, known = kept.read_text(encoding="utf-8").split()
    if sum_now != known:
        *first, end = last.split(".")
        version = ".".join([*first, str(int(end) + 1)])
        manifest.write_bytes(VERSION.sub(rb"\g<1>" + version.encode() + rb"\3", raw, count=1))
        kept.write_text(f"{version} {sum_now}\n", encoding="utf-8", newline="\n")
    return version


if __name__ == "__main__":
    print(raise_version())
