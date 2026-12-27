#pragma once
#include "mods/python_object.h"
#include <filesystem>
#include <string>

namespace next {

/// Python inside of this process. It starts when the first mod runs and stays until the editor closes. Nothing from
/// outside changes it: no variable of the computer, no other Python and no package that was installed there.
/// `runtime` has python313.dll and its library, and `library` has the module "editor". Returns what went wrong.
std::string StartPython(const std::filesystem::path& runtime, const std::filesystem::path& library);
bool HasPython();

/// While it lives, this thread has the interpreter, and no thread of a mod runs. They can be one inside of the other.
class PythonTurn {
public:
    PythonTurn();
    ~PythonTurn();
    PythonTurn(const PythonTurn&) = delete;
    PythonTurn& operator=(const PythonTurn&) = delete;
};

/// How a call to a mod ended.
struct Outcome {
    PyRef result;
    /// What was raised, null when nothing was.
    PyRef error;
    /// It did not come back in time, and was interrupted.
    bool tookTooLong = false;
};
/// Calls a function of a mod, or of the module editor when it runs a mod. After `seconds`, another thread interrupts it. Only what
/// waits inside of Windows, such as the network, cannot be interrupted.
Outcome CallWatched(PyObject* function, const PyRef& arguments, double seconds);

/// A function of the module editor._host, which does what is easier to say in Python.
PyRef HostFunction(const char* name);

} // namespace next
