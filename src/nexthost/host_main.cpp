#include "nexthost/places.h"
#include "nexthost/server.h"
#include "platform/crash_report.h"
#include "platform/files.h"
#include "platform/process.h"
#include "settings/settings.h"
#include <cstdlib>
#include <cwchar>
#include <windows.h>

#include <shellapi.h>

/// nexthost.exe: the one program of the editor that is alive while no window is. A window starts it.
///
///   --store <folder>       folder of what the editor remembers; without it, the one of the person
///   --editor <program>     the editor whose windows it serves; without it, the one beside this program
///   --set <name>=<value>   a setting for this time
///
/// For checks:
///   --owner <process>      ends with this process, and takes the windows that nobody sees
///   --hidden               nothing that it starts shows itself
///   --idle <seconds>       how long it stays when nothing needs it
namespace {

namespace fs = std::filesystem;

constexpr int kWrongUse = 2, kIsNotFirst = 3;

struct Arguments {
    next::HostServer::Options host;
    std::vector<std::string> forced;
    std::string crashReport;
    fs::path log;
    bool isUnderstood = true;
};

Arguments Parse() {
    Arguments arguments;
    int count = 0;
    wchar_t** values = CommandLineToArgvW(GetCommandLineW(), &count);
    for (int i = 1; i < count && arguments.isUnderstood; ++i) {
        const std::wstring_view name = values[i];
        if (name == L"--hidden") {
            arguments.host.isHidden = true;
            continue;
        }
        if (name.empty()) continue; // a report of a crash has the folder that was open at its end, and the host has none
        if (++i >= count) {
            arguments.isUnderstood = false;
            break;
        }
        const fs::path value = values[i];
        const std::u8string letters = value.u8string();
        const std::string text(letters.begin(), letters.end());
        if (name == L"--store") arguments.host.store = fs::absolute(value);
        else if (name == L"--editor") arguments.host.editor = fs::absolute(value);
        else if (name == L"--owner") arguments.host.owner = std::wcstoul(values[i], nullptr, 10);
        else if (name == L"--idle") arguments.host.idle = std::wcstod(values[i], nullptr);
        else if (name == L"--set") arguments.forced.push_back(text);
        else if (name == L"--crash-report") arguments.crashReport = text;
        else if (name == L"--log") arguments.log = value;
        else arguments.isUnderstood = false;
    }
    LocalFree(values);
    return arguments;
}

/// The settings are read as the editor does, without the shortcuts, which only the editor knows.
bool PrepareSettings(const Arguments& arguments) {
    next::Settings& settings = next::GetSettings();
    if (!settings.Declare(next::OwnProgram().parent_path() / next::nexthost::kDefaults).empty()) return false;
    settings.Open(arguments.host.store / "settings.json", {});
    for (const std::string& assignment : arguments.forced) settings.Force(assignment);
    return true;
}

} // namespace

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    Arguments arguments = Parse();
    if (!arguments.crashReport.empty()) return next::WriteCrashReport(arguments.crashReport, arguments.log, {}, {});
    const wchar_t* data = _wgetenv(L"APPDATA");
    const fs::path ofPerson = data ? fs::path(data) / "NextEditor" : fs::path();
    next::HostServer::Options& host = arguments.host;
    const bool isCheck = host.isHidden || host.owner;
    if (host.store.empty() && !isCheck) host.store = ofPerson;
    // A check never has to do with what the person has, not even by mistake.
    if (!arguments.isUnderstood || host.store.empty() || (isCheck && next::HostIdOf(host.store) == next::HostIdOf(ofPerson))) return kWrongUse;
    if (host.editor.empty()) host.editor = next::OwnProgram().parent_path() / "nexteditor.exe";

    // They are of the window that started it, and what the host starts is not of that window.
    for (const wchar_t* name : {L"NEXTEDITOR", L"SSH_ASKPASS", L"SSH_ASKPASS_REQUIRE"}) SetEnvironmentVariableW(name, nullptr);
    next::StartCrashReports(host.store / "reports", true);
    if (!PrepareSettings(arguments)) return kWrongUse;
    // Never destroyed: threads that wait for a program may still use it while the process ends.
    auto* server = new next::HostServer(host, next::nexthost::BuildOf(next::OwnProgram()));
    return server->Run() ? EXIT_SUCCESS : kIsNotFirst;
}
