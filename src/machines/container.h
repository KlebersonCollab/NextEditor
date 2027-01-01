#pragma once
#include "machines/docker.h"
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

/// Makes, starts, stops and takes away the container of a project: docs/specs/remote-machines.md, Life. It draws nothing and asks
/// nobody by itself: who has the window shows its question and gives the answer of the person.
namespace next {

/// What a container needs of this PC to use its card, besides WSL 2, which Docker knows.
struct CardOfPc {
    bool isThere = false;
    bool hasDriver = false;
};

struct ContainerPlaces {
    std::filesystem::path docker;
    /// Folder of what the editor remembers, for the answers of the person. Empty keeps none.
    std::filesystem::path store;
    std::filesystem::path project;
    std::filesystem::path file;
    /// For the tests. Without it this PC is looked at.
    std::optional<CardOfPc> card = {};
};

enum class ContainerDeed { Open, Rebuild, Stop, TakeAway, TakeAwayWithVolumes };

struct ContainerQuestion {
    enum class Kind { StartDocker, Features, Reaches };
    Kind kind = Kind::Reaches;
    std::string text;
    std::vector<ContainerReach> reaches;
};
/// Without is for Features and Reaches.
enum class ContainerAnswer { Yes, Without, No };

/// A container that runs, and how a terminal goes into it.
struct ReadyContainer {
    std::string context;
    /// Without the name of a run, which each terminal has of its own.
    ContainerRun run;
    /// Variables that remoteEnv takes away.
    std::vector<std::string> without;
    /// What the file says of ports, for ContainerPorts.
    PortRules ports;
    bool stopsWithWindow = true;
    /// Something the person should know, such as that it is older than its file.
    std::string notice;
};

/// One deed, on a thread of its own. Ending the editor ends what it runs here.
class ContainerWork {
public:
    /// `attaches` is for the first terminal of a window, which runs postAttachCommand.
    void Start(ContainerDeed deed, const ContainerPlaces& places, bool attaches);
    /// What it said since the last call, for a terminal.
    std::string TakeText();
    /// The thread waits for the answer. The same one until then.
    std::optional<ContainerQuestion> Question() const;
    void Answer(ContainerAnswer answer);
    /// The container, once, when a terminal can open. Commands after waitFor can still run then.
    std::optional<ReadyContainer> TakeReady();
    bool IsOver() const;
    /// Why it ended before its end. Empty when it did not, and after a No of the person.
    std::string Problem() const;
    bool WasRefused() const;
    /// Ends it at the next place where nothing is left half done.
    void Stop();

    struct State;

private:
    std::shared_ptr<State> m_state;
};

/// The number of a project in our labels.
std::string NumberOfProject(const std::filesystem::path& project);
/// Name of a file of a project in menus and questions, as one short line: of the file itself, of its folder, or of the project.
std::string NameOfContainer(const std::filesystem::path& project, const std::filesystem::path& file);
/// Arguments of docker for a terminal in it. `run` is of letters and digits.
Arguments TerminalArguments(const ReadyContainer& ready, const std::string& run);

} // namespace next
