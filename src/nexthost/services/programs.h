#pragma once
#include "nexthost/services/keys.h"
#include "nexthost/services/service.h"
#include "platform/json_text.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

/// The address on this computer where the programs of the developer ask the services of the person, without a key. It speaks as the
/// chat completions of OpenAI. Each project has its own token, and without one nothing listens. See docs/specs/ai-services.md.
namespace next::services {

struct ProgramQuestion {
    /// Folder of the project whose token came.
    std::string project;
    /// "auto", a service or the model that the person chose for one.
    std::string model;
    std::vector<Work::Message> messages;
    /// 0 for the most that there is.
    int mostWritten = 0;
};

struct ProgramAnswer {
    /// Of HTTP. Another one than 200 has the reason in `text`.
    int status = 200;
    std::string text, service = {}, model = {}, cost = {};
    int64_t tokensIn = 0, tokensOut = 0;
    /// It ends at the limit of what is written.
    bool isCut = false;
};

/// A question of a program, between the thread of its connection and the one of the host.
class ProgramRequest {
public:
    explicit ProgramRequest(ProgramQuestion asked) : question(std::move(asked)) {}
    void Give(ProgramAnswer answer);
    /// Nothing while there is no answer.
    std::optional<ProgramAnswer> Wait(std::chrono::milliseconds most);

    const ProgramQuestion question;
    /// The program closed its connection, so nobody waits for the answer.
    std::atomic<bool> hasLeft = false;

private:
    std::mutex m_mutex;
    std::condition_variable m_isThere;
    std::optional<ProgramAnswer> m_answer;
};

/// The tokens, and the listener while there is one. All of it is called on the thread of the host, and `take` on another one.
class ProgramAddress {
public:
    using Take = std::function<void(std::shared_ptr<ProgramRequest>)>;
    void Open(const std::filesystem::path& store, Take take);
    /// Listens while a project has a token, and tries again when it could not.
    void Update();
    /// Takes a token that a window made and sealed, in the place of the one of before. Throws when it could not be kept.
    void Allow(const std::string& project, const std::string& sealed);
    void Forget(const std::string& project);
    /// {"address", "problem", "projects"}. Never a token.
    Json State() const;

private:
    struct Door;
    void Refresh();
    static void Accept(const std::shared_ptr<Door>& door);

    KeyBook m_tokens;
    std::filesystem::path m_store;
    Take m_take;
    std::shared_ptr<Door> m_door;
    /// The one of before, so that what a program has written down stays right. 0 for any.
    unsigned short m_port = 0;
    double m_nextTry = 0;
    std::string m_problem;
};

} // namespace next::services
