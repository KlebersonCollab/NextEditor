#pragma once
#include <string_view>

/// What nextaskpass.exe and the editor say to each other. ssh runs nextaskpass with its question, nextaskpass asks the
/// editor through a pipe, and what the editor answers goes to ssh on the output of nextaskpass, which ssh reads itself:
/// no text that a person or an agent reads ever has the answer.
namespace next::askpass {

/// The program, beside nexteditor.exe.
inline constexpr const wchar_t* kProgram = L"nextaskpass.exe";
/// Variables that the editor gives to the programs that it starts: the name of its pipe, and the secret that each
/// question carries.
inline constexpr const wchar_t* kPipeVariable = L"NEXTEDITOR_SSH_PIPE";
inline constexpr const wchar_t* kTokenVariable = L"NEXTEDITOR_SSH_TOKEN";
/// What a program that goes on after a restart gets in the place of the pipe of a window, followed by the name of its keeper. The window
/// that has the program answers there (docs/specs/ssh-keys.md).
inline constexpr std::wstring_view kKeptPipe = L"\\\\.\\pipe\\nexteditor-ssh-keep-";
/// The question is the secret, a line break and the text that ssh asks. The answer starts with one of these and goes on
/// with the passphrase, or with why there is none.
inline constexpr char kAnswered = '1';
inline constexpr char kRefused = '0';
/// The longest message either way.
inline constexpr unsigned long kLongest = 8192;

} // namespace next::askpass
