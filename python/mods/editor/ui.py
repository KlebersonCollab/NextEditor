"""Drawing for a mod, in every frame: what is not drawn again is gone.

Lengths are pixels at 100 percent scale. Places (x, y) start at the corner of the window of the editor. A color is
"#89b9ef", "#89b9ef80", (137, 185, 239) or a name of editor.theme, such as "blue".
"""
import _editor

# ─── In a panel, one under the other ─────────────────────────────────────────


def text(text, color=None):
    _editor.ui_text(str(text), color)


def value(name, value):
    """A name at the left, and a value that is only read."""
    _editor.ui_value(name, str(value))


def button(label, width=0):
    """True in the frame when it is pressed. A width of -1 takes the whole line."""
    return _editor.ui_button(label, width)


def checkbox(label, on):
    """Returns if it is on now."""
    return _editor.ui_checkbox(label, on)


def slider(label, value, minimum, maximum):
    """Returns the value now. With three whole numbers it is a whole number."""
    return _editor.ui_slider(label, value, minimum, maximum)


def input(label, text, hint=""):
    """A field of one line. Returns its text now."""
    return _editor.ui_input(label, text, hint)


def combo(label, chosen, options):
    """A list of texts. Returns the chosen one."""
    return _editor.ui_combo(label, chosen, options)


def same_line():
    """What comes next stays beside the last one."""
    _editor.ui_same_line()


def separator():
    _editor.ui_separator()


def space(width=0, height=8):
    """Keeps an empty place, to draw in it. Returns its corner (x, y). A width of 0 takes the whole line."""
    return _editor.ui_space(width, height)


def image(file, width=0, height=0):
    """A picture, by its path from the folder of the mod. A size of 0 follows the picture."""
    _editor.ui_image(str(file), width, height)


class child:
    """A part of the panel that scrolls alone: with ui.child("list", height=200): ... A size of 0 takes what is left."""

    def __init__(self, name, width=0, height=0):
        self._place = name, width, height

    def __enter__(self):
        _editor.ui_begin_child(*self._place)

    def __exit__(self, *_):
        _editor.ui_end_child()


# ─── About the last control ──────────────────────────────────────────────────


def tooltip(text):
    _editor.ui_tooltip(text)


def hovered():
    return _editor.ui_hovered()


def clicked():
    """For what is not a button, such as ui.text or ui.space."""
    return _editor.ui_clicked()


# ─── At any place, in a panel or over the window in the event "frame" ────────


def line(x1, y1, x2, y2, color, width=1):
    _editor.ui_line(x1, y1, x2, y2, color, width)


def rect(x, y, width, height, color, line=0, corner=0):
    """Filled, or only its edge when `line` is the width of one."""
    _editor.ui_rect(x, y, width, height, color, line, corner)


def circle(x, y, radius, color, line=0):
    """Filled, or only its edge when `line` is the width of one."""
    _editor.ui_circle(x, y, radius, color, line)


def text_at(x, y, text, color=None, size=13):
    _editor.ui_text_at(x, y, str(text), color, size)


def text_size(text, size=13):
    """Width and height of a text."""
    return _editor.ui_text_size(str(text), size)


def image_at(x, y, file, width=0, height=0):
    _editor.ui_image_at(x, y, str(file), width, height)


def area():
    """(x, y, width, height) of what is free in the panel, or of the whole window in the event "frame"."""
    return _editor.ui_area()


def mouse():
    """(x, y) of the mouse, or (-1, -1) when it is not on the window."""
    return _editor.ui_mouse()
