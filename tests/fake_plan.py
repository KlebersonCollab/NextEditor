"""Stands for Kimi Code, for Grok and for the npm that installs them, by the name of its copy: kimi.py, grok.py or npm.py.

FAKE_PLAN is a folder: npm puts the program there, unless there is a file "no-npm", and `login` puts "<name>-in" there, which is what the
question about the login looks at. Each start adds its arguments to "<name>-asked". A conversation goes to FAKE_PLAN_AGENT.
"""
import os
from pathlib import Path
import runpy
import shutil
import sys

PACKAGES = {"@moonshot-ai/kimi-code": "kimi.py", "@xai-official/grok": "grok.py"}


def main():
    place, name, arguments = Path(os.environ["FAKE_PLAN"]), Path(sys.argv[0]).stem, sys.argv[1:]
    with (place / f"{name}-asked").open("a", encoding="utf-8") as file:
        file.write(" ".join(arguments) + "\n")
    is_in = place / f"{name}-in"
    if name == "npm":
        if (place / "no-npm").exists():
            return 1
        shutil.copyfile(__file__, place / PACKAGES[arguments[-1]])
    elif arguments[0] == "login":
        is_in.touch()
    elif arguments == ["provider", "list"]:
        print("managed:kimi-code  kimi  3 models" if is_in.exists() else "No providers configured.")
    elif arguments == ["models"]:
        print("You are logged in with grok.com." if is_in.exists() else "You are not authenticated.")
    else:
        runpy.run_path(os.environ["FAKE_PLAN_AGENT"], run_name="__main__")
    return 0


if __name__ == "__main__":
    sys.exit(main())
