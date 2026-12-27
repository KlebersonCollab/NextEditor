"""What the editor itself calls to run the mods. A mod needs nothing from here."""
import _signal
import os
import sys

import _editor

import editor  # noqa: F401 - loaded now, so that the first mod does not wait for it


class TookTooLong(BaseException):
    """Raised in a mod that does not come back. It is no Exception, so that a mod does not catch it by accident."""


_interrupted = []  # files and lines that ran in the last interrupt, the inner one first


def _interrupt(_number, frame):
    if frame:  # there is none when the call has just ended
        _interrupted.clear()
    while frame:
        _interrupted.append((frame.f_code.co_filename, frame.f_lineno or frame.f_code.co_firstlineno))
        frame = frame.f_back
    _editor.interrupted()
    raise TookTooLong


class _Output:
    """Turns print() of the mods into lines of the Output."""

    encoding = "utf-8"

    def __init__(self, level):
        self._level, self._line = level, ""

    def write(self, text):
        *lines, self._line = (self._line + text).split("\n")
        for line in lines:
            if line.strip():
                _editor.log(self._level, line)
        return len(text)

    def flush(self):
        pass

    def isatty(self):
        return False


def load(name, file):
    """Runs a mod as a new module. When it fails, the modules of the version of before are back in their place."""
    def own():
        return [key for key in sys.modules if key == name or key.startswith(name + ".")]

    before = {key: sys.modules.pop(key) for key in own()}
    for finder in sys.path_importer_cache.values():  # importlib.invalidate_caches does the same after loading fifty modules
        if hasattr(finder, "invalidate_caches"):
            finder.invalidate_caches()
    module = type(sys)(name)
    module.__file__ = file
    if os.path.basename(file) == "__init__.py":
        module.__path__, module.__package__ = [os.path.dirname(file)], name
    sys.modules[name] = module
    try:
        with open(file, "rb") as source:
            code = compile(source.read(), file, "exec", dont_inherit=True)
        exec(code, module.__dict__)
    except BaseException:
        for key in own():
            del sys.modules[key]
        sys.modules.update(before)
        raise


def describe(error, root):
    """Text, file and line of an error, where the line is the last one that belongs to the mod in `root`."""
    def is_own(file):
        file, folder = os.path.normcase(os.path.abspath(file)), os.path.normcase(os.path.abspath(root))
        return file == folder or file.startswith(folder + os.sep)

    try:
        text = error.msg if isinstance(error, SyntaxError) and error.msg else str(error)
    except Exception:
        text = ""
    text = f"{type(error).__name__}: {text}" if text else type(error).__name__
    place = ("", 0)
    step = error.__traceback__
    while step:
        if is_own(step.tb_frame.f_code.co_filename):
            code = step.tb_frame.f_code
            place = code.co_filename, step.tb_lineno or code.co_firstlineno  # some steps of a loop have no line
        step = step.tb_next
    if isinstance(error, TookTooLong) and not place[0]:  # Python keeps no trace of the harder interrupt
        place = next((each for each in _interrupted if is_own(each[0])), place)
    if isinstance(error, SyntaxError) and error.filename and is_own(error.filename):
        place = error.filename, error.lineno or 0
    return text.encode("utf-8", "replace").decode("utf-8"), *place


_signal.signal(_signal.SIGINT, _interrupt)
sys.setswitchinterval(0.001)  # the window waits this long for a thread of a mod that is busy
sys.stdout, sys.stderr = _Output("info"), _Output("warning")
