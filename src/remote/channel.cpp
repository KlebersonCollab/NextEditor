#include "remote/channel.h"
#include "platform/process.h"
#include <algorithm>
#include <chrono>
#include <cwchar>
#include <filesystem>
#include <thread>
#include <utility>
#include <windows.h>

#include <sddl.h>

namespace next {
namespace {

constexpr std::wstring_view kPipes = L"\\\\.\\pipe\\", kPipeName = L"NextEditor-";
constexpr DWORD kPipeSize = 1 << 16;
/// Milliseconds that another editor has to give a place in its pipe.
constexpr DWORD kPipeWait = 2000;
/// A line longer than this is a mistake.
constexpr size_t kLongestLine = 1 << 24;
constexpr const char* kNoAnswer = R"({"error":"The editor did not answer in time. It may be busy, or waiting for the person"})";

/// Lets only this user in. Empty when Windows does not say who that is.
std::wstring OnlyThisUser() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
    alignas(TOKEN_USER) unsigned char buffer[256];
    DWORD size = 0;
    wchar_t* user = nullptr;
    std::wstring rule;
    if (GetTokenInformation(token, TokenUser, buffer, sizeof buffer, &size) && ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer)->User.Sid, &user))
        rule = std::wstring(L"D:P(A;;GA;;;") + user + L")";
    LocalFree(user);
    CloseHandle(token);
    return rule;
}

HANDLE CreatePipeOf(const std::wstring& name, const std::wstring& rule, bool isFirst) {
    SECURITY_ATTRIBUTES security{sizeof security, nullptr, FALSE};
    if (rule.empty() || !ConvertStringSecurityDescriptorToSecurityDescriptorW(rule.c_str(), SDDL_REVISION_1, &security.lpSecurityDescriptor, nullptr)) return INVALID_HANDLE_VALUE;
    // Bytes, and calls that wait, are what a pipe has when nothing is said.
    const HANDLE pipe = CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX | (isFirst ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0), PIPE_REJECT_REMOTE_CLIENTS, PIPE_UNLIMITED_INSTANCES, kPipeSize, kPipeSize, 0, &security);
    LocalFree(security.lpSecurityDescriptor);
    return pipe;
}

std::wstring PipeOf(unsigned long process) { return std::wstring(kPipes) + std::wstring(kPipeName) + std::to_wstring(process); }

bool WriteAll(HANDLE pipe, const std::string& text) {
    for (size_t from = 0; from < text.size();) {
        DWORD written = 0;
        if (!WriteFile(pipe, text.data() + from, static_cast<DWORD>(std::min<size_t>(text.size() - from, kPipeSize)), &written, nullptr)) return false;
        from += written;
    }
    return true;
}

/// Next line of a program. Nothing when it left.
std::optional<std::string> ReadLine(HANDLE pipe, std::string& pending) {
    for (size_t looked = 0;;) {
        if (const size_t end = pending.find('\n', looked); end != std::string::npos) {
            std::string line = pending.substr(0, end);
            pending.erase(0, end + 1);
            return line;
        }
        looked = pending.size();
        char block[8192];
        DWORD read = 0;
        if (looked > kLongestLine || !ReadFile(pipe, block, sizeof block, &read, nullptr) || !read) return std::nullopt;
        pending.append(block, read);
    }
}

} // namespace

void RemoteRequest::Answer(std::string line) {
    const std::scoped_lock lock(m_mutex);
    m_answer = std::move(line);
    m_arrived.notify_one();
}

std::optional<std::string> RemoteRequest::Wait(double seconds) {
    std::unique_lock lock(m_mutex);
    m_arrived.wait_for(lock, std::chrono::duration<double>(seconds), [this] { return m_answer.has_value(); });
    return std::exchange(m_answer, std::nullopt);
}

struct RemoteChannel::State {
    std::mutex mutex;
    std::vector<std::shared_ptr<RemoteRequest>> requests;
    std::function<void()> arrived;
    std::atomic<int> clients = 0;
    std::atomic<double> patience = 120;
    /// The editor is closing, so nobody takes the requests any more.
    bool isClosed = false;

    bool Add(const std::shared_ptr<RemoteRequest>& request) {
        const std::scoped_lock lock(mutex);
        if (isClosed) return false;
        requests.push_back(request);
        arrived();
        return true;
    }

    void Serve(HANDLE pipe) {
        ++clients;
        std::string pending;
        ULONG process = 0;
        GetNamedPipeClientProcessId(pipe, &process);
        while (std::optional<std::string> line = ReadLine(pipe, pending)) {
            const auto request = std::make_shared<RemoteRequest>(std::move(*line), process);
            if (!Add(request) || !WriteAll(pipe, request->Wait(patience).value_or(kNoAnswer) + "\n")) break;
            FlushFileBuffers(pipe);
            request->MarkSent();
        }
        --clients;
        DisconnectNamedPipe(pipe);
        CloseHandle(pipe);
    }
};

RemoteChannel::~RemoteChannel() {
    if (!m_state) return;
    const std::scoped_lock lock(m_state->mutex);
    m_state->isClosed = true;
    m_state->arrived = nullptr;
}

bool RemoteChannel::Open(std::function<void()> arrived) {
    m_state = std::make_shared<State>();
    m_state->arrived = std::move(arrived);
    const std::wstring name = PipeOf(OwnId()), rule = OnlyThisUser();
    const HANDLE first = CreatePipeOf(name, rule, true);
    if (first == INVALID_HANDLE_VALUE) return false;
    std::thread([state = m_state, name, rule, first] {
        for (HANDLE pipe = first; pipe != INVALID_HANDLE_VALUE; pipe = CreatePipeOf(name, rule, false)) {
            if (ConnectNamedPipe(pipe, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED) std::thread([state, pipe] { state->Serve(pipe); }).detach();
            else CloseHandle(pipe);
        }
    }).detach();
    return true;
}

std::vector<std::shared_ptr<RemoteRequest>> RemoteChannel::Take() {
    if (!m_state) return {};
    const std::scoped_lock lock(m_state->mutex);
    return std::exchange(m_state->requests, {});
}

int RemoteChannel::Clients() const { return m_state ? m_state->clients.load() : 0; }
void RemoteChannel::SetPatience(double seconds) {
    if (m_state) m_state->patience = seconds;
}

// ─── The other editors ──────────────────────────────────────────────────────

std::vector<unsigned long> ListeningEditors() {
    std::vector<unsigned long> found;
    WIN32_FIND_DATAW pipe{};
    const HANDLE search = FindFirstFileW((std::wstring(kPipes) + L"*").c_str(), &pipe);
    if (search == INVALID_HANDLE_VALUE) return found;
    do {
        const std::wstring_view name = pipe.cFileName;
        if (!name.starts_with(kPipeName)) continue;
        const unsigned long process = std::wcstoul(pipe.cFileName + kPipeName.size(), nullptr, 10);
        if (process && PipeOf(process).ends_with(name) && !std::ranges::contains(found, process)) found.push_back(process);
    } while (FindNextFileW(search, &pipe));
    FindClose(search);
    std::ranges::sort(found);
    return found;
}

bool IsEditor(unsigned long process) {
    const HANDLE opened = process ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process) : nullptr;
    if (!opened) return false;
    wchar_t program[32767] = {};
    DWORD size = static_cast<DWORD>(std::size(program));
    const bool isKnown = QueryFullProcessImageNameW(opened, 0, program, &size);
    CloseHandle(opened);
    return isKnown && _wcsicmp(std::filesystem::path(program).filename().c_str(), OwnProgram().filename().c_str()) == 0;
}

std::optional<std::string> AskEditor(unsigned long process, const std::string& line) {
    const std::wstring name = PipeOf(process);
    HANDLE pipe = INVALID_HANDLE_VALUE;
    for (const ULONGLONG giveUp = GetTickCount64() + kPipeWait;;) {
        pipe = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (pipe != INVALID_HANDLE_VALUE) break;
        if (GetLastError() != ERROR_PIPE_BUSY || GetTickCount64() > giveUp) return std::nullopt;
        WaitNamedPipeW(name.c_str(), 100);
    }
    std::string pending;
    std::optional<std::string> answer;
    if (WriteAll(pipe, line + "\n")) answer = ReadLine(pipe, pending);
    CloseHandle(pipe);
    return answer;
}

} // namespace next
