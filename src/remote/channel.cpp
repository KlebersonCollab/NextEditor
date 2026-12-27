#include "remote/channel.h"
#include "platform/process.h"
#include <chrono>
#include <thread>
#include <utility>
#include <windows.h>

#include <sddl.h>

namespace next {
namespace {

constexpr DWORD kPipeSize = 1 << 16;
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
    const HANDLE pipe = CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX | (isFirst ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0), PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, PIPE_UNLIMITED_INSTANCES, kPipeSize, kPipeSize, 0, &security);
    LocalFree(security.lpSecurityDescriptor);
    return pipe;
}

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
        while (std::optional<std::string> line = ReadLine(pipe, pending)) {
            const auto request = std::make_shared<RemoteRequest>(std::move(*line));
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
    const std::wstring name = L"\\\\.\\pipe\\UzEngine-Editor-" + std::to_wstring(OwnId()), rule = OnlyThisUser();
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

} // namespace next
