#include "update/update.h"
#include "app/app.h"
#include "platform/files.h"
#include "platform/host.h"
#include "platform/process.h"
#include <chrono>
#include <windows.h>

namespace next {
namespace {

namespace fs = std::filesystem;

constexpr double kLookEvery = 2;
/// A build that was written just now may not have all of its files yet.
constexpr std::chrono::seconds kSettled{2};
constexpr const char* kUpdater = "nextupdate.exe";

/// Folder that holds current/, empty when this program does not run from there, such as in a check.
fs::path AppFolder() {
    const fs::path own = OwnProgram().parent_path();
    return own.filename() == kCurrentFolder ? own.parent_path() : fs::path();
}

/// Copies keep the time of the file, so another time is another build.
bool IsAnotherBuild(const fs::path& program) {
    std::error_code problem;
    const fs::file_time_type time = fs::last_write_time(program, problem);
    if (problem || fs::file_time_type::clock::now() - time < kSettled) return false;
    return time > fs::last_write_time(OwnProgram(), problem);
}

/// The window of an editor, visible or not. Null when the process ended, also when Windows gave its number to another program.
HWND WindowOf(unsigned long process) {
    for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, L"NextEditor", nullptr));) {
        DWORD owner = 0;
        GetWindowThreadProcessId(window, &owner);
        if (owner == process) return window;
    }
    return nullptr;
}

/// The process that wrote an entry, or 0 when its window has another folder.
unsigned long EditorOf(const fs::path& entry, const fs::path& folder) {
    const std::string opened = ReadFile(entry);
    std::error_code isGone;
    if (folder.empty() ? !opened.empty() : !fs::equivalent(PathFrom(opened), folder, isGone)) return 0;
    return std::strtoul(PathText(entry.filename()).c_str(), nullptr, 10);
}

} // namespace

WindowEntry::WindowEntry(const fs::path& store, const fs::path& folder) {
    if (store.empty()) return;
    m_file = store / kWindowsFolder / std::to_string(OwnId());
    WriteWhole(m_file, PathText(folder));
}

WindowEntry::~WindowEntry() {
    std::error_code problem;
    if (!m_file.empty()) fs::remove(m_file, problem);
}

bool ShowWindowOf(const fs::path& store, const fs::path& folder) {
    if (store.empty() || folder.empty()) return false;
    std::error_code problem;
    for (const fs::directory_entry& entry : fs::directory_iterator(store / kWindowsFolder, problem)) {
        // The entry of an editor that was killed stays, so the window itself has to be there.
        const unsigned long process = EditorOf(entry.path(), folder);
        const HWND window = process ? WindowOf(process) : nullptr;
        if (!window || !IsWindowVisible(window)) continue;
        if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
        SetForegroundWindow(window);
        return true;
    }
    return false;
}

bool WasCutOff(const fs::path& store, const fs::path& folder) {
    if (store.empty()) return false;
    std::vector<fs::path> left;
    std::error_code problem;
    for (const fs::directory_entry& entry : fs::directory_iterator(store / kWindowsFolder, problem))
        if (const unsigned long process = EditorOf(entry.path(), folder); process && !WindowOf(process)) left.push_back(entry.path());
    for (const fs::path& entry : left) fs::remove(entry, problem);
    return !left.empty();
}

void Updates::Open(const fs::path& store, std::vector<std::string> carried) {
    m_store = store;
    m_carried = std::move(carried);
}

void Updates::Update(double now) {
    if (now < m_nextLook) return;
    m_nextLook = now + kLookEvery;
    const fs::path app = AppFolder();
    const fs::path build = app.parent_path() / "zig-out/bin";
    m_build = !app.empty() && IsAnotherBuild(build / OwnProgram().filename()) ? build : fs::path();
}

void Updates::Restart(App& app) {
    if (app.host.mayClose && !app.host.mayClose()) return; // the person has to decide first
    const fs::path own = OwnProgram(), folder = AppFolder();
    fs::path updater = own.parent_path() / kUpdater;
    std::vector<std::string> arguments{"--editor", std::to_string(OwnId())};
    if (app.HasFolder()) arguments.insert(arguments.end(), {"--folder", PathText(app.folder)});
    if (!m_store.empty()) arguments.insert(arguments.end(), {"--windows", PathText(m_store / kWindowsFolder)});
    if (app.host.IsHidden()) arguments.insert(arguments.end(), {"--quiet", "yes"});
    for (const std::string& argument : m_carried) arguments.insert(arguments.end(), {"--with", argument});
    if (folder.empty()) {
        arguments.insert(arguments.end(), {"--program", PathText(own)});
    } else {
        // It runs from outside of the folder that it moves.
        std::error_code problem;
        fs::copy_file(updater, folder / kUpdater, fs::copy_options::overwrite_existing, problem);
        if (problem) return app.Notify(LogLevel::Error, "Update", "The updater could not be copied: " + problem.message());
        updater = folder / kUpdater;
        arguments.insert(arguments.end(), {"--app", PathText(folder)});
        if (HasNew()) arguments.insert(arguments.end(), {"--from", PathText(m_build)});
    }
    if (!OpenProgram(updater, arguments)) return app.Notify(LogLevel::Error, "Update", PathText(updater) + " could not be started");
    app.remote.CloseSoon(); // the agent that asked gets its answer first
}

void SayReady(const std::string& name) {
    const HANDLE ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, PathFrom(name).c_str());
    if (!ready) return;
    SetEvent(ready);
    CloseHandle(ready);
}

} // namespace next
