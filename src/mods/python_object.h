#pragma once
#include "platform/json_text.h"
#include <exception>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace next {

struct PyObject;

/// An object of Python that is kept as long as this lives. Only while the thread has the interpreter, see PythonTurn.
class PyRef {
public:
    PyRef() = default;
    /// Takes a new reference, as most functions of Python give one. A null one means that Python has an error, which is thrown.
    static PyRef Take(PyObject* object);
    /// Makes its own reference of one that belongs to somebody else.
    static PyRef Share(PyObject* object);
    PyRef(const PyRef& other) : PyRef(Share(other.m_object)) {}
    PyRef(PyRef&& other) noexcept : m_object(std::exchange(other.m_object, nullptr)) {}
    PyRef& operator=(PyRef other) noexcept { return std::swap(m_object, other.m_object), *this; }
    ~PyRef();

    PyObject* Get() const { return m_object; }
    PyObject* Release() { return std::exchange(m_object, nullptr); }
    explicit operator bool() const { return m_object != nullptr; }

private:
    PyObject* m_object = nullptr;
};

/// Python has an error already, and it goes on to who called.
struct PythonError : std::exception {
    const char* what() const noexcept override { return "an error of Python"; }
};

PyRef None();
bool IsNone(PyObject* object);
PyRef FromText(std::string_view text);
PyRef FromNumber(double number);
PyRef FromInteger(long long number);
PyRef FromBool(bool isOn);
PyRef FromJson(const Json& json);

/// These throw std::runtime_error for another type, with a text for who wrote the mod.
std::string ToText(PyObject* object);
/// A number that is finite.
double ToNumber(PyObject* object);
bool ToBool(PyObject* object);
Json ToJson(PyObject* object);
bool IsInteger(PyObject* object);
bool IsText(PyObject* object);
/// Items of a list or of a tuple.
std::vector<PyRef> ToItems(PyObject* object);

PyRef TupleOf(std::vector<PyRef> values);
/// The same for a few of them, as the arguments of a call.
template <typename... Values>
PyRef FromAll(Values... values) {
    std::vector<PyRef> list;
    (list.push_back(std::move(values)), ...);
    return TupleOf(std::move(list));
}

} // namespace next
