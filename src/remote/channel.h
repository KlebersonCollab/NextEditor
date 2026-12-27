#pragma once
#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace next {

/// One line of text that another program sent, until it gets its line of answer.
class RemoteRequest {
public:
    explicit RemoteRequest(std::string line) : text(std::move(line)) {}
    void Answer(std::string line);
    /// Waits for the answer. Nothing when it takes longer than this.
    std::optional<std::string> Wait(double seconds);
    /// Call when the answer left.
    void MarkSent() { m_isSent = true; }
    bool IsSent() const { return m_isSent; }

    const std::string text;

private:
    std::mutex m_mutex;
    std::condition_variable m_arrived;
    std::optional<std::string> m_answer;
    std::atomic<bool> m_isSent = false;
};

/// Where other programs of the same user talk to this editor: the pipe \\.\pipe\UzEngine-Editor-<process>, with one line
/// of JSON for each request and one for each answer. Other users and other computers cannot open it.
class RemoteChannel {
public:
    ~RemoteChannel();
    /// Opens the pipe. `arrived` is called from another thread for each request. Returns false when Windows refuses.
    bool Open(std::function<void()> arrived);
    /// Requests that arrived since the last call, the oldest first.
    std::vector<std::shared_ptr<RemoteRequest>> Take();
    /// Programs that are connected now.
    int Clients() const;
    /// Seconds until a program is told that the editor does not answer.
    void SetPatience(double seconds);

private:
    struct State;
    /// Shared with the threads of the programs, which end with the process.
    std::shared_ptr<State> m_state;
};

} // namespace next
