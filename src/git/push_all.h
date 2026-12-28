#pragma once
#include "git/repositories.h"
#include "platform/later.h"
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace next {

class App;

enum class PushOutcome {
    /// Its turn has not come.
    Waiting,
    Sending,
    Sent,
    /// It had no commit to send.
    Nothing,
    Failed,
    /// Left out, because a submodule in it could not be sent.
    Held,
    Stopped,
};

/// One repository of a push and what happened to it.
struct PushStep {
    Repository repository;
    PushOutcome outcome = PushOutcome::Waiting;
    /// "3 commits went to origin/main"
    std::string text;
    /// The last lines of git and of the hooks, when it failed.
    std::vector<std::string> output;
};

struct PushReport {
    std::vector<PushStep> steps;
    /// Nothing is sent, and the remotes only say what they would take.
    bool isRehearsal = false;
    bool isOver = false;
    /// Every commit that could be sent is on its remote.
    bool IsGood() const;
};

/// Pushes the repository of the open folder with its submodules: the deepest first, because each one names a revision of those
/// inside of it. Never with force and never without the hooks, which can take many minutes, so all of it runs on another
/// thread and there is no limit of time.
class PushAll {
public:
    /// Takes what the push said, and looks at the repositories again now and then while somebody asks for them. Call once per frame.
    void Update(App& app, double now);

    /// What a push would find. Asking for it in each frame keeps it new.
    const std::vector<Repository>& Repositories();
    /// Looks again at once. Looks() grows when it is done.
    void LookNow();
    int Looks() const { return m_looks; }

    /// Returns what is in the way, empty when it began.
    std::string Start(App& app, bool isRehearsal);
    /// Ends git and its hooks. What a remote already has stays there.
    void Stop();
    bool IsRunning() const { return m_run != nullptr; }
    /// The push that runs or the last one. Without steps when there was none.
    const PushReport& Report() const { return m_report; }

    /// What the thread of the push and the window share. Only push_all.cpp knows it.
    struct Run;

private:
    std::shared_ptr<Run> m_run;
    PushReport m_report;
    std::vector<Repository> m_repositories;
    Later<std::vector<Repository>> m_looking;
    std::filesystem::path m_lookedAt;
    double m_nextLook = 0;
    int m_looks = 0;
    bool m_isAsked = false;
};

} // namespace next
