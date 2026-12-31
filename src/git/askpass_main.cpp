#include "git/askpass.h"
#include <string>
#include <windows.h>

#include <shellapi.h>

/// nextaskpass.exe: the program of SSH_ASKPASS in everything that the editor starts. ssh runs it with its question as the
/// only argument and reads the answer from its output. The editor answers from what the person unlocked, or shows the
/// question to the person. Without an editor to ask, it says so and fails, as a refused question does. In a program that goes on
/// after a restart it asks the next window again when the one of now closes before it answered.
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

/// Asks one time. Returns how much of the answer came, 0 when the pipe is not there or ended without one.
DWORD Ask(const std::wstring& name, const std::string& message, std::string& answer, bool& isThere) {
    const HANDLE pipe = OpenPipe(name);
    isThere = pipe != INVALID_HANDLE_VALUE;
    if (!isThere) return 0;
    DWORD mode = PIPE_READMODE_MESSAGE, written = 0, read = 0;
    SetNamedPipeHandleState(pipe, &mode, nullptr, nullptr);
    const bool isRead = WriteFile(pipe, message.data(), static_cast<DWORD>(message.size()), &written, nullptr) && ReadFile(pipe, answer.data(), askpass::kLongest, &read, nullptr);
    CloseHandle(pipe);
    return isRead ? read : 0;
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

    std::string message = Utf8(token) + "\n" + question;
    SecureZeroMemory(token.data(), token.size() * sizeof(wchar_t));
    if (message.size() > askpass::kLongest) message.resize(askpass::kLongest);

    constexpr ULONGLONG kOpensIn = 20000; // milliseconds that the next window has, as for the MCP server
    constexpr DWORD kLooksAgain = 100;
    const bool isKept = pipeName.starts_with(askpass::kKeptPipe);
    std::string answer(askpass::kLongest + 1, '\0'); // and the line break
    DWORD read = 0;
    bool isThere = false;
    for (ULONGLONG giveUp = GetTickCount64() + kOpensIn; !(read = Ask(pipeName, message, answer, isThere)) && isKept && GetTickCount64() < giveUp; Sleep(kLooksAgain))
        if (isThere) giveUp = GetTickCount64() + kOpensIn; // that window closed while the person had the question
    SecureZeroMemory(message.data(), message.size());
    int code = 1;
    if (!read) code = Fail(isThere ? "NextEditor ended the question" : "NextEditor does not answer");
    else if (answer[0] != askpass::kAnswered) code = Fail(answer.substr(1, read - 1));
    else {
        answer[read] = '\n'; // ssh reads one line
        Write(STD_OUTPUT_HANDLE, answer.data() + 1, read);
        code = 0;
    }
    SecureZeroMemory(answer.data(), answer.size());
    return code;
}
