#pragma once
#include "nexthost/part.h"
#include "platform/secret_text.h"
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace next::team {

/// The program that connects this computer with the others: nextlink, by the lines of link/README.md. It runs only while a network
/// needs it, comes back after a fall, and ends with its input.
class Link {
public:
    enum class State { None, Starting, On, Stopped };

    Link();
    ~Link();

    /// From now on there is one. `isAgain` is the press of the person after it was stopped.
    void Start(HostBase& host, bool isAgain = false);
    /// The input is closed, so that the others hear of the end at once. It is given a moment for that.
    void Stop();
    /// Starts again what fell, when its pause is over, and lets go of what ended. True when it has just been started: it knows
    /// nothing then, and the first order is `open`.
    bool Update(HostBase& host);
    /// The lines that came. When the program fell, `hasFallen` is true and the last line of its errors is in the log.
    std::vector<Json> Take(HostBase& host, bool& hasFallen);

    void Say(const Json& order);
    /// An order that is text already.
    void SayText(std::string order) { Give(std::move(order) + "\n"); }
    /// The same with one member more, which is a secret. It is put together only while it is written.
    void Say(const Json& order, std::string_view name, std::string_view secret);

    State Now() const { return m_state; }
    /// It answered `open`.
    void SetOn() { m_state = State::On; }
    unsigned long Process() const;
    /// It cannot work, so it stays away until the press of the person.
    void GiveUp(std::string problem);
    /// Why it is stopped, for the page.
    const std::string& Problem() const { return m_problem; }

private:
    struct Run;

    void Launch(HostBase& host);
    void Give(std::string line);

    State m_state = State::None;
    std::shared_ptr<Run> m_run;
    /// Those that were told to end, with the time when they are ended by force.
    std::vector<std::pair<std::shared_ptr<Run>, double>> m_ending;
    /// When it fell, in the last ten minutes.
    std::deque<double> m_falls;
    /// When it starts again, 0 when it runs or stays away.
    double m_startsAt = 0;
    std::string m_problem;
};

} // namespace next::team
