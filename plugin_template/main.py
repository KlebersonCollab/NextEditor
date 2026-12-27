"""The editor starts this plugin again each time one of its files is saved.

The other files of this folder load with import. The README of the editor lists what "editor" can do.
"""
from collections import Counter


def count():
    editor.log(f"The scene has {len(editor.entities())} entities")


def draw(ui):
    kinds = Counter(entity.type for entity in editor.entities())
    ui.value("All", kinds.total())
    for kind, number in kinds.most_common():
        ui.value(kind, number)
    if ui.button("Add a lamp"):
        # Every operation of "nexteditor --operations" works in editor.call, and gives its answer at once.
        answer = editor.call("edit", changes=[{"type": "Point light", "name": "Lamp", "location": [0, 0, 250]}])
        editor.select(answer["entities"][0])


editor.command(id="{id}.count", title="Count the entities", detail="Writes to the log how many entities the scene has", run=count)
editor.panel(title="Entities of the scene", draw=draw)
