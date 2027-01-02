#if !defined(_WIN32)

#include "mods/interpreter.h"

namespace next {

std::string StartPython(const std::filesystem::path& /*runtime*/, const std::filesystem::path& /*library*/) {
    return "Python mods are not enabled on Linux yet";
}

bool HasPython() { return false; }

PythonTurn::PythonTurn() = default;
PythonTurn::~PythonTurn() = default;

Outcome CallWatched(PyObject* /*function*/, const PyRef& /*arguments*/, double /*seconds*/) {
    return {};
}

PyRef HostFunction(const char* /*name*/) { return {}; }

} // namespace next

#endif
