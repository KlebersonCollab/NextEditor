"""scripts/try_upgrade.py, which proves the button Upgrade on a computer of GitHub, tried here without an installation: msiexec is a program
of the test, the registry is a key of this process, and the releases are invented."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import unittest
from unittest import mock
import uuid
import winreg
import zipfile

from editor import PROGRAM, ROOT, FolderTest
from test_release import RAW, put_resource, set_version
from test_update import NOT_COPIED, InstalledTest

sys.path.insert(0, str(ROOT / "scripts"))
import try_upgrade
from try_upgrade import Wrong

from tools import find_zig

NOWHERE = b"http://127.0.0.1:1/"  # in the place of GitHub, which no test asks


def pack(folder, archive):
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=1) as file:
        for each in folder.rglob("*"):
            if each.is_file():
                file.write(each, each.relative_to(folder).as_posix())
    return archive


class FilesTest(FolderTest):
    def test_every_difference_with_the_zip_is_named(self):
        for name in ("app/nextupdate.exe", "app/current/one.txt", "app/current/deep/two.txt"):
            self.write(name, "same")
        archive = pack(self.folder, self.place / "release.zip")
        self.assertEqual(try_upgrade.compare(archive, self.folder), [])
        self.write("app/current/one.txt", "diff")  # as long as before
        (self.folder / "app/current/deep/two.txt").unlink()
        self.write("app/previous/left.txt", "")
        self.assertEqual(sorted(try_upgrade.compare(archive, self.folder)), ["app/current/deep/two.txt is missing", "app/current/one.txt is another file", "app/previous/left.txt is not of this version"])

    def test_file_that_the_sums_do_not_name_is_refused(self):
        self.write("a.msi", "installer")
        self.write("SHA256SUMS.txt", f"{hashlib.sha256(b'installer').hexdigest()}  a.msi\n")
        try_upgrade.check_sums(self.folder, ["a.msi"])
        with self.assertRaisesRegex(Wrong, "does not name b.msi"):
            try_upgrade.check_sums(self.folder, ["a.msi", "b.msi"])
        self.write("a.msi", "another")
        with self.assertRaisesRegex(Wrong, "is not the file"):
            try_upgrade.check_sums(self.folder, ["a.msi"])

    def test_waiting_ends_with_how_things_are(self):
        answers = iter([None, [], "here"])
        self.assertEqual(try_upgrade.wait_for(lambda: next(answers), 5, "never", pause=0), "here")
        with self.assertRaisesRegex(Wrong, "still two, after 0 seconds"):
            try_upgrade.wait_for(lambda: None, 0, lambda: "still two", pause=0)

    def test_msiexec_gets_its_line_and_its_code_counts(self):
        installer, log = self.place / "install.exe", self.place / "with space.log"
        subprocess.run([find_zig(), "c++", "-target", "x86_64-windows-gnu", "-std=c++23", "-O1", "-DUNICODE", "-D_UNICODE", "-municode", "tests/fake_msiexec.cpp", "-o", installer], cwd=ROOT, check=True)
        (self.place / "code").write_text("0")
        try_upgrade.run_msi("/i", self.place / "the new.msi", log, installer)
        self.assertTrue((self.place / "given.txt").read_text().endswith(f' /i "{self.place / "the new.msi"}" /qn /norestart /l*v "{log}"'))
        (self.place / "code").write_text("1603")
        with self.assertRaisesRegex(Wrong, "ended with 1603. Its log is with space.log"):
            try_upgrade.run_msi("/x", self.place / "the new.msi", log, installer)

    def test_person_who_starts_it_installs_nothing(self):
        line = [sys.executable, ROOT / "scripts/try_upgrade.py", "--old", "0.9.0", "--new", "0.9.1", "--files", self.folder, "--seen", self.place / "seen"]
        for given in ({}, {"GITHUB_ACTIONS": "true", "RUNNER_ENVIRONMENT": "self-hosted"}):
            around = {name: value for name, value in os.environ.items() if name not in ("GITHUB_ACTIONS", "RUNNER_ENVIRONMENT")} | given
            done = subprocess.run(line, env=around, capture_output=True, encoding="utf-8", check=False)
            self.assertEqual((done.returncode, done.stderr.strip()), (1, "Only for a computer of GitHub: it installs and removes NextEditor"))
        self.assertFalse((self.place / "seen").exists())


class RegistryTest(unittest.TestCase):
    def setUp(self):
        self.key = rf"Software\NextEditor-test-{os.getpid()}-{uuid.uuid4().hex[:8]}"
        self.addCleanup(self.remove, self.key)

    def remove(self, path):
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, path) as key:
            names = [winreg.EnumKey(key, at) for at in range(winreg.QueryInfoKey(key)[0])]
        for name in names:
            self.remove(rf"{path}\{name}")
        winreg.DeleteKey(winreg.HKEY_CURRENT_USER, path)

    def put(self, path, **values):
        with winreg.CreateKey(winreg.HKEY_CURRENT_USER, rf"{self.key}\{path}") as key:
            for name, value in values.items():
                winreg.SetValueEx(key, name, 0, winreg.REG_SZ, value)

    def test_only_nexteditor_counts_in_the_installed_apps(self):
        places = [(winreg.HKEY_CURRENT_USER, rf"{self.key}\{name}") for name in ("first", "never", "second")]
        self.put("first")
        self.assertEqual(try_upgrade.entries(places), [])
        self.put(r"first\{1}", DisplayName="Another", DisplayVersion="3")
        self.put(r"first\{2}")
        self.put(r"first\{3}", DisplayName="NextEditor", DisplayVersion="0.9.0")
        self.put(r"second\{4}", DisplayName="NextEditor", DisplayVersion="0.9.1")
        self.assertEqual(try_upgrade.entries(places), ["0.9.0", "0.9.1"])

    def test_folder_of_the_installer(self):
        self.put("own")
        self.assertIsNone(try_upgrade.app_folder(path=rf"{self.key}\never"))
        self.assertIsNone(try_upgrade.app_folder(path=rf"{self.key}\own"))
        self.put("own", AppFolder=r"C:\somewhere\app")
        self.assertEqual(try_upgrade.app_folder(path=rf"{self.key}\own"), r"C:\somewhere\app")


class ButtonTest(InstalledTest):
    """The part with the editor, from a draft. This editor is not one of the MSI, so the button brings the zip and the updater puts it in place."""

    def setUp(self):
        super().setUp()
        put_resource(self.current / "nexteditor.exe", RAW, "RELEASES", NOWHERE, language=1033)  # the language that the release workflow gives it
        self.trial = try_upgrade.Trial(self.place, self.place / "menu", self.place / "work", self.place / "seen")
        self.trial.menu.mkdir()
        self.addCleanup(self.trial.close_all)

    def draft(self):
        made, files = self.place / "made/app/current", self.place / "files"
        shutil.copytree(PROGRAM.parent, made, ignore=NOT_COPIED)
        put_resource(made / "nexteditor.exe", RAW, "RELEASES", NOWHERE, language=1033)
        set_version(made / "nexteditor.exe", (9, 9, 9))
        files.mkdir()
        archive = pack(self.place / "made", files / "NextEditor-9.9.9-windows-x64.zip")
        digest = try_upgrade.sha256(archive)
        (files / "SHA256SUMS.txt").write_text(f"{digest}  {archive.name}\n", encoding="utf-8", newline="\n")
        asset = {"name": archive.name, "state": "uploaded", "size": archive.stat().st_size, "digest": f"sha256:{digest}"}
        (files / "release.json").write_text(json.dumps({"tag_name": "v9.9.9", "draft": True, "prerelease": False, "body": "", "assets": [asset]}), encoding="utf-8")
        shelf = try_upgrade.Shelf(files, "9.9.9")
        self.addCleanup(shelf.server_close)
        self.addCleanup(shelf.shutdown)
        self.assertTrue(try_upgrade.put_address(self.trial.program, shelf.address))

    def test_button_brings_the_draft(self):
        self.draft()
        editor = self.trial.upgrade(self.trial.open(), "9.9.9")
        self.addCleanup(editor.disconnect)
        self.assertEqual(try_upgrade.version_of(self.trial.program), "9.9.9")
        self.assertEqual((self.current / "nexteditor.exe").read_bytes(), (self.place / "made/app/current/nexteditor.exe").read_bytes())
        self.assertEqual({each.name for each in self.trial.seen.iterdir()}, {"1-offered.png", "2-opened-again.png", "steps.txt"})
        self.assertEqual(len(self.trial.shortcuts()), 1)
        with mock.patch.object(try_upgrade, "TO_CLEAN", 0), self.assertRaisesRegex(Wrong, "is still there with .*NextEditor-9.9.9-windows-x64.zip"):
            self.trial.wait_until_clean(editor)  # the next minute of the editor is not here
        if os.environ.get("NEXTEDITOR_TRY_CLEAN"):  # a minute more, by hand
            self.trial.wait_until_clean(editor)

    def test_what_is_wrong_is_said(self):
        editor = self.trial.open()
        with mock.patch.object(try_upgrade, "TO_FIND", 0), self.assertRaisesRegex(Wrong, "did not see 9.9.9.*; the editor says"):
            self.trial.upgrade(editor, "9.9.9")
        editor.disconnect()
        with self.assertRaisesRegex(Wrong, "The removal left .*notes.txt.*NextEditor.lnk"), mock.patch.object(try_upgrade, "entries", list), mock.patch.object(try_upgrade, "app_folder", lambda: None):
            self.trial.check_removed()
        bare = Path(shutil.copy(PROGRAM, self.place / "bare.exe"))
        with self.assertRaisesRegex(Wrong, "the release workflow did not make it"):
            try_upgrade.put_address(bare, "http://127.0.0.1:1/")


if __name__ == "__main__":
    sys.exit(unittest.main())
