"""Writes the licenses of what nextlink.exe is made of: each crate of link/Cargo.lock that it uses, with its version and its text.

    python scripts/link_licenses.py <folder>

`zig build release` runs it, so the text is always that of the lock file. It asks cargo, downloads nothing, and fails when a crate has
no text. docs/specs/release.md.
"""
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

LINK = Path(__file__).resolve().parents[1] / "link"
TARGET = "x86_64-pc-windows-msvc"
ITS_NAME = re.compile(r"(licen[sc]e|copying|copyright|notice|unlicense)([-_. ].*)?", re.IGNORECASE)
CODE = {".rs", ".py", ".toml", ".c", ".h"}
APACHE = "Apache-2.0"


class NoText(Exception):
    """A license that cannot be given, with the reason for the person."""


def ask(*command):
    try:
        done = subprocess.run(command, cwd=LINK, capture_output=True, encoding="utf-8")
    except FileNotFoundError:
        raise NoText("nextlink.exe is in Rust, and there is no cargo here: https://rustup.rs") from None
    if done.returncode:
        raise NoText(f"{done.stderr.strip()}\n\nIf a crate is not here: cargo fetch --locked --target {TARGET}, in {LINK}")
    return done.stdout


def used(metadata, program="nextlink"):
    """The packages of others that the program is made of, with those that only help to build it."""
    packages = {package["id"]: package for package in metadata["packages"]}
    needs = {node["id"]: node["deps"] for node in metadata["resolve"]["nodes"]}
    found, left = set(), [next(name for name, package in packages.items() if package["name"] == program)]
    while left:
        if (one := left.pop()) not in found:
            found.add(one)
            left += [need["pkg"] for need in needs[one] if any(kind["kind"] != "dev" for kind in need["dep_kinds"])]
    return sorted((packages[name] for name in found if packages[name]["source"]), key=lambda package: (package["name"], package["version"]))


def read(file):
    """The text, without what makes two copies of one license different and says nothing."""
    data = file.read_bytes()
    try:
        text = data.decode("utf-8-sig")
    except UnicodeDecodeError:
        text = data.decode("cp1252")
    return "\n".join(line.rstrip() for line in text.splitlines()).strip("\n")


def texts(package, apache):
    """What the makers wrote, or the text of Apache-2.0 when they give none and let us choose it."""
    folder = Path(package["manifest_path"]).parent
    files = {file for file in folder.rglob("*") if file.is_file() and file.suffix.lower() not in CODE and ITS_NAME.fullmatch(file.name)}
    if package["license_file"]:
        files.add(folder / package["license_file"])
    if found := [text for file in sorted(files) if (text := read(file))]:
        return found
    if APACHE in re.split(r" OR |\s*/\s*", package["license"] or ""):
        return [apache]
    raise NoText(f"{package['name']} {package['version']} has no text of its license, {package['license']}. Look at it, and say here what goes with the installer")


def whole(packages, apache):
    """The file: first all crates, then each text once, under the crates that have it."""
    with_text = {}
    for package in packages:
        for text in dict.fromkeys(texts(package, apache)):
            with_text.setdefault(text, []).append(f"{package['name']} {package['version']}")
    line = "=" * 100
    parts = ["nextlink.exe, which connects the computers of a team, is made with these crates of others. Under the list are their licenses.",
             "\n".join(f"{package['name']} {package['version']}: {package['license'] or 'see its text'}" for package in packages)]
    parts += [f"{line}\n{', '.join(crates)}\n{line}\n\n{text}" for text, crates in with_text.items()]
    return "\n\n".join(parts) + "\n"


def main(folder):
    rust = Path(ask("rustc", "--print", "sysroot").strip()) / "share/doc/rust"
    metadata = json.loads(ask("cargo", "metadata", "--locked", "--offline", "--format-version", "1", "--filter-platform", TARGET))
    text = whole(used(metadata), read(rust / "licenses/Apache-2.0.txt"))
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "nextlink.txt").write_text(text, encoding="utf-8", newline="\n")
    shutil.copyfile(rust / "COPYRIGHT-library.html", folder / "nextlink-rust.html")  # the library of Rust itself, which is in it too


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    try:
        main(Path(sys.argv[1]))
    except (NoText, OSError) as problem:
        sys.exit(f"The licenses of nextlink.exe: {problem}")
