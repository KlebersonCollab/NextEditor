#pragma once
#include <cstdlib>
#include <process.h>
#include <string>
#include <vector>

/// A docker.exe of the tests gives its words, its input and its output to fake_box.py, with the Python of the variable FAKE_PYTHON.
inline int GiveToBox(int count, wchar_t** words) {
    const auto quoted = [](const std::wstring& word) {
        std::wstring all = L"\"";
        for (const wchar_t letter : word) all += letter == L'"' ? L"\\\"" : std::wstring(1, letter);
        return all + L"\"";
    };
    const wchar_t *python = _wgetenv(L"FAKE_PYTHON"), *script = _wgetenv(L"FAKE_BOX");
    if (!python || !script) return 2;
    std::vector<std::wstring> all{quoted(python), L"-u", quoted(script)};
    for (int i = 1; i < count; ++i) all.push_back(quoted(words[i]));
    std::vector<const wchar_t*> plain;
    for (const std::wstring& each : all) plain.push_back(each.c_str());
    plain.push_back(nullptr);
    return static_cast<int>(_wspawnv(_P_WAIT, python, plain.data()));
}
