"""Controls an open UzEngine editor from Python.

    import nexteditor

    ed = nexteditor.connect()
    with ed.step("Add a row of lamps"):
        for i in range(5):
            ed.add("Point light", name=f"Lamp{i}", location=[i * 300, 0, 250], components={"Point light": {"Intensity": 8}})
    ed.save()

Scripts that the editor runs talk to that editor. Others talk to the one that is open, or to the one of the project that
they name. What changes the scene can be undone in the editor. Nothing here needs more than Python itself.
"""
import base64
from contextlib import contextmanager
import json
import os
from pathlib import Path
import time
import uuid

PIPES = r"\\.\pipe"
PREFIX = "UzEngine-Editor-"
BUSY = 231  # code of Windows for a pipe whose next place is not ready yet


class EditorError(Exception):
    """What the editor said about something that it did not do."""


class EditorGone(EditorError):
    """The editor closed, or broke, before it answered."""


def processes():
    """Processes of the editors that have a project open."""
    return sorted(int(name[len(PREFIX):]) for name in os.listdir(PIPES) if name.startswith(PREFIX) and name[len(PREFIX):].isdigit())


def is_same(folder, project):
    """If a project, given by its folder or by its file, is the one of this folder."""
    path = Path(project).resolve()
    return Path(folder).resolve() == (path.parent if path.suffix == ".uzproject" else path)


def connect(project=None, process=None, client="Python"):
    """The editor to talk to: the one of this process, the one that has this project, or the only one that is open."""
    process = process or (None if project else os.environ.get("NEXTEDITOR"))
    if process:
        return Editor(int(process), client)
    found = []
    for each in processes():
        try:
            editor = Editor(each, client)
            state = editor.status()
        except EditorError:
            continue  # it is closing, or does not let others in
        if is_same(state["folder"], project) if project else not state.get("hidden"):
            found.append((state["project"], editor))
        else:
            editor.disconnect()
    if len(found) == 1:
        return found[0][1]
    for _, editor in found:
        editor.disconnect()
    if found:
        raise EditorError("More than one editor is open: " + ", ".join(name for name, _ in found) + ". Name the project")
    raise EditorError(f"No editor has {project} open" if project else "No editor is open")


class Editor:
    """An open editor. Every operation of 'nexteditor --operations' works as a method, also the ones not written here:
    ed.game_input(keys=["W"], seconds=1)."""

    def __init__(self, process, client="Python"):
        self.process = process
        self._client = client
        self._group = None
        self._label = None
        self._pipe = self._open()

    def _open(self):
        for _ in range(100):
            try:
                return open(f"{PIPES}\\{PREFIX}{self.process}", "r+b", buffering=0)
            except OSError as problem:
                if getattr(problem, "winerror", None) != BUSY and problem.errno != 22:  # 22 is how Python shows a busy pipe
                    raise EditorGone(f"No editor runs in process {self.process}") from None
                time.sleep(0.02)
        raise EditorGone(f"The editor in process {self.process} does not take connections")

    def disconnect(self):
        self._pipe.close()

    def call(self, operation, **parameters):
        """Asks for an operation by its name, and returns what it answers."""
        parameters = {name: value for name, value in parameters.items() if value is not None}
        line = json.dumps({"method": operation, "client": self._client, "parameters": parameters}, ensure_ascii=False).encode() + b"\n"
        try:
            while line:
                line = line[self._pipe.write(line):]
            answer = bytearray()
            while not answer.endswith(b"\n"):
                block = self._pipe.read(1 << 16)
                if not block:
                    raise EditorGone(f"The editor closed while it did {operation}")
                answer += block
        except (OSError, ValueError):
            raise EditorGone(f"The editor closed while it did {operation}") from None
        answer = json.loads(answer)
        if "error" in answer:
            raise EditorError(answer["error"])
        return answer["result"]

    def __getattr__(self, name):
        if name.startswith("_"):
            raise AttributeError(name)
        return lambda **parameters: self.call(name, **parameters)

    # ─── The scene ───────────────────────────────────────────────────────────

    @contextmanager
    def step(self, label):
        """Everything that changes the scene inside this block becomes one step of undo."""
        before = self._group, self._label
        self._group, self._label = self._group or uuid.uuid4().hex, self._label or label
        try:
            yield self
        finally:
            self._group, self._label = before

    def edit(self, changes, label=None):
        """Makes all the changes, or none when one is wrong. Returns the number of the entity of each one."""
        return self.call("edit", changes=list(changes), label=self._label or label, group=self._group)["entities"]

    def add(self, type=None, **fields):
        """Adds an entity and returns its number. The fields are those of 'edit': name, parent, location, mesh and others."""
        return self.edit([{"do": "add", **({"type": type} if type else {}), **fields}], "Add " + str(fields.get("name", type or "entity")))[0]

    def set(self, entity, **fields):
        """Changes an entity: ed.set("Sun", rotation=[-40, 20, 0], components={"Directional light": {"Intensity": 3}})."""
        self.edit([{"do": "set", "entity": entity, **fields}], f"Change {entity}")

    def duplicate(self, entity, **fields):
        """Copies an entity with everything below it, and returns the number of the copy."""
        return self.edit([{"do": "duplicate", "entity": entity, **fields}], f"Duplicate {entity}")[0]

    def remove(self, *entities):
        self.edit([{"do": "remove", "entity": entity} for entity in entities], "Delete " + ", ".join(map(str, entities)))

    def entities(self, **filters):
        """Entities as a list: search, type, inside, values ("none", "changed" or "all"). Without a limit it is all of them."""
        return self.call("entities", **{"limit": 1 << 30, **filters})["entities"]

    def get(self, entity):
        """One entity with all the values of its components."""
        return self.call("entities", entities=[entity], values="all")["entities"][0]

    def select(self, entity=None):
        """Selects one entity as a click does, or nothing."""
        self.call("select", entity=entity)

    def assets(self, type=None, search=None):
        """Paths of the files of the content."""
        return [asset["path"] for asset in self.call("assets", type=type, search=search, limit=1 << 30)["assets"]]

    def import_files(self, *files, **options):
        """Brings models and pictures into the content: ed.import_files("C:/models/house.fbx", scale=2)[0]["mesh"]. Returns
        what was made of each one, or its "error"."""
        return self.call("import_files", files=[str(Path(file).absolute()) for file in files], **options)["files"]

    # ─── The editor ──────────────────────────────────────────────────────────

    def command(self, id):
        return self.call("command", id=id)

    def undo(self):
        return self.command("edit.undo")

    def material(self, path, set=None):
        """Reads a material, or changes it, or makes it: ed.material("Materials/red.uzmat", {"inputs": {"Base color": [1, 0, 0]}})."""
        return self.call("material", path=path, set=set)

    def material_nodes(self, path, set=None):
        """Reads the nodes of a material, or changes them: ed.material_nodes("Materials/red.uzmat", {"mix": {"type": "Multiply", "inputs": {"B": 2}},
        "output": {"inputs": {"BaseColor": "mix"}}}). A new node has a name, and null removes one."""
        return self.call("material_nodes", path=path, set=set)

    def node_kinds(self):
        """The types of node that a material can have, by name, with their inputs, outputs and values."""
        return {kind["type"]: kind for kind in self.call("material_nodes", kinds=True)["kinds"]}

    def animation(self, path, set=None, create=None, frame=None):
        """Reads an animation, or changes it, or makes it: ed.animation("animations/hero/wave.uzanim", {"keys": [{"bone": "Arm", "frame": 10,
        "rotation": [0, 45, 0]}]}, create={"skeleton": "Meshes/hero.uzskel", "seconds": 2}). `frame` also gives where each bone is."""
        return self.call("animation", path=path, set=set, create=create, frame=frame)

    def game(self, function, *arguments):
        """Calls a function of the scripts in the game that `play` started, and returns its result: ed.game("uz.scene.get_entities").
        An argument can be another call, as in ed.call("game_call", calls=[...])."""
        return self.call("game_call", calls=[{"call": function, "arguments": list(arguments)}])["answers"][0]

    def diagnose(self, file=None, **options):
        """Measures what the engine draws: ed.diagnose("picture.png", target="shadow.atlas"). The picture goes to the file."""
        answer = self.call("diagnose", **options)
        if file and "png" in answer:
            Path(file).write_bytes(base64.b64decode(answer.pop("png")))
        return answer

    def screenshot(self, file, **options):
        """Saves a picture of the view, of the game, or of the window with of="window". Returns its path."""
        file = Path(file)
        file.write_bytes(base64.b64decode(self.call("screenshot", **options)["png"]))
        return file
