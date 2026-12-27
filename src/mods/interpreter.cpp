#include "mods/interpreter.h"
#include "mods/mod_module.h"
#include "mods/python_api.h"
#include "platform/crash_report.h"
#include "platform/files.h"
#include <chrono>
#include <clocale>
#include <csignal>
#include <format>
#include <mutex>
#include <thread>
#include <windows.h>

namespace next {
namespace {

using Clock = std::chrono::steady_clock;

constexpr const wchar_t* kLibrary = L"python313.dll";
/// How often the other thread looks at the call that runs.
constexpr auto kWatchEvery = std::chrono::milliseconds(50);
/// Until a call that goes on after it was interrupted is interrupted again.
constexpr auto kAgain = std::chrono::milliseconds(300);

/// What the two threads share: the call that runs now, and when to interrupt it.
struct Watch {
    std::mutex mutex;
    bool isRunning = false;
    Clock::time_point end;
    int interrupts = 0;
};

PyThreadState* g_window = nullptr;
int g_turns = 0;
/// Calls inside of a call count as one.
int g_calls = 0;
/// These live until the process ends, because the other thread does.
Watch* g_watch = nullptr;
PyObject* g_host = nullptr;
PyObject* g_tookTooLong = nullptr;

std::string LoadPython(const std::filesystem::path& runtime) {
    const std::filesystem::path file = std::filesystem::path(runtime / kLibrary).make_preferred();
    const HMODULE library = LoadLibraryExW(file.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!library) return std::format("Python did not load from {}, error {}", PathText(file), GetLastError());
    std::string missing;
    const auto find = [&](auto& pointer, const char* name) {
        pointer = reinterpret_cast<std::remove_reference_t<decltype(pointer)>>(reinterpret_cast<void (*)()>(GetProcAddress(library, name)));
        if (!pointer) missing += std::string(" ") + name;
    };
#define NEXT_FIND(result, name, parameters) find(name, #name);
    NEXT_PYTHON_FUNCTIONS(NEXT_FIND)
#undef NEXT_FIND
#define NEXT_FIND(name) find(name, #name);
    NEXT_PYTHON_FLAGS(NEXT_FIND)
#undef NEXT_FIND
    return missing.empty() ? "" : "This is another version of Python, without" + missing;
}

void WatchCalls() {
    for (;;) {
        std::this_thread::sleep_for(kWatchEvery);
        const std::scoped_lock lock(g_watch->mutex);
        if (!g_watch->isRunning || Clock::now() < g_watch->end) continue;
        if (!g_watch->interrupts++) WriteLog("warning", "Mods", "A mod does not come back, so it is interrupted");
        g_watch->end = Clock::now() + kAgain;
        PyErr_SetInterruptEx(SIGINT); // Python calls _host.interrupt, which raises TookTooLong
        SetEvent(_PyOS_SigintEvent());
    }
}

/// Raises in each line, for a mod that catches everything and goes on.
int RaiseInEachLine(PyObject*, void*, int, PyObject*) {
    PyErr_SetNone(g_tookTooLong);
    return -1;
}

void BeginWatch(double seconds) {
    const std::scoped_lock lock(g_watch->mutex);
    g_watch->isRunning = true;
    g_watch->interrupts = 0;
    g_watch->end = Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(seconds));
}

void EndWatch() {
    {
        const std::scoped_lock lock(g_watch->mutex);
        g_watch->isRunning = false;
        if (!g_watch->interrupts) return;
    }
    // The call may have ended in the moment of the interrupt, which would then hit the next one.
    PyEval_SetTrace(nullptr, nullptr);
    if (PyErr_CheckSignals()) PyErr_Clear();
}

} // namespace

void InterruptHarder() {
    bool isAgain = false;
    {
        const std::scoped_lock lock(g_watch->mutex);
        isAgain = g_watch->interrupts > 1;
    }
    if (isAgain) PyEval_SetTrace(RaiseInEachLine, nullptr);
}

std::string StartPython(const std::filesystem::path& runtime, const std::filesystem::path& library) {
    if (const std::string problem = LoadPython(runtime); !problem.empty()) return problem;
    *Py_IsolatedFlag = *Py_IgnoreEnvironmentFlag = *Py_NoSiteFlag = *Py_NoUserSiteDirectory = *Py_DontWriteBytecodeFlag = *Py_UTF8Mode = 1;
    // Its folder comes from python313._pth, beside the library. The program is what a mod gets that starts "Python".
    static const std::wstring program = std::filesystem::path(runtime / "python.exe").make_preferred().wstring();
    Py_SetProgramName(program.c_str());
    const std::string locale = std::setlocale(LC_CTYPE, nullptr);
    Py_InitializeEx(0);
    std::setlocale(LC_CTYPE, locale.c_str()); // Python changes it for the whole process
    g_turns = 1;
    std::string problem;
    try {
        MakeEditorModule();
        if (PyList_Append(PySys_GetObject("path"), FromText(PathText(library)).Get())) throw PythonError();
        g_host = PyRef::Take(PyImport_ImportModule("editor._host")).Release();
        g_tookTooLong = PyRef::Take(PyObject_GetAttrString(g_host, "TookTooLong")).Release();
        g_watch = new Watch;
        std::thread(WatchCalls).detach();
    } catch (const PythonError&) {
        const PyRef error = PyRef::Take(PyErr_GetRaisedException());
        problem = "The module editor did not load: " + ToText(PyRef::Take(PyObject_Str(error.Get())).Get());
    }
    g_turns = 0;
    g_window = PyEval_SaveThread();
    return problem;
}

bool HasPython() { return g_watch != nullptr; }
PyRef HostFunction(const char* name) { return PyRef::Take(PyObject_GetAttrString(g_host, name)); }

PythonTurn::PythonTurn() {
    if (!g_turns++) PyEval_RestoreThread(g_window);
}

PythonTurn::~PythonTurn() {
    if (!--g_turns) g_window = PyEval_SaveThread();
}

Outcome CallWatched(PyObject* function, const PyRef& arguments, double seconds) {
    if (!g_calls++) BeginWatch(seconds);
    Outcome outcome;
    if (PyObject* result = PyObject_CallObject(function, arguments.Get())) outcome.result = PyRef::Take(result);
    else outcome.error = PyRef::Take(PyErr_GetRaisedException());
    if (!--g_calls) EndWatch();
    outcome.tookTooLong = outcome.error && PyRef::Take(PyObject_Type(outcome.error.Get())).Get() == g_tookTooLong;
    return outcome;
}

} // namespace next
