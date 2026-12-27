#pragma once
#include <cstddef>

/// The part of the C API of CPython that the editor uses, with the names that its documentation has. All of it is from the
/// stable API except the lines that say so, and nothing here depends on how an object is laid out in memory. The library
/// is loaded when the first mod runs, so the editor starts without it.
/// @ref https://docs.python.org/3.13/c-api/stable.html
namespace next {

struct PyObject;
struct PyThreadState;
using Py_ssize_t = std::ptrdiff_t;
using PyCFunction = PyObject* (*)(PyObject* self, PyObject* arguments);
using Py_tracefunc = int (*)(PyObject* object, void* frame, int what, PyObject* argument);

struct PyMethodDef {
    const char* ml_name;
    PyCFunction ml_meth;
    int ml_flags;
    const char* ml_doc;
};
inline constexpr int METH_VARARGS = 1;
/// Of the types that Python tells apart by a bit.
inline constexpr unsigned long kPythonInteger = 1ul << 24, kPythonList = 1ul << 25, kPythonTuple = 1ul << 26, kPythonText = 1ul << 28, kPythonDict = 1ul << 29;
/// For Py_GetConstantBorrowed.
inline constexpr unsigned int Py_CONSTANT_NONE = 0, Py_CONSTANT_FALSE = 1, Py_CONSTANT_TRUE = 2;

#define NEXT_PYTHON_FUNCTIONS(X)                                                \
    X(void, Py_SetProgramName, (const wchar_t*))                                \
    X(void, Py_InitializeEx, (int))                                             \
    X(PyThreadState*, PyEval_SaveThread, ())                                    \
    X(void, PyEval_RestoreThread, (PyThreadState*))                             \
    X(int, PyErr_SetInterruptEx, (int))                                         \
    X(int, PyErr_CheckSignals, ())                                              \
    X(void*, _PyOS_SigintEvent, ()) /* not stable: what time.sleep waits for */ \
    X(void, PyEval_SetTrace, (Py_tracefunc, PyObject*)) /* not stable */        \
    X(void, Py_IncRef, (PyObject*))                                             \
    X(void, Py_DecRef, (PyObject*))                                             \
    X(PyObject*, Py_GetConstantBorrowed, (unsigned int))                        \
    X(PyObject*, PyErr_Occurred, ())                                            \
    X(PyObject*, PyErr_GetRaisedException, ())                                  \
    X(void, PyErr_SetString, (PyObject*, const char*))                          \
    X(void, PyErr_SetNone, (PyObject*))                                         \
    X(void, PyErr_Clear, ())                                                    \
    X(PyObject*, PyErr_NewException, (const char*, PyObject*, PyObject*))       \
    X(PyObject*, PyImport_ImportModule, (const char*))                          \
    X(PyObject*, PyImport_AddModuleRef, (const char*))                          \
    X(PyObject*, PySys_GetObject, (const char*))                                \
    X(PyObject*, PyCFunction_NewEx, (PyMethodDef*, PyObject*, PyObject*))       \
    X(PyObject*, PyObject_GetAttrString, (PyObject*, const char*))              \
    X(int, PyObject_SetAttrString, (PyObject*, const char*, PyObject*))         \
    X(PyObject*, PyObject_CallObject, (PyObject*, PyObject*))                   \
    X(PyObject*, PyObject_Type, (PyObject*))                                    \
    X(PyObject*, PyObject_Str, (PyObject*))                                     \
    X(int, PyObject_IsTrue, (PyObject*))                                        \
    X(int, PyCallable_Check, (PyObject*))                                       \
    X(unsigned long, PyType_GetFlags, (PyObject*))                              \
    X(PyObject*, PyTuple_New, (Py_ssize_t))                                     \
    X(int, PyTuple_SetItem, (PyObject*, Py_ssize_t, PyObject*))                 \
    X(Py_ssize_t, PyTuple_Size, (PyObject*))                                    \
    X(PyObject*, PyTuple_GetItem, (PyObject*, Py_ssize_t))                      \
    X(PyObject*, PyList_New, (Py_ssize_t))                                      \
    X(int, PyList_Append, (PyObject*, PyObject*))                               \
    X(Py_ssize_t, PyList_Size, (PyObject*))                                     \
    X(PyObject*, PyList_GetItem, (PyObject*, Py_ssize_t))                       \
    X(PyObject*, PyDict_New, ())                                                \
    X(PyObject*, PyDict_Copy, (PyObject*))                                      \
    X(int, PyDict_SetItem, (PyObject*, PyObject*, PyObject*))                   \
    X(int, PyDict_Next, (PyObject*, Py_ssize_t*, PyObject**, PyObject**))       \
    X(PyObject*, PyLong_FromLongLong, (long long))                              \
    X(long long, PyLong_AsLongLong, (PyObject*))                                \
    X(PyObject*, PyFloat_FromDouble, (double))                                  \
    X(double, PyFloat_AsDouble, (PyObject*))                                    \
    X(PyObject*, PyUnicode_DecodeUTF8, (const char*, Py_ssize_t, const char*))  \
    X(const char*, PyUnicode_AsUTF8AndSize, (PyObject*, Py_ssize_t*))

/// Numbers that say how the interpreter starts. The stable way to say it comes with Python 3.14: PyInitConfig.
#define NEXT_PYTHON_FLAGS(X) X(Py_IsolatedFlag) X(Py_IgnoreEnvironmentFlag) X(Py_NoSiteFlag) X(Py_NoUserSiteDirectory) X(Py_DontWriteBytecodeFlag) X(Py_UTF8Mode)

#define NEXT_DECLARE(result, name, parameters) inline result(*name) parameters = nullptr;
NEXT_PYTHON_FUNCTIONS(NEXT_DECLARE)
#undef NEXT_DECLARE
#define NEXT_DECLARE(name) inline int* name = nullptr;
NEXT_PYTHON_FLAGS(NEXT_DECLARE)
#undef NEXT_DECLARE

} // namespace next
