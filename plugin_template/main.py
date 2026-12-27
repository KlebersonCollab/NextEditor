"""The editor starts this plugin again each time one of its files is saved.

The other files of this folder load with import. What "editor" and "ui" can do is in python/nexteditor_plugin.py, beside
the editor. editor.call reaches the same operations as the module nexteditor, such as "documents", "code" and "open".
"""
import nexteditor


def open_file():
    """Path and lines of the file in front, as they are on the screen. The path is None when it is not a file of text."""
    for document in editor.call("documents"):
        if not document.get("inFront"):
            continue
        try:
            return document["path"], editor.call("code", path=document["path"], to=1_000_000)["text"].splitlines()
        except nexteditor.EditorError:
            break  # a page, such as the settings
    return None, []


def count():
    path, lines = open_file()
    if not path:
        return editor.warn("Open a file of text first")
    written = sum(1 for line in lines if line.strip())
    editor.log(f"{path} has {len(lines)} lines, {written} of them with text")


def draw(ui):
    path, lines = open_file()
    if not path:
        return ui.text("Open a file of text")
    found = [(number, line.strip()) for number, line in enumerate(lines, 1) if "TODO" in line]
    ui.value("Found", len(found))
    for number, text in found:
        if ui.button(f"{number}: {text[:80]}"):
            editor.call("open", path=path, line=number)


editor.command(id="{id}.count", title="Count the lines", detail="Writes to the output how many lines the open file has", run=count)
editor.panel(title="TODOs of the file", draw=draw)
