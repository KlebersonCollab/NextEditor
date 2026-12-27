"""Checks that the look of the editor stays in one place, by reading its source. It needs no build.

Menus, lists, fields and text sizes are made only by src/ui, with the sizes of VS Code. A panel that makes its own is how
they came to differ from screen to screen.
"""
from pathlib import Path
import re
import unittest

SOURCE = Path(__file__).resolve().parent.parent / "src"
MAKERS = {"ui/widgets.cpp", "ui/theme.cpp"}
INSTEAD = {
    r"ImGui::PushFont\(": "PushText",
    r"ImGui::(MenuItem|BeginMenu)\(": "MenuEntry and BeginMenuOf",
    r"ImGui::(BeginCombo|Combo)\(": "BeginSelect",
    r"ImGui::Checkbox\(": "Checkbox",
    r"ImGui::BeginPopupContext\w*\(": "BeginContextMenu",
    r"ImGui::BeginPopup\(": "BeginMenuPopup",
}
# Popups that are not menus: a picture, a field to type in, a search.
NOT_MENUS = {
    ("agent/draw_entries.cpp", "##whole"), ("agent/assistant_view.cpp", "##rename"), ("agent/history_list.cpp", "kPopup"),
    ("code/editor_code.cpp", "##goto"), ("ui/palette.cpp", "##palette"),
}


class LookTest(unittest.TestCase):
    def test_only_the_widgets_make_menus_fields_and_text_sizes(self):
        wrong = []
        for file in sorted(SOURCE.rglob("*.cpp")):
            name = file.relative_to(SOURCE).as_posix()
            if name in MAKERS:
                continue
            for number, line in enumerate(file.read_text(encoding="utf-8").splitlines(), 1):
                for call, right in INSTEAD.items():
                    if re.search(call, line) and not any(name == where and popup in line for where, popup in NOT_MENUS):
                        wrong.append(f"src/{name}:{number}: use {right}")
        self.assertEqual(wrong, [], "\n" + "\n".join(wrong))

    def test_sizes_are_those_of_vs_code(self):
        theme = (SOURCE / "ui/theme.h").read_text(encoding="utf-8")
        sizes = {name: float(value) for name, value in re.findall(r"constexpr float (k\w+) = ([\d.]+)f?;", theme)}
        expected = {"kRow": 22, "kIcon": 16, "kCheckbox": 18}
        self.assertEqual({name: sizes.get(name) for name in expected}, expected)


if __name__ == "__main__":
    unittest.main()
