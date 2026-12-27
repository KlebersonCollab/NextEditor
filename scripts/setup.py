"""Prepares a computer to work on the editor: the tools of the lint in .tools, and the hooks of git.

    python scripts/setup.py
"""
import os
import subprocess
import sys

from tools import ROOT, TOOLS, ZIG, find_zig


def main():
    if not TOOLS.is_dir():
        subprocess.run([sys.executable, "-m", "venv", str(TOOLS)], check=True)
    python = TOOLS / ("Scripts/python.exe" if os.name == "nt" else "bin/python")
    subprocess.run([str(python), "-m", "pip", "install", "--quiet", "--disable-pip-version-check", "-r", str(ROOT / "scripts/requirements-lint.txt")], check=True)
    subprocess.run(["git", "config", "--local", "core.hooksPath", ".githooks"], cwd=ROOT, check=True)
    version = subprocess.run([find_zig(), "version"], capture_output=True, encoding="utf-8", check=True).stdout.strip()
    if version != ZIG:
        sys.exit(f"Zig {ZIG} builds the editor, and this one is {version}")
    print("Ready. 'zig build' makes the editor, and 'python scripts/gate.py' runs every check")


if __name__ == "__main__":
    sys.exit(main())
