"""Runs one Python plugin for the editor.

The editor starts this file in a process of its own and talks to it by lines of text: fields split by tabs, with
\\t, \\n and \\\\ escaped. A plugin that fails or never answers ends here, and the editor goes on.
"""
import os
import sys
import traceback
import uuid
from types import SimpleNamespace


def emit(*fields):
    text = "\t".join(str(field).replace("\\", "\\\\").replace("\t", "\\t").replace("\n", "\\n") for field in fields)
    sys.__stdout__.write(text + "\n")
    sys.__stdout__.flush()


def split(line):
    marks = {"t": "\t", "n": "\n", "\\": "\\"}
    fields, position = [""], 0
    while position < len(line):
        letter = line[position]
        if letter == "\t":
            fields.append("")
        elif letter == "\\" and position + 1 < len(line):
            position += 1
            fields[-1] += marks.get(line[position], line[position])
        else:
            fields[-1] += letter
        position += 1
    return fields


class Log:
    """Turns print() of the plugin into lines of the log."""

    def write(self, text):
        if text.strip():
            emit("log", "info", text.rstrip())

    def flush(self):
        pass


class Editor:
    def __init__(self):
        self._entities, self._selected = [], 0
        self._name, self._remote, self._step, self._group = "Plugin", None, "Plugin", None
        self.folder = ""
        self.commands, self.panels = {}, {}

    def plugin(self, name, description=""):
        emit("about", name, description)

    def command(self, id, title, run, detail=""):
        self.commands[id] = (title, run)
        emit("command", id, title, detail)

    def panel(self, title, draw):
        self.panels[title] = draw
        emit("panel", title)

    def entities(self):
        return list(self._entities)

    def selection(self):
        return next((entity for entity in self._entities if entity.id == self._selected), None)

    def log(self, text):
        emit("log", "info", text)

    def warn(self, text):
        emit("log", "warning", text)

    def set(self, id, component, property, x, y="", z=""):
        emit("set", id, component, property, x, y, z)

    def select(self, id):
        emit("select", id)

    def rename(self, id, name):
        emit("rename", id, name)

    def delete(self, id):
        emit("delete", id)

    def add(self, kind, name, x=0, y=0, z=0):
        emit("add", kind, name, x, y, z)

    def run(self, id):
        emit("run", id)

    def call(self, operation, **parameters):
        """Asks for any operation of 'nexteditor --operations' and returns its answer. Edits join the step of undo of what is
        running."""
        import nexteditor

        if not os.environ.get("NEXTEDITOR"):
            raise nexteditor.EditorError("This editor has no project open, so it takes no calls")
        if operation == "edit":
            parameters = {"label": self._step, "group": self._group, **parameters}
        emit("calling")
        try:
            self._remote = self._remote or nexteditor.connect(client=self._name)
            return self._remote.call(operation, **parameters)
        finally:
            emit("called")

    def begin(self, title):
        """What the person started becomes one step of undo."""
        self._step, self._group = title, uuid.uuid4().hex


class Ui:
    def __init__(self, pressed, values):
        self._pressed, self._values, self._index = pressed, values, 0

    def text(self, text):
        self._index += 1
        emit("widget", "text", text)

    def value(self, label, value):
        self._index += 1
        emit("widget", "value", label, value)

    def button(self, label):
        self._index += 1
        emit("widget", "button", label)
        return self._pressed == self._index

    def slider(self, label, value, minimum, maximum):
        self._index += 1
        value = self._values.get(self._index, value)
        emit("widget", "slider", label, value, minimum, maximum)
        return value


def vector(x, y, z):
    return SimpleNamespace(x=float(x), y=float(y), z=float(z))


def report(file, folder):
    """The person wants the last place of the plugin, not the one inside a module that it called."""
    def own(name):
        if folder and os.path.isabs(name) and os.path.normcase(name).startswith(os.path.normcase(os.path.abspath(folder)) + os.sep):
            return os.path.relpath(name, folder).replace(os.sep, "/")
        return name if name == file else None

    kind, error, trace = sys.exc_info()
    places = [(own(frame.filename), frame.lineno) for frame in traceback.extract_tb(trace)]
    if isinstance(error, SyntaxError):
        places.append((own(error.filename or ""), error.lineno))
    place, line = next((each for each in reversed(places) if each[0]), (file, 0))
    text = error.msg if isinstance(error, SyntaxError) else str(error)
    emit("error", place, line or 0, f"{kind.__name__}: {text}", "")


def main():
    editor, file, folder = Editor(), "", ""
    sys.stdout = Log()
    for line in sys.stdin:
        kind, *rest = split(line.rstrip("\r\n"))
        try:
            if kind == "plugin":
                file, source, folder, editor._name = rest
                editor.folder = folder
                if folder:
                    sys.path.insert(0, os.path.abspath(folder))
                exec(compile(source, file, "exec"), {"editor": editor, "__name__": "plugin"})
                emit("ready")
            elif kind == "scene":
                editor._entities, editor._selected = [], int(rest[0])
            elif kind == "entity":
                editor._entities.append(SimpleNamespace(id=int(rest[0]), name=rest[1], type=rest[2], parent=int(rest[3]),
                                                        location=vector(*rest[4:7]), rotation=vector(*rest[7:10])))
            elif kind == "run":
                title, run = editor.commands[rest[0]]
                editor.begin(title)
                run()
                emit("done", title, editor._group)
            elif kind == "draw":
                values = {int(rest[i]): float(rest[i + 1]) for i in range(2, len(rest), 2)}
                editor.begin(rest[0])
                editor.panels[rest[0]](Ui(int(rest[1]), values))
                emit("drawn", rest[0], editor._group)
        except Exception:
            report(file, folder)


if __name__ == "__main__":
    main()
