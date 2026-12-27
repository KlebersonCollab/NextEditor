#include "git/askpass.h"
#include <string>
#include <windows.h>

#include <shellapi.h>

/// nextaskpass.exe: the program of SSH_ASKPASS in everything that the editor starts. ssh runs it with its question as the
/// only argument and reads the answer from its output. The editor answers from what the person unlocked, or shows the
/// question to the person. Without an editor to ask, it says so and fails, as a refused question does.
namespace {

using namespace next;

std::string Utf8(const std::wstring& text) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
    return result;
}

std::wstring Variable(const wchar_t* name) {
    std::wstring value(32767, L'\0');
    value.resize(GetEnvironmentVariableW(name, value.data(), static_cast<DWORD>(value.size())));
    return value;
}

void Write(DWORD stream, const char* text, std::size_t size) {
    DWORD written = 0;
    WriteFile(GetStdHandle(stream), text, static_cast<DWORD>(size), &written, nullptr);
}

int Fail(const std::string& why) {
    const std::string line = "nextaskpass: " + why + "\n";
    Write(STD_ERROR_HANDLE, line.data(), line.size());
    return 1;
}

/// The pipe of the editor. Busy while it takes another question, so it waits for a moment.
HANDLE OpenPipe(const std::wstring& name) {
    constexpr DWORD kLongestWait = 10000; // milliseconds
    for (int attempt = 0; attempt < 3; ++attempt) {
        // Identification only: the one at the other end can see who asks, and cannot act in the place of this program.
        const HANDLE pipe = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (pipe != INVALID_HANDLE_VALUE) return pipe;
        if (GetLastError() != ERROR_PIPE_BUSY || !WaitNamedPipeW(name.c_str(), kLongestWait)) break;
    }
    return INVALID_HANDLE_VALUE;
}

} // namespace

int main() {
    int count = 0;
    wchar_t** const arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    const std::string question = count > 1 && arguments ? Utf8(arguments[1]) : "";
    LocalFree(arguments);
    const std::wstring pipeName = Variable(askpass::kPipeVariable);
    std::wstring token = Variable(askpass::kTokenVariable);
    if (pipeName.empty() || token.empty()) return Fail("this program answers for NextEditor, and it only runs inside of it");

    const HANDLE pipe = OpenPipe(pipeName);
    if (pipe == INVALID_HANDLE_VALUE) return Fail("NextEditor does not answer");
    DWORD mode = PIPE_READMODE_MESSAGE;
    SetNamedPipeHandleState(pipe, &mode, nullptr, nullptr);
    std::string message = Utf8(token) + "\n" + question;
    SecureZeroMemory(token.data(), token.size() * sizeof(wchar_t));
    if (message.size() > askpass::kLongest) message.resize(askpass::kLongest);
    DWORD written = 0;
    const bool isSent = WriteFile(pipe, message.data(), static_cast<DWORD>(message.size()), &written, nullptr);
    SecureZeroMemory(message.data(), message.size());
    if (!isSent) return CloseHandle(pipe), Fail("NextEditor does not answer");

    std::string answer(askpass::kLongest + 1, '\0'); // and the line break
    DWORD read = 0;
    const bool isRead = ReadFile(pipe, answer.data(), askpass::kLongest, &read, nullptr);
    CloseHandle(pipe);
    int code = 1;
    if (!isRead || read == 0) code = Fail("NextEditor ended the question");
    else if (answer[0] != askpass::kAnswered) code = Fail(answer.substr(1, read - 1));
    else {
        answer[read] = '\n'; // ssh reads one line
        Write(STD_OUTPUT_HANDLE, answer.data() + 1, read);
        code = 0;
    }
    SecureZeroMemory(answer.data(), answer.size());
    return code;
}
