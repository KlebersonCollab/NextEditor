#pragma once
#include "nexthost/part.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace next {

/// Waits for the runs of GitHub after a push from the folder of a window, and tells the host how they ended, as ci.failed or ci.passed.
/// GitHub is asked only between such a push and the end of its runs. See docs/specs/assistant.md.
class CiWatch {
public:
    void Update(HostBase& host);
    /// Forgets the pushes and asks nothing.
    void Stop();

private:
    struct Push {
        std::string folder, project;
        /// "owner/name" at github.com.
        std::string repository;
        std::string branch, commit;
        int64_t time = 0;
        double nextAsk = 0;
        int silences = 0;
        /// Its runs ended, or nobody waits for them any more. It stays for a while, so that it is not taken for a new one.
        bool isOver = false;
        std::function<Json()> answer = {};
    };

    void TakePushes(HostBase& host);
    static void AskAbout(HostBase& host, Push& push);
    static void TakeRuns(HostBase& host, Push& push, const Json& answer);

    std::vector<Push> m_pushes;
    /// The look at the folders that runs now.
    std::function<Json()> m_look;
    double m_nextLook = 0;
    /// A push from before is no news. 0 while it does not watch.
    int64_t m_since = 0;
};

} // namespace next
