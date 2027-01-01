#pragma once
#include "machines/port_rules.h"
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

/// The ports of a container, opened here: docs/specs/remote-machines.md, Ports. The program nextbox in the container carries the
/// connections, and everything here listens on 127.0.0.1 only. Nothing of it draws.
namespace next {

struct ContainerPort {
    unsigned short inside = 0;
    /// The number on 127.0.0.1 here. 0 when it is not open here.
    unsigned short here = 0;
    std::string label;
    /// Something listens on it in the container.
    bool isInside = false;
    /// Of the file, so it is open also while nothing listens inside.
    bool isOfFile = false;
    /// Why it is not open here.
    std::string problem;
};

struct PortPlaces {
    std::filesystem::path docker;
    /// The context of Docker that the container is in. Empty is the one of now.
    std::string context;
    std::string container;
    /// Where nextbox-x86_64 and nextbox-aarch64 are: beside the editor.
    std::filesystem::path programs;
};

/// The link to one container. Every call returns at once. When this object goes away, all its connections end.
class ContainerPorts {
public:
    ContainerPorts() = default;
    ~ContainerPorts() { End(); }
    ContainerPorts(const ContainerPorts&) = delete;
    ContainerPorts& operator=(const ContainerPorts&) = delete;

    /// Once. The container is one of ours, which the caller looked at.
    void Start(const PortPlaces& places, const PortRules& rules);
    /// Goes up with each change of what List, Problem or EndOf say, so that a window asks for them only then.
    unsigned long long Changes() const;
    /// nextbox answered. Before it the ports of the file are in the list, and not open. It is false again for a moment when nextbox died
    /// and starts anew.
    bool IsReady() const;
    /// It is over: the container stopped, or nextbox does not run in it. Nothing listens here any more.
    bool IsOver() const;
    std::string Problem() const;

    /// By number. Those with the rule Ignore are in it too, closed.
    std::vector<ContainerPort> List() const;
    /// The ports that opened by themselves since the last call and that the person should hear of, by their number inside.
    std::vector<unsigned short> TakeNews();
    /// Opens a port here, also one where nothing listens inside yet. `here` of 0 is the same number, or the next one that is free.
    void Open(unsigned short inside, unsigned short here = 0);
    /// Closes it and its connections. It stays closed until Open.
    void Close(unsigned short inside);

    enum class RunEnd { None, Ending, Ended, Left };
    /// Ends all that has NEXT_RUN=<run> inside, gently, and after 5 seconds for sure. It goes on also when this object goes away, and
    /// without nextbox a shell in the container does it.
    void EndRun(const std::string& run);
    /// Left is also for a run that could not be looked at, or a container that went away meanwhile.
    RunEnd EndOf(const std::string& run) const;

    void End();

    struct State;

private:
    std::shared_ptr<State> m_state;
};

} // namespace next
