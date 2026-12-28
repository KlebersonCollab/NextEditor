"""The turn of the builds, without a build."""
import os
from pathlib import Path
import sys
import tempfile
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "scripts"))
import tools


class ForgetTest(unittest.TestCase):
    def test_only_what_was_compiled_from_a_source_that_changed_meanwhile_is_forgotten(self):
        with tempfile.TemporaryDirectory(dir=tools.ROOT / "zig-out") as place:
            root, start = Path(place), time.time() - 100
            cache = root / "cache"
            (root / "src").mkdir()
            cache.mkdir()

            def write(file, text, age):
                file.write_text(text, encoding="utf-8")
                os.utime(file, (start + age, start + age))

            write(root / "src/changed.h", "new", 10)
            write(root / "src/same.h", "same", -50)
            write(cache / "stale.txt", "0\n3 1 1 abc 0 src\\changed.h\n", 20)
            write(cache / "whole.txt", f"0\n3 1 1 abc 0 {str(root / 'src/changed.h').upper()}\n", 20)
            write(cache / "right.txt", "0\n4 1 1 abc 0 src\\same.h\n", 20)
            write(cache / "before.txt", "0\n3 1 1 abc 0 src\\changed.h\n", -20)
            self.assertEqual(tools.forget_changed(start, root, cache), ["src/changed.h"])
            self.assertEqual(sorted(note.name for note in cache.iterdir()), ["before.txt", "right.txt"])
            self.assertEqual(tools.forget_changed(start + 30, root, cache), [])


if __name__ == "__main__":
    unittest.main()
