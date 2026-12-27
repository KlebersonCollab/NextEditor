#pragma once
#include "platform/later.h"
#include "platform/process.h"
#include "plugins/plugin_files.h"
#include "plugins/plugin_source.h"
#include <map>
#include <string>
#include <vector>

namespace next {

class App;

struct PluginCommand {
    std::string id;
    std::string title;
    std::string detail;
};

/// One control that a plugin asked for. The editor draws it.
struct PluginWidget {
    std::string kind;
    std::string label;
    std::string text;
    float value = 0, minimum = 0, maximum = 1;
};

struct PluginPanel {
    std::string title;
    bool open = false;
    std::vector<PluginWidget> widgets;
    std::vector<PluginWidget> arriving;
    std::map<int, float> values;
    bool waiting = false;
    /// Revision of the scene that the widgets were drawn from.
    int drawnRevision = -1;
};

enum class PluginState { Off, Starting, Running, Failed };

/// A plugin in Lua or Python. Each one runs in its own process and only sends requests, which the editor checks,
/// applies as one step of undo and can refuse.
struct Plugin {
    std::string id;
    /// Its folder, and in it the file that runs, both from the root of the project.
    std::string folder;
    std::string path;
    /// Name of the file that runs.
    std::string file;
    std::string language;
    std::string name;
    std::string description;
    std::string version;
    PluginOrigin origin = PluginOrigin::Zip;
    std::string source;
    /// Comes with the editor and stands for one that would come from outside.
    bool isExample = false;
    /// An official plugin stays in the list also when it is not installed.
    bool installed = false;
    Later<PluginDownload> download;
    std::string downloadProblem;
    bool enabled = true;
    /// The person let it run on this computer. It is asked for each plugin that comes with a project.
    bool isAllowed = true;
    /// Version of an official plugin that is newer than the one here, empty when there is none.
    std::string newer;
    /// Of its files, to see when they change.
    uint64_t filesVersion = 0;
    PluginState state = PluginState::Off;
    std::string error;
    /// Where the error is, from the root of the project.
    std::string errorPath;
    int errorLine = 0;
    std::vector<PluginCommand> commands;
    std::vector<PluginPanel> panels;
    std::vector<std::vector<std::string>> requests;
    ChildProcess process;
    /// Seconds without an answer to something that was asked, -1 when nothing was.
    float waiting = -1;
    /// It waits for the editor, so its own time does not count.
    bool isCalling = false;
};

/// In one word: available, waiting (for the permission), off, starting, running or failed.
const char* StateName(const Plugin& plugin);

class Plugins {
public:
    /// Finds the examples of the studies, and starts those that are installed.
    void LoadExamples(App& app);
    /// Finds the plugins of the project, and starts those that the person allowed on this computer.
    void OpenProject(App& app);
    /// Reads the repositories of the official account again.
    void ReadOfficial();
    /// Downloads an official plugin and starts it.
    void Install(App& app, Plugin& plugin);
    /// Takes a plugin out. An official one goes back to the list of those that can be installed.
    void Remove(App& app, const std::string& id);
    /// Installs a package that the person confirmed. One with the same id is replaced. Returns false when it cannot be written.
    bool Add(App& app, const PluginPackage& package);
    /// Makes a plugin of the person from the template, and opens its code. Returns why it was not made.
    std::string Make(App& app, const std::string& name, bool isPython);
    /// Why a package cannot be added, empty when it can.
    std::string WhyNot(const PluginPackage& package) const;
    Plugin* Find(std::string_view id);
    const Plugin* Find(std::string_view id) const { return const_cast<Plugins*>(this)->Find(id); }
    void Update(App& app, float seconds);
    void SetEnabled(App& app, Plugin& plugin, bool enabled);
    /// Starts it again, with the files as they were saved.
    void Restart(App& app, Plugin& plugin);
    /// Restarts the plugin made from a file that was saved, if there is one.
    void FileSaved(App& app, const std::string& path);
    bool RunCommand(App& app, std::string_view id);
    /// The panels of all plugins that are open.
    void DrawPanels(App& app);

    std::vector<Plugin> all;
    GitHub github;
    /// What the last reading of the official account found, empty before the first.
    std::optional<OfficialList> official;
    bool IsReadingOfficial() const { return m_reading.IsWorking(); }

private:
    void ReadExamples(App& app, const std::string& folder, PluginOrigin origin);
    /// Follows the folder of the plugins, which the person, git and other programs change.
    void Look(App& app);
    void Follow(App& app, const PluginFolder& folder);
    /// Takes one whose folder is gone out of the list, or back to those that can be installed.
    void Drop(const std::string& id);
    void Allow(App& app, const Plugin& plugin, std::optional<bool> isOn);
    void ReceiveDownloads(App& app);
    void Draw(App& app, Plugin& plugin, PluginPanel& panel);
    void Receive(App& app, Plugin& plugin, const std::vector<std::string>& fields);
    void Apply(App& app, Plugin& plugin, const std::string& title, const std::string& group);
    /// Ends it. `file` is where the error is, from the folder of the plugin.
    void Fail(App& app, Plugin& plugin, std::string message, const std::string& file = {}, int line = 0);
    void SendScene(App& app, Plugin& plugin);
    void AskToDraw(App& app, Plugin& plugin, PluginPanel& panel, int pressed);

    Later<OfficialList> m_reading;
    PluginPermissions m_permissions;
    double m_nextLook = 0;
    /// Folders whose id is taken, which the person was told about.
    std::vector<std::string> m_doubled;
};

} // namespace next
