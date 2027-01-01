#include "nexthost/team/team.h"

/// What the page asks of the graphics card that this PC lends.
namespace next::team {
namespace {

constexpr HostRoles kForWindows = static_cast<HostRoles>(HostRole::Window);

Json Done(HostBase& host, const std::string& problem) {
    if (!problem.empty()) throw std::runtime_error(problem);
    host.Wake();
    return Json::object();
}

} // namespace

std::vector<HostOperation> Team::LendOperations() {
    const auto check = [this](const HostCall&) {
        CheckOrder();
        if (m_state != State::Member) throw std::runtime_error("This PC is in no network");
    };
    return {
        Pressed("team.lend", "Lends the 3D script of this PC to a person of the team: so many minutes of the graphics card for a `day` and for a `week`, with all their PCs together. 0 for both takes it away.", R"({"press": {"type": "string"}, "person": {"type": "string"}, "day": {"type": "number"}, "week": {"type": "number"}})", {"press", "person", "day", "week"}, check,
            [this](HostBase& host, const HostCall& call) { return Done(host, m_lender.Lend(call.Get<std::string>("person", ""), {call.Get<double>("day", 0), call.Get<double>("week", 0)})); }),
        Pressed("team.lend-away", "If what is lent begins only after 10 minutes without mouse and keyboard.", R"({"press": {"type": "string"}, "on": {"type": "boolean"}})", {"press", "on"}, check,
            [this](HostBase& host, const HostCall& call) { return Done(host, m_lender.SetOnlyAway(call.Get<bool>("on", true))); }),
        Pressed("team.lend-stop", "Ends what the graphics card makes for somebody else, or takes it out of the queue.", R"({"press": {"type": "string"}, "id": {"type": "string"}})", {"press", "id"}, check,
            [this](HostBase& host, const HostCall& call) { return Done(host, m_lender.Stop(call.Get<std::string>("id", ""))); }),
        {"team.lending", "`mine` is what this PC lends: to whom, how much of it they used, and what is there now.", "{}", {}, RemoteEffect::Reads, kForWindows, [this](HostBase&, HostCall&) -> std::optional<Json> { return Json{{"mine", m_lender.Board()}}; }, true},
        {"team.lend-uses", "The newest 200 `lines` of what this PC lent, and the `sums` in minutes of each person for this day, week and month.", "{}", {}, RemoteEffect::Reads, kForWindows, [this](HostBase&, HostCall&) -> std::optional<Json> { return m_lender.History(); }, true},
    };
}

} // namespace next::team
