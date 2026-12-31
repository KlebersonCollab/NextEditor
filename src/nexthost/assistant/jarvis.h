#pragma once
#include "nexthost/part.h"
#include <deque>

namespace next {

/// The part of the host that keeps the bar of the assistant alive and tells it what to show. See docs/specs/assistant.md.
class Jarvis : public HostPart {
public:
    ~Jarvis() override;
    std::vector<HostOperation> Operations() override;
    void Open(HostBase& host) override;
    void Update(HostBase& host) override;
    void TakeEvent(HostBase& host, const HostEvent& event) override;
    void Describe(Json& status) const override;

private:
    std::optional<Json> GiveState(HostBase& host, HostCall& call);
    std::optional<Json> ShowBar(HostBase& host, HostCall& call);
    std::optional<Json> HideBar(HostBase& host, HostCall& call);
    std::optional<Json> OpenWindow(HostBase& host, HostCall& call);

    void StartBar(HostBase& host);
    /// Looks at how the bar ended.
    void LookAtBar(HostBase& host);
    void Forget();
    /// Makes the state again. The bar that waits gets it only when it is another one.
    void Renew(HostBase& host);
    void Keep(HostBase& host) const;

    /// Of the bar, null while none runs.
    void* m_bar = nullptr;
    unsigned long m_process = 0;
    /// When it fell, in seconds.
    std::deque<double> m_falls;
    bool m_isStopped = false;
    /// The bar closed for an update. It comes back with the first window of the new build, or at this time.
    double m_waitsUntil = 0;
    int m_settings = -1;

    long long m_opens = 1;
    bool m_isShown = true;
    bool m_isAsked = false;
    Json m_state;
    /// Of the state. It begins with the time, so a bar of the host of before never has the same one.
    long long m_version = 0;
};

} // namespace next
