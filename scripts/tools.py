"""Finds the programs that the scripts use."""
import os
from pathlib import Path
import shutil
import sys

ROOT = Path(__file__).resolve().parent.parent
TOOLS = ROOT / ".tools/lint"
ZIG = "0.15.2"


def find_zig():
    """The variable ZIG, the one of PATH, or the one that WinGet installed."""
    if found := os.environ.get("ZIG") or shutil.which("zig"):
        return found
    packages = Path(os.environ.get("LOCALAPPDATA", ROOT)) / "Microsoft/WinGet/Packages"
    for found in packages.glob(f"zig.zig*/zig-*-{ZIG}/zig.exe"):
        return str(found)
    sys.exit(f"Zig {ZIG} was not found. Install it with: winget install zig.zig --version {ZIG}")


def tool(name):
    """A tool of scripts/requirements-lint.txt. The program itself, because the start of a Python wrapper costs more than its work."""
    for folder in (TOOLS, Path(sys.prefix)):
        for pattern in (f"**/data/bin/{name}*", f"Scripts/{name}.exe", f"bin/{name}"):
            for found in folder.glob(pattern):
                if found.is_file() and found.stem == name:
                    return str(found)
    if found := shutil.which(name):
        return found
    sys.exit(f"{name} was not found. Run: python scripts/setup.py")
