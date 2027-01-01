#pragma once
#include "machines/container.h"
#include "platform/later.h"
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace next {

class App;

/// The box of every question about a container. Only the person answers it, so no tool reaches a window with this name.
inline constexpr const char* kContainerQuestion = "###containerQuestion";

/// The container of the open project in the menus, the commands and the questions: docs/specs/remote-machines.md, Containers. What it
/// does is in a terminal (WorkOnContainer). A project without a devcontainer.json shows nothing of it.
class ContainerMenu {
public:
    /// Steps stand for the person here, where something of the person is at stake. Then nothing starts and nothing is answered.
    bool isDriven = false;

    /// Entries of the menu of a new terminal, under the shells of this computer.
    void DrawEntries(App& app);
    /// What can be done with the container of this file, in the menu of a right click on its terminal.
    void DrawDeedEntries(App& app, const std::filesystem::path& file);
    /// Opens a terminal in the container of this file, or of the first one.
    void Open(App& app, const std::filesystem::path& file = {});
    /// Asks, and then stops it, makes it anew or takes it away. Without a file it is the one of the terminal in front, or of the first file.
    void Ask(App& app, ContainerDeed deed, const std::filesystem::path& file = {});
    void UseImage(App& app);
    /// Opens the list of its ports. Without a file it is the same container as in Ask.
    void ShowPorts(App& app, const std::filesystem::path& file = {});
    bool HasFile(const App& app) const;
    bool CanUseImage(const App& app) const;
    /// The person is at the keys and trusts the folder. Asks for the trust when it is not there.
    bool MayStart(App& app);

    void DrawQuestion(App& app);
    bool IsAsking() const;
    /// For the checks.
    std::string State() const;

private:
    struct File {
        std::filesystem::path path;
        std::string name;
    };
    struct Found {
        std::filesystem::path folder;
        std::vector<File> files;
        bool hasDocker = false;
    };
    /// A question of the editor itself, before a deed.
    struct Deed {
        ContainerDeed deed;
        File file;
        bool andVolumes = false;
    };

    /// What the disk had at most two seconds ago, looked for on another thread. Empty until it is known.
    const Found& Look(const App& app) const;
    bool BeginBox(const std::string& title, const std::string& key);
    void EndBox();
    /// The button that says yes. Off for everybody else than the person, and in the first moment.
    bool Yes(App& app, const char* icon, const char* text);
    void DrawDeed(App& app);
    void DrawImage(App& app);
    void DrawOfWork(App& app);
    void DrawPortList(App& app);

    mutable Found m_found;
    mutable Later<Found> m_looking;
    mutable double m_lookedAt = -1;
    std::optional<Deed> m_deed;
    std::optional<std::string> m_image;
    /// The container whose ports are on the screen.
    std::optional<File> m_ports;
    std::string m_problem;
    /// What the box asks now, and since when.
    std::string m_shown;
    double m_shownAt = 0;
    bool m_mayAnswer = false;
};

} // namespace next
