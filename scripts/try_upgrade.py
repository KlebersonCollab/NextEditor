"""Proves on a clean Windows that who installed a version with the MSI gets a newer one by the button Upgrade:

    python scripts/try_upgrade.py --old 0.9.1 --new 1.0.0 --files <folder> --seen <folder>

Only for a computer of GitHub (.github/workflows/upgrade.yml), because it installs and removes NextEditor. --files has the folders old and
new, each with the MSI, the zip and SHA256SUMS.txt of that release, and new/release.json, which is what GitHub answers about the new one.
--seen gets the pictures and the logs, also when something is wrong. See "The button Upgrade, before a version goes out" in
docs/specs/release.md.
"""
import argparse
import ctypes
from ctypes import wintypes
import hashlib
import http.server
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
import winreg
import zipfile

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "python"))
import nexteditor  # noqa: E402 - it is found through the line above

OWN_KEY = r"Software\NextEditor"
APPS = r"Microsoft\Windows\CurrentVersion\Uninstall"
# Windows Installer writes the entry in HKEY_LOCAL_MACHINE, also for one person. Windows shows what is in any of the three.
INSTALLED_APPS = [(winreg.HKEY_LOCAL_MACHINE, rf"Software\{APPS}"), (winreg.HKEY_LOCAL_MACHINE, rf"Software\WOW6432Node\{APPS}"), (winreg.HKEY_CURRENT_USER, rf"Software\{APPS}")]
SETTINGS = '{"appearance.text-size": 15}'
SAVED, NOT_SAVED = "saved", "written and not saved"
TO_OPEN, TO_FIND, TO_UPGRADE = 60, 60, 300
TO_CLEAN = 180  # the new window does it in its second minute
RAW = 10  # the kind of the resource RELEASES


class Wrong(Exception):
    """Something is not as the person should find it."""


def wait_for(look, seconds, problem, pause=0.2):
    """What `look` gives as soon as it is something. `problem` may be a function, for how things are at the end."""
    give_up = time.monotonic() + seconds
    while not (found := look()):
        if time.monotonic() > give_up:
            raise Wrong(f"{problem() if callable(problem) else problem}, after {seconds} seconds")
        time.sleep(pause)
    return found


# ─── Files ───────────────────────────────────────────────────────────────


def sha256(file):
    with open(file, "rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def check_sums(folder, names):
    """Every one of these files is the one that SHA256SUMS.txt names."""
    sums = dict(reversed(line.split("  ", 1)) for line in (folder / "SHA256SUMS.txt").read_text(encoding="utf-8").splitlines() if line)
    for name in names:
        if name not in sums:
            raise Wrong(f"SHA256SUMS.txt in {folder} does not name {name}")
        if sha256(folder / name) != sums[name].lower():
            raise Wrong(f"{folder / name} is not the file that SHA256SUMS.txt names")


def compare(archive, folder):
    """What is not the same in the zip of a release and in the folder of the installed editor."""
    there = {file.relative_to(folder).as_posix(): file for file in folder.rglob("*") if file.is_file()}
    wrong = []
    with zipfile.ZipFile(archive) as release:
        names = [each.filename for each in release.infolist() if not each.is_dir()]
        for name in names:
            if name not in there:
                wrong.append(f"{name} is missing")
            elif there[name].read_bytes() != release.read(name):
                wrong.append(f"{name} is another file")
    return wrong + [f"{name} is not of this version" for name in sorted(there.keys() - set(names))]


# ─── Windows ─────────────────────────────────────────────────────────────


def value_of(key, name):
    try:
        return winreg.QueryValueEx(key, name)[0]
    except FileNotFoundError:
        return None


def app_folder(root=winreg.HKEY_CURRENT_USER, path=OWN_KEY):
    """Where the MSI says that it put the editor. None when it did not."""
    try:
        with winreg.OpenKey(root, path) as key:
            return value_of(key, "AppFolder")
    except FileNotFoundError:
        return None


def entries(places=None):
    """The versions of NextEditor in the installed apps of Windows."""
    found = []
    for root, path in places or INSTALLED_APPS:
        try:
            apps = winreg.OpenKey(root, path)
        except FileNotFoundError:
            continue
        with apps:
            for at in range(winreg.QueryInfoKey(apps)[0]):
                with winreg.OpenKey(apps, winreg.EnumKey(apps, at)) as app:
                    if value_of(app, "DisplayName") == "NextEditor":
                        found.append(value_of(app, "DisplayVersion"))
    return found


def run_msi(what, msi, log, installer="msiexec"):
    """Installs (/i) or removes (/x) without a question."""
    line = [str(installer), what, str(msi), "/qn", "/norestart", "/l*v", str(log)]
    code = subprocess.run(line, check=False, timeout=600).returncode
    if code:
        raise Wrong(f"msiexec {what} {msi.name} ended with {code}. Its log is {log.name}")


def log_every_installation():
    """The updater of the editor asks for no log of msiexec. With this policy Windows writes one in the temporary folder."""
    with winreg.CreateKeyEx(winreg.HKEY_LOCAL_MACHINE, r"Software\Policies\Microsoft\Windows\Installer", access=winreg.KEY_SET_VALUE) as key:
        winreg.SetValueEx(key, "Logging", 0, winreg.REG_SZ, "voicewarmupx")


def program_of(process):
    """The file of a process. None when it ended."""
    kernel = ctypes.WinDLL("kernel32")
    kernel.OpenProcess.restype = wintypes.HANDLE
    kernel.QueryFullProcessImageNameW.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR, ctypes.POINTER(wintypes.DWORD)]
    kernel.CloseHandle.argtypes = [wintypes.HANDLE]
    handle = kernel.OpenProcess(0x1000, False, process)  # only to ask about it
    if not handle:
        return None
    room, size = ctypes.create_unicode_buffer(32768), wintypes.DWORD(32768)
    try:
        return Path(room.value) if kernel.QueryFullProcessImageNameW(handle, 0, room, ctypes.byref(size)) else None
    finally:
        kernel.CloseHandle(handle)


def version_of(program):
    """The version in the properties of a program."""
    library = ctypes.WinDLL("version")
    library.VerQueryValueW.argtypes = [ctypes.c_void_p, wintypes.LPCWSTR, ctypes.POINTER(ctypes.c_void_p), ctypes.POINTER(wintypes.UINT)]
    size = library.GetFileVersionInfoSizeW(str(program), None)
    room, found, length = ctypes.create_string_buffer(size or 1), ctypes.c_void_p(), wintypes.UINT()
    if not size or not library.GetFileVersionInfoW(str(program), 0, size, room) or not library.VerQueryValueW(room, "\\", ctypes.byref(found), ctypes.byref(length)):
        raise Wrong(f"{program} does not say its version")
    high, low = ctypes.cast(found, ctypes.POINTER(wintypes.DWORD * 4)).contents[2:4]
    return f"{high >> 16}.{high & 0xFFFF}.{low >> 16}"


# ─── A release that is still a draft ─────────────────────────────────────


class Shelf(http.server.ThreadingHTTPServer):
    """Stands for GitHub on this computer and gives the files of a draft, which GitHub shows to nobody without a login."""

    def __init__(self, folder, version):
        super().__init__(("127.0.0.1", 0), Answer)
        release = json.loads((folder / "release.json").read_text(encoding="utf-8"))
        release["draft"] = False  # as it is once a person publishes it
        self.answers = {"/releases/latest": json.dumps(release).encode()}
        self.answers |= {f"/releases/download/v{version}/{file.name}": file for file in folder.iterdir() if file.name != "release.json"}
        self.address = f"http://127.0.0.1:{self.server_port}/releases/"
        threading.Thread(target=self.serve_forever, daemon=True).start()


class Answer(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        body = self.server.answers.get(self.path)
        if isinstance(body, Path):
            body = body.read_bytes()
        self.send_response(200 if body else 404)
        self.send_header("Content-Length", str(len(body or b"")))
        self.end_headers()
        self.wfile.write(body or b"")

    def log_message(self, *_):
        pass


def put_address(program, address):
    """Writes where the releases are into the resource RELEASES, the place that src/update/release.cpp has for a check. False when Windows
    does not let it now, as while it looks for a virus in a new program."""
    kernel = ctypes.WinDLL("kernel32")
    each_language = ctypes.WINFUNCTYPE(wintypes.BOOL, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, wintypes.WORD, ctypes.c_void_p)
    kernel.LoadLibraryExW.restype = kernel.BeginUpdateResourceW.restype = ctypes.c_void_p
    kernel.LoadLibraryExW.argtypes = [wintypes.LPCWSTR, ctypes.c_void_p, wintypes.DWORD]
    kernel.EnumResourceLanguagesW.argtypes = [ctypes.c_void_p, ctypes.c_void_p, wintypes.LPCWSTR, each_language, ctypes.c_void_p]
    kernel.FreeLibrary.argtypes = [ctypes.c_void_p]
    kernel.UpdateResourceW.argtypes = [ctypes.c_void_p, ctypes.c_void_p, wintypes.LPCWSTR, wintypes.WORD, ctypes.c_char_p, wintypes.DWORD]
    kernel.EndUpdateResourceW.argtypes = [ctypes.c_void_p, wintypes.BOOL]
    loaded = kernel.LoadLibraryExW(str(program), None, 2)  # only to read it
    if not loaded:
        return False
    languages = []
    kernel.EnumResourceLanguagesW(loaded, RAW, "RELEASES", each_language(lambda _module, _kind, _name, language, _: languages.append(language) or True), None)
    kernel.FreeLibrary(loaded)
    if not languages:
        raise Wrong(f"{program} looks for no release, so the release workflow did not make it")
    change = kernel.BeginUpdateResourceW(str(program), False)
    if not change:
        return False
    text = address.encode()
    written = all(kernel.UpdateResourceW(change, RAW, "RELEASES", language, text, len(text)) for language in languages)
    return bool(kernel.EndUpdateResourceW(change, not written) and written)


# ─── The steps ───────────────────────────────────────────────────────────


class Trial:
    """`folder` holds app, `menu` is the Start menu, and `work` gets the store of the editor and the folder that is open in it."""

    def __init__(self, folder, menu, work, seen):
        self.folder, self.menu, self.seen = folder.resolve(), menu.resolve(), seen  # Windows names a program by its long path
        self.program = self.folder / "app/current/nexteditor.exe"
        self.store, self.open_folder = work / "store", work / "folder"
        for each in (self.store, self.open_folder, seen):
            each.mkdir(parents=True, exist_ok=True)
        (self.store / "settings.json").write_text(SETTINGS, encoding="utf-8")
        (self.open_folder / "notes.txt").write_text(SAVED, encoding="utf-8")

    def say(self, text):
        print(text, flush=True)
        with open(self.seen / "steps.txt", "a", encoding="utf-8") as file:
            file.write(text + "\n")

    def shortcuts(self):
        return list(self.menu.rglob("NextEditor*.lnk"))

    def check_installed(self, version, archive):
        """The version is there as a whole, and Windows knows one NextEditor and no other."""
        if wrong := compare(archive, self.folder):
            raise Wrong(f"The installed files are not those of {archive.name}: " + "; ".join(wrong[:20]))
        if (said := version_of(self.program)) != version:
            raise Wrong(f"The installed program says that it is {said} and not {version}")
        if (found := entries()) != [version]:
            raise Wrong(f"The installed apps have NextEditor with the versions {found}, and not once with {version}")
        if (place := app_folder()) is None or not os.path.samefile(place, self.folder / "app"):
            raise Wrong(f"AppFolder in the registry is {place}")
        if len(found := self.shortcuts()) != 1:
            raise Wrong(f"The Start menu has {len(found)} shortcuts")
        self.say(f"{version} is installed: every file is as in the zip, one entry in the installed apps, one shortcut")

    def open(self):
        """The installed editor, hidden, with a store of its own. No account and no page of GitHub, but it looks for releases."""
        line = [self.program, self.open_folder, "--hidden", "--scale", "1", "--size", "1600x1000", "--settings", self.store, "--start-menu", self.menu, "--github", "off", "--set", "rulebook.install=Never"]
        process = subprocess.Popen([str(each) for each in line], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

        def is_open():
            if process.poll() is not None:
                raise Wrong(f"The editor ended with {process.returncode} while it opened")
            return process.pid in nexteditor.processes()

        wait_for(is_open, TO_OPEN, "The installed editor did not open")
        return nexteditor.connect(process=process.pid, client="Try")

    def opened_again(self, before):
        """The window of this folder that is not the one of before."""
        found = None
        for editor, state in nexteditor.ask_all("Try"):
            if not found and editor.process != before and nexteditor.is_same(state["folder"], self.open_folder):
                found = editor
            else:
                editor.disconnect()
        return found

    def last_words(self):
        """What the windows of this folder say, for the message of a try that failed."""
        words = []
        for editor, state in nexteditor.ask_all("Try"):
            if nexteditor.is_same(state["folder"], self.open_folder):
                words += editor.log()["messages"][-10:]
            editor.disconnect()
        return "the editor says: " + (" | ".join(map(str, words)) or "nothing")

    def upgrade(self, editor, version):
        """Waits for the button, presses it as the person does, and returns the window that comes back."""
        editor.change_code(path="notes.txt", changes=[{"old": SAVED, "new": NOT_SAVED}], show=True)
        offered = wait_for(lambda: editor.status().get("newRelease"), TO_FIND, lambda: f"The editor did not see {version}; {self.last_words()}")
        if offered["version"] != version:
            raise Wrong(f"The editor offers {offered['version']} and not {version}. A published release has to be the latest one")
        editor.screenshot(self.seen / "1-offered.png")
        before = editor.process
        self.say(f"The button offers {version}")
        try:
            editor.window_input(steps=[f'click "Upgrade to {version}"'])
        except nexteditor.EditorGone:
            pass  # it closed before it answered
        editor.disconnect()
        again = wait_for(lambda: self.opened_again(before), TO_UPGRADE, lambda: f"No window came back after the click; {self.last_words()}")
        again.screenshot(self.seen / "2-opened-again.png")
        self.say(f"A window came back after the click. {self.last_words()}")
        wait_for(lambda: getattr(program_of(before), "name", "") != self.program.name, TO_OPEN, "The window of the old version is still open")
        if (runs := program_of(again.process)) is None or not os.path.samefile(runs, self.program):
            raise Wrong(f"The window that came back is {runs}")
        if (said := version_of(runs)) != version:
            raise Wrong(f"The window that came back is {said} and not {version}; {self.last_words()}")
        if NOT_SAVED not in again.read("notes.txt"):
            raise Wrong("The text that was not saved is gone")
        self.check_kept()
        return again

    def check_kept(self):
        if (self.store / "settings.json").read_text(encoding="utf-8") != SETTINGS:
            raise Wrong("The settings are not as before")
        if not any((self.store / "sessions").rglob("*.json")):
            raise Wrong("The sessions are gone")

    def wait_until_clean(self, editor):
        """The new window takes the downloaded files away, and does not offer its own version."""
        updates = self.store / "updates"
        wait_for(lambda: not updates.exists(), TO_CLEAN, lambda: f"{updates} is still there with {sorted(each.name for each in updates.glob('*'))}")
        if offered := editor.status().get("newRelease"):
            raise Wrong(f"The new version offers {offered['version']}")
        self.say("The downloaded files are gone, and nothing is offered")

    def check_removed(self):
        files = [self.folder, *(each for each in self.folder.rglob("*") if each.is_file())] if self.folder.exists() else []
        left = {"files": list(map(str, files[:20])), "installed apps": entries(), "registry": app_folder(), "shortcuts": list(map(str, self.shortcuts()))}
        if any(left.values()):
            raise Wrong(f"The removal left {({name: each for name, each in left.items() if each})}")
        self.check_kept()
        self.say("Removed: no file, entry, key or shortcut is left, and the settings and the session stayed")

    def close_all(self, last_picture=None):
        """Ends the windows of the editor that this trial installed, and no other."""
        for process in nexteditor.processes():
            if program_of(process) != self.program:
                continue
            if last_picture:
                try:
                    editor = nexteditor.connect(process=process, client="Try")
                    editor.screenshot(last_picture)
                    editor.disconnect()
                except (nexteditor.EditorError, OSError) as problem:
                    self.say(f"No last picture: {problem}")
            try:
                os.kill(process, signal.SIGTERM)
            except OSError:
                pass  # it closed by itself
            wait_for(lambda process=process: program_of(process) != self.program, 30, f"The process {process} did not end")

    def keep_logs(self, since):
        """What tells the cause when something is wrong."""
        if (self.store / "reports").exists():
            shutil.copytree(self.store / "reports", self.seen / "reports", dirs_exist_ok=True)
        for log in Path(tempfile.gettempdir()).glob("MSI*.LOG"):
            if log.stat().st_mtime >= since:
                shutil.copy(log, self.seen / f"upgrade-{log.name.lower()}")


def try_it(trial, old, new, files):
    def file(kind, version, end):
        return files / kind / f"NextEditor-{version}-windows-x64.{end}"

    for kind, version in (("old", old), ("new", new)):
        check_sums(files / kind, [file(kind, version, end).name for end in ("msi", "zip")])
    is_draft = json.loads((files / "new/release.json").read_text(encoding="utf-8"))["draft"]
    if left := entries() or app_folder():
        raise Wrong(f"NextEditor is here already: {left}")

    run_msi("/i", file("old", old, "msi"), trial.seen / "install.log")
    trial.check_installed(old, file("old", old, "zip"))
    if is_draft:
        shelf = Shelf(files / "new", new)
        wait_for(lambda: put_address(trial.program, shelf.address), 30, "The installed program could not be changed")
    trial.say(f"{new} is a draft, so this computer stands for GitHub" if is_draft else f"{new} is published, so it comes from GitHub")

    editor = trial.upgrade(trial.open(), new)
    trial.wait_until_clean(editor)
    editor.screenshot(trial.seen / "3-clean.png")
    editor.disconnect()
    trial.check_installed(new, file("new", new, "zip"))

    trial.close_all()
    run_msi("/x", file("new", new, "msi"), trial.seen / "remove.log")
    trial.check_removed()


def version(text):
    if not re.fullmatch(r"\d{1,5}\.\d{1,5}\.\d{1,5}", text, re.ASCII):
        raise argparse.ArgumentTypeError(f"{text} is no version, such as 1.0.0")
    return text


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    for name in ("--old", "--new"):
        parser.add_argument(name, type=version, required=True)
    for name in ("--files", "--seen"):
        parser.add_argument(name, type=Path, required=True)
    options = parser.parse_args()
    if os.environ.get("GITHUB_ACTIONS") != "true" or os.environ.get("RUNNER_ENVIRONMENT") != "github-hosted":
        sys.exit("Only for a computer of GitHub: it installs and removes NextEditor")
    if [int(part) for part in options.old.split(".")] >= [int(part) for part in options.new.split(".")]:
        sys.exit(f"{options.new} is not newer than {options.old}")

    files, seen = options.files.resolve(), options.seen.resolve()
    trial = Trial(Path(os.environ["LOCALAPPDATA"]) / "Programs/NextEditor", Path(os.environ["APPDATA"]) / "Microsoft/Windows/Start Menu/Programs", seen.parent / "work", seen)
    started = time.time()
    log_every_installation()
    try:
        try_it(trial, options.old, options.new, files)
    except (Wrong, nexteditor.EditorError) as problem:
        trial.say(f"WRONG: {problem}")
        return 1
    finally:
        trial.keep_logs(started)
        trial.close_all(seen / "4-last.png")
    trial.say("Everything was as it should be")
    return 0


if __name__ == "__main__":
    sys.exit(main())
