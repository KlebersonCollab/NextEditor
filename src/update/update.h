#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace next {

class App;

/// The editor in use runs from <folder>/app/current, and a build goes to <folder>/zig-out/bin, so that they never touch the
/// same files. nextupdate.exe changes one for the other. See docs/specs/update-and-reopen.md.
inline constexpr const char* kAppFolder = "app";
inline constexpr const char* kCurrentFolder = "current";
/// In the folder of what the editor remembers: a file for each window, named by its process, with the folder that is open.
inline constexpr const char* kWindowsFolder = "windows";

/// Says, while it exists, what this window has open. The updater reads it to open every window again.
class WindowEntry {
public:
    WindowEntry(const std::filesystem::path& store, const std::filesystem::path& folder);
    ~WindowEntry();
    WindowEntry(const WindowEntry&) = delete;
    WindowEntry& operator=(const WindowEntry&) = delete;

private:
    std::filesystem::path m_file;
};

/// Brings the window that has this folder open to the front, because two windows would write over the session of each other.
/// Returns if there is one.
bool ShowWindowOf(const std::filesystem::path& store, const std::filesystem::path& folder);

/// Returns if the last window of this folder ended without closing, as when its process was killed or the computer lost its
/// power, and forgets it. To ask before this window has its own entry.
bool WasCutOff(const std::filesystem::path& store, const std::filesystem::path& folder);

/// Looks for a newer build, and restarts the editor into it.
class Updates {
public:
    /// `store` is the folder of what the editor remembers, and `carried` the arguments that every window of it gets.
    void Open(const std::filesystem::path& store, std::vector<std::string> carried);
    /// Looks at the folder of the builds now and then. Call once per frame.
    void Update(double now);
    /// A build that is not the one in use.
    bool HasNew() const { return !m_build.empty(); }
    /// Closes this window and opens it again, with the new build when there is one. Everything that is open comes back.
    void Restart(App& app);
    const std::vector<std::string>& Carried() const { return m_carried; }

private:
    std::filesystem::path m_store;
    std::vector<std::string> m_carried;
    /// Folder of the new build, empty when there is none.
    std::filesystem::path m_build;
    double m_nextLook = 0;
};

/// Tells the updater that started this window that it opened. `name` came with --ready.
void SayReady(const std::string& name);

} // namespace next
