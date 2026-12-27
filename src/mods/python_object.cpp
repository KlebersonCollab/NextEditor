#include "mods/python_object.h"
#include "mods/python_api.h"
#include <cmath>
#include <format>
#include <stdexcept>
#include <vector>

namespace next {
namespace {

/// Deeper than any answer of the editor. A list that contains itself ends here.
constexpr int kDeepest = 50;

bool Is(PyObject* object, unsigned long kind) { return PyType_GetFlags(PyRef::Take(PyObject_Type(object)).Get()) & kind; }

std::string TypeName(PyObject* object) { return ToText(PyRef::Take(PyObject_GetAttrString(PyRef::Take(PyObject_Type(object)).Get(), "__name__")).Get()); }

[[noreturn]] void Refuse(const char* wanted, PyObject* given) { throw std::runtime_error(std::format("This has to be {}, and it is of the type {}", wanted, TypeName(given))); }

Json ToJson(PyObject* object, int depth) {
    if (depth > kDeepest) throw std::runtime_error("This has too many levels");
    if (IsNone(object)) return nullptr;
    if (object == Py_GetConstantBorrowed(Py_CONSTANT_TRUE)) return true;
    if (object == Py_GetConstantBorrowed(Py_CONSTANT_FALSE)) return false;
    if (IsText(object)) return ToText(object);
    if (Is(object, kPythonInteger)) {
        const long long number = PyLong_AsLongLong(object);
        if (number == -1 && PyErr_Occurred()) throw PythonError();
        return number;
    }
    if (Is(object, kPythonList | kPythonTuple)) {
        Json list = Json::array();
        for (const PyRef& item : ToItems(object)) list.push_back(ToJson(item.Get(), depth + 1));
        return list;
    }
    if (Is(object, kPythonDict)) {
        Json members = Json::object();
        PyObject *key = nullptr, *value = nullptr;
        for (Py_ssize_t at = 0; PyDict_Next(object, &at, &key, &value);) members[ToText(key)] = ToJson(value, depth + 1);
        return members;
    }
    return ToNumber(object);
}

} // namespace

PyRef PyRef::Take(PyObject* object) {
    if (!object) throw PythonError();
    PyRef reference;
    reference.m_object = object;
    return reference;
}

PyRef PyRef::Share(PyObject* object) {
    PyRef reference;
    if (object) Py_IncRef(object), reference.m_object = object;
    return reference;
}

PyRef::~PyRef() {
    if (m_object) Py_DecRef(m_object);
}

// ─── To Python ──────────────────────────────────────────────────────────────

PyRef None() { return PyRef::Share(Py_GetConstantBorrowed(Py_CONSTANT_NONE)); }
PyRef FromText(std::string_view text) { return PyRef::Take(PyUnicode_DecodeUTF8(text.data(), static_cast<Py_ssize_t>(text.size()), "replace")); }
PyRef FromNumber(double number) { return PyRef::Take(PyFloat_FromDouble(number)); }
PyRef FromInteger(long long number) { return PyRef::Take(PyLong_FromLongLong(number)); }
PyRef FromBool(bool isOn) { return PyRef::Share(Py_GetConstantBorrowed(isOn ? Py_CONSTANT_TRUE : Py_CONSTANT_FALSE)); }

PyRef TupleOf(std::vector<PyRef> values) {
    PyRef tuple = PyRef::Take(PyTuple_New(static_cast<Py_ssize_t>(values.size())));
    for (size_t i = 0; i < values.size(); ++i) PyTuple_SetItem(tuple.Get(), static_cast<Py_ssize_t>(i), values[i].Release());
    return tuple;
}

PyRef FromJson(const Json& json) {
    if (json.is_boolean()) return FromBool(json.get<bool>());
    if (json.is_number_integer()) return FromInteger(json.get<long long>());
    if (json.is_number()) return FromNumber(json.get<double>());
    if (json.is_string()) return FromText(json.get_ref<const std::string&>());
    if (json.is_array()) {
        PyRef list = PyRef::Take(PyList_New(0));
        for (const Json& item : json)
            if (PyList_Append(list.Get(), FromJson(item).Get())) throw PythonError();
        return list;
    }
    if (json.is_object()) {
        PyRef members = PyRef::Take(PyDict_New());
        for (const auto& [name, value] : json.items())
            if (PyDict_SetItem(members.Get(), FromText(name).Get(), FromJson(value).Get())) throw PythonError();
        return members;
    }
    return None();
}

// ─── From Python ────────────────────────────────────────────────────────────

bool IsNone(PyObject* object) { return object == Py_GetConstantBorrowed(Py_CONSTANT_NONE); }
bool IsInteger(PyObject* object) { return Is(object, kPythonInteger); }
bool IsText(PyObject* object) { return Is(object, kPythonText); }

std::string ToText(PyObject* object) {
    if (!IsText(object)) Refuse("a text", object);
    Py_ssize_t size = 0;
    const char* text = PyUnicode_AsUTF8AndSize(object, &size);
    if (!text) throw PythonError();
    return {text, static_cast<size_t>(size)};
}

double ToNumber(PyObject* object) {
    const double number = PyFloat_AsDouble(object);
    if (number == -1 && PyErr_Occurred()) {
        PyErr_Clear();
        Refuse("a number", object);
    }
    if (!std::isfinite(number)) throw std::runtime_error("This number has no end, or is not a number");
    return number;
}

bool ToBool(PyObject* object) {
    const int answer = PyObject_IsTrue(object);
    if (answer < 0) throw PythonError();
    return answer > 0;
}

Json ToJson(PyObject* object) { return ToJson(object, 0); }

std::vector<PyRef> ToItems(PyObject* object) {
    const bool isList = Is(object, kPythonList);
    if (!isList && !Is(object, kPythonTuple)) Refuse("a list", object);
    std::vector<PyRef> items;
    const Py_ssize_t count = isList ? PyList_Size(object) : PyTuple_Size(object);
    for (Py_ssize_t i = 0; i < count; ++i) items.push_back(PyRef::Share(isList ? PyList_GetItem(object, i) : PyTuple_GetItem(object, i)));
    return items;
}

} // namespace next
