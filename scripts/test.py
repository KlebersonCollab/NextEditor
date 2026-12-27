"""Runs the tests in parallel, one process for each class:

    python scripts/test.py                    all of them
    python scripts/test.py session update     only tests/test_session.py and tests/test_update.py

Build first (zig build). NEXTEDITOR_PROGRAM names another build.
"""
import ast
from concurrent.futures import ThreadPoolExecutor, as_completed
import os
from pathlib import Path
import re
import subprocess
import sys
import time

TESTS = Path(__file__).resolve().parent.parent / "tests"
LONGEST = 300  # seconds for one class
AT_ONCE = max(2, min(8, (os.cpu_count() or 4) // 2))


def classes(names):
    """The classes with tests of these files, such as test_session.SessionTest."""
    files = [TESTS / f"test_{name}.py" for name in names] or sorted(TESTS.glob("test_*.py"))
    for file in files:
        for item in ast.parse(file.read_text(encoding="utf-8")).body:
            if isinstance(item, ast.ClassDef) and any(isinstance(each, ast.FunctionDef) and each.name.startswith("test_") for each in item.body):
                yield f"{file.stem}.{item.name}"


def run(name):
    start = time.monotonic()
    try:
        done = subprocess.run([sys.executable, "-X", "utf8", "-B", "-m", "unittest", name], cwd=TESTS, capture_output=True, encoding="utf-8", errors="replace", timeout=LONGEST)
        code, said = done.returncode, done.stdout + done.stderr
    except subprocess.TimeoutExpired as late:
        code, said = 1, f"{name} did not end in {LONGEST} seconds\n{late.stderr or ''}"
    return name, code, said, time.monotonic() - start


def main():
    failed, count, start = [], 0, time.monotonic()
    with ThreadPoolExecutor(AT_ONCE) as pool:
        for work in as_completed([pool.submit(run, name) for name in classes(sys.argv[1:])]):
            name, code, said, seconds = work.result()
            tests = int((re.search(r"Ran (\d+) test", said) or [0, 0])[1])
            skipped = re.search(r"skipped=(\d+)", said)
            count += tests
            print(f"{'FAILED' if code else 'ok':7}{name}: {tests} tests in {seconds:.0f} s{f', {skipped[1]} skipped' if skipped else ''}", flush=True)
            if code:
                failed.append(name)
                print(said, flush=True)
    print(f"{count} tests in {time.monotonic() - start:.0f} s, " + (f"failed: {', '.join(failed)}" if failed else "all passed"))
    return 1 if failed or not count else 0


if __name__ == "__main__":
    sys.exit(main())
