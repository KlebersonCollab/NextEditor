/// A docker.exe for the tests: no Docker, no network, nothing of this PC is touched. What it has is state.json in the folder of the variable
/// FAKE_DOCKER, and each call is a line of log.jsonl there. A program "in a container" is one of the sh of Git, in the folder of the mount.
/// Files there that change what it does: stopped, context (the host), windows, wide (ps forgets its filters), fail.json {"create": times},
/// slow.json {"create": milliseconds}. As "Docker Desktop.exe" it takes `stopped` away. With the variable FAKE_BOX the nextbox of a container
/// that runs is fake_box.py.
#include "fake_box.h"
#include "platform/files.h"
#include "platform/json_text.h"
#include "platform/process.h"
#include <cstdio>
#include <format>
#include <fstream>
#include <windows.h>
#include <tlhelp32.h>

namespace {

using namespace next;
namespace fs = std::filesystem;
using Words = std::vector<std::string>;

fs::path g_folder;

struct Failure {
    std::string text;
};

bool Has(const char* name) { return fs::exists(g_folder / name); }
Json Load(const char* name) {
    const Json all = Json::parse(ReadFile(g_folder / name), nullptr, false);
    return all.is_object() ? all : Json::object();
}

/// Reads the state, lets `change` work with it, and writes it again. One call at a time.
template <typename Change>
void With(Change change) {
    const FileTurn turn(g_folder / "state.json", 20000);
    Json state = Load("state.json");
    for (const char* part : {"containers", "images", "volumes", "runs"})
        if (!state.contains(part)) state[part] = Json::object();
    change(state);
    WriteWhole(g_folder / "state.json", state.dump(1));
}

std::string NewId(Json& state) {
    const int count = state.value("count", 0) + 1;
    state["count"] = count;
    return std::format("{:012x}{:052x}", 0xabc000000000ull + static_cast<unsigned long long>(count), count);
}

/// The options of docker that are followed by a value in another argument.
bool TakesValue(const std::string& option) {
    for (const char* each : {"--mount", "--env", "-e", "--user", "--cap-add", "--security-opt", "--label", "--entrypoint", "--name", "--workdir", "--detach-keys", "--filter", "--tag", "--file", "--build-arg", "--cache-from", "--target", "--progress", "--format", "--memory", "--gpus"})
        if (option == each) return true;
    return false;
}

struct Parsed {
    std::vector<std::pair<std::string, std::string>> options;
    Words words;
};
/// The options end at the first word, as for create and exec.
Parsed Parse(const Words& all, size_t from) {
    Parsed parsed;
    for (size_t i = from; i < all.size(); ++i) {
        if (!parsed.words.empty() || !all[i].starts_with("-")) parsed.words.push_back(all[i]);
        else if (TakesValue(all[i]) && i + 1 < all.size()) parsed.options.emplace_back(all[i], all[i + 1]), ++i;
        else parsed.options.emplace_back(all[i], "");
    }
    return parsed;
}

std::string PartOf(const std::string& mount, const std::string& key) {
    for (size_t from = 0; from <= mount.size();) {
        const size_t end = std::min(mount.find(',', from), mount.size());
        if (const std::string pair = mount.substr(from, end - from); pair.starts_with(key + "=")) return pair.substr(key.size() + 1);
        from = end + 1;
    }
    return "";
}

bool Matches(const Json& labels, const Parsed& parsed) {
    if (Has("wide")) return true;
    for (const auto& [option, value] : parsed.options) {
        if (option != "--filter") continue;
        const std::string pair = value.substr(value.find('=') + 1);
        const size_t middle = pair.find('=');
        if (!labels.is_object() || labels.value(pair.substr(0, middle), "") != pair.substr(middle + 1)) return false;
    }
    return true;
}

Json& Container(Json& state, const std::string& id) {
    if (!state["containers"].contains(id)) throw Failure{"No such container: " + id};
    return state["containers"][id];
}

void Create(const Parsed& parsed) {
    With([&](Json& state) {
        const std::string image = parsed.words.at(0);
        if (!state["images"].contains(image)) throw Failure{"No such image: " + image};
        const Json from = state["images"][image];
        Json labels = from["Config"].value("Labels", Json()), variables = Json::array({"PATH=/usr/bin:/bin"}), mounts = Json::array();
        if (!labels.is_object()) labels = Json::object();
        std::string name;
        for (const auto& [option, value] : parsed.options) {
            if (option == "--label") labels[value.substr(0, value.find('='))] = value.substr(value.find('=') + 1);
            if (option == "--env") variables.push_back(value);
            if (option == "--name") name = value;
            if (option != "--mount") continue;
            mounts.push_back(value);
            if (const std::string volume = PartOf(value, "source"); PartOf(value, "type") == "volume" && !state["volumes"].contains(volume)) state["volumes"][volume] = Json::object();
        }
        for (const Json& each : state["containers"])
            if (!name.empty() && each["Name"] == "/" + name) throw Failure{"Conflict. The container name \"/" + name + "\" is already in use"};
        const std::string id = NewId(state);
        state["containers"][id] = {{"Id", id}, {"Created", std::format("2026-01-01T00:{:02}:00Z", state["count"].get<int>())}, {"Name", "/" + (name.empty() ? "calm_" + id.substr(0, 12) : name)}, {"Image", from["Id"]},
                                   {"State", {{"Running", false}}}, {"Config", {{"Image", image}, {"Labels", labels}, {"Env", variables}}}, {"Mounts", mounts}};
        std::puts(id.c_str());
    });
}

/// The nextbox in a container that stops ends with it.
void LetBoxRun(bool runs) {
    const wchar_t* folder = _wgetenv(L"FAKE_BOX_FOLDER");
    if (!folder) return;
    if (const fs::path gone = fs::path(folder) / "gone"; runs) fs::remove(gone);
    else std::ofstream(gone, std::ios::app).flush();
}

/// What ports.cpp asks: the processor of Docker, the copy of nextbox and its start.
bool IsOfBox(const std::string& verb, const Words& all) {
    if (!_wgetenv(L"FAKE_BOX")) return false;
    if (verb == "exec") return all.back().starts_with("/.nextbox-");
    return verb == "cp" || (verb == "version" && all.back().contains("Arch"));
}

/// The end of a run in a container that is there.
void StopRuns(const std::string& container, const Words& program) {
    With([&](Json& state) {
        Json left = Json::object();
        bool hasOther = false;
        for (const auto& [process, each] : state["runs"].items()) {
            if (each["container"] == container && std::ranges::contains(program.begin() + 5, program.end(), each["run"].get<std::string>())) RunProgram(FindProgram(L"taskkill.exe"), {"/T", "/F", "/PID", process}, {});
            else left[process] = each, hasOther |= each["container"] == container && each["run"] != "";
        }
        state["runs"] = left;
        if (program.at(4) == "1" && !hasOther) Container(state, container)["State"]["Running"] = false, LetBoxRun(false);
    });
}

int Exec(const Parsed& parsed) {
    const std::string id = parsed.words.at(0);
    Words program(parsed.words.begin() + 1, parsed.words.end());
    Json container;
    With([&](Json& state) { container = Container(state, id); });
    if (!container["State"]["Running"].get<bool>()) throw Failure{"container " + id + " is not running"};
    if (program.size() > 4 && program[2].find("NEXT_RUN=") != std::string::npos) return StopRuns(id, program), 0;

    fs::path tools = FindGit();
    while (tools.has_relative_path() && !fs::exists(tools / "usr/bin/sh.exe")) tools = tools.parent_path();
    tools /= "usr/bin";
    std::vector<std::wstring> without{L"PATH", L"HOME"}, variables{L"PATH=" + tools.native(), L"HOME=" + g_folder.native()};
    const auto set = [&](const std::string& pair) {
        const std::wstring wide = PathFrom(pair).native();
        if (pair.starts_with("PATH=")) return; // one of Linux, and the tools are in that of Git
        without.push_back(wide.substr(0, wide.find(L'='))), variables.push_back(wide);
    };
    for (const Json& each : container["Config"]["Env"]) set(each.get<std::string>());
    std::string run;
    fs::path folder = g_folder;
    for (const auto& [option, value] : parsed.options) {
        if (option == "--env") set(value);
        if (option == "--env" && value.starts_with("NEXT_RUN=")) run = value.substr(9);
        if (option != "--workdir") continue;
        for (const Json& mount : container["Mounts"])
            if (const std::string target = PartOf(mount, "target"); PartOf(mount, "type") == "bind" && value.starts_with(target)) folder = PathFrom(PartOf(mount, "source") + value.substr(target.size()));
    }
    std::vector<std::wstring> own; // the last one of a name counts
    for (size_t i = 0; i < variables.size(); ++i)
        if (!std::ranges::contains(without.begin() + static_cast<std::ptrdiff_t>(i) + 1, without.end(), without[i])) own.push_back(variables[i]);

    const fs::path file = tools / (PathFrom(program.at(0)).filename().native() + L".exe");
    program.erase(program.begin());
    std::wstring line = CommandLineOf(file, program), block = VariablesWith(without, own);
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION information{};
    if (!CreateProcessW(file.c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_UNICODE_ENVIRONMENT, block.data(), folder.c_str(), &startup, &information)) throw Failure{"OCI runtime exec failed: " + PathText(file)};
    const std::string process = std::to_string(information.dwProcessId);
    With([&](Json& state) { state["runs"][process] = {{"container", id}, {"run", run}}; });
    WaitForSingleObject(information.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(information.hProcess, &code);
    With([&](Json& state) { state["runs"].erase(process); });
    wchar_t hints[10]{};
    GetEnvironmentVariableW(L"DOCKER_CLI_HINTS", hints, 10);
    const bool isOfTerminal = std::ranges::any_of(parsed.options, [](const auto& each) { return each.first == "--tty"; });
    if (isOfTerminal && std::wstring_view(hints) != L"false") std::puts("What's next: an advert, as Docker writes it");
    return static_cast<int>(code);
}

void Build(const Parsed& parsed) {
    fs::path file;
    std::string tag;
    for (const auto& [option, value] : parsed.options) {
        if (option == "--file") file = PathFrom(value);
        if (option == "--tag") tag = value;
    }
    const std::string text = ReadFile(file);
    std::printf("#1 reads %s\n", PathText(file.filename()).c_str());
    constexpr std::string_view kLabel = "LABEL devcontainer.metadata=";
    Json labels;
    if (const size_t at = text.find(kLabel); at != std::string::npos) labels = {{"devcontainer.metadata", text.substr(at + kLabel.size(), text.find('\n', at) - at - kLabel.size())}};
    With([&](Json& state) {
        if (const Json before = state["images"].value(tag, Json()); before.is_object()) state["images"][before["Id"].get<std::string>()] = before;
        state["images"][tag] = {{"Id", std::format("sha256:{:x}", std::hash<std::string>()(text))}, {"Config", {{"Labels", labels}}}};
    });
}

void Inspect(const char* part, const std::string& name) {
    With([&](Json& state) {
        if (!state[part].contains(name)) throw Failure{std::format("No such {}: {}", part, name)};
        std::puts(Json::array({state[part][name]}).dump().c_str());
    });
}

int Do(const Words& all) {
    if (all.at(0) == "context") {
        const std::string host = Has("context") ? ReadFile(g_folder / "context") : "npipe:////./pipe/fake";
        std::puts(Json::array({{{"Name", "fake"}, {"Endpoints", {{"docker", {{"Host", host}}}}}}}).dump().c_str());
        return 0;
    }
    if (all.at(0) != "--context" || all.at(1) != "fake") throw Failure{"the context is not named"};
    const std::string& verb = all.at(2);
    if (Has("stopped")) throw Failure{"failed to connect to the docker API"};
    if (const Json slow = Load("slow.json"); slow.contains(verb)) Sleep(slow[verb].get<DWORD>());
    bool fails = false;
    With([&](Json&) {
        Json fail = Load("fail.json");
        if (fails = fail.value(verb, 0) > 0; !fails) return;
        fail[verb] = fail[verb].get<int>() - 1;
        WriteWhole(g_folder / "fail.json", fail.dump());
    });
    if (fails) throw Failure{"no luck with " + verb + (verb == "start" ? "\nfailed to start containers: " + all.back() : "\n\nRun 'docker " + verb + " --help' for more information")};
    if (verb == "info") return std::puts(Has("hyper-v") ? "6.6.87.2-linuxkit" : "6.6.87.2-microsoft-standard-WSL2"), 0;
    if (verb == "version") return std::puts(Has("windows") ? "windows" : "linux"), 0;

    const bool hasPart = verb == "container" || verb == "image" || verb == "volume";
    const std::string deed = hasPart ? all.at(3) : verb;
    const Parsed parsed = Parse(all, hasPart ? 4 : 3);
    if (deed == "exec") return Exec(parsed);
    if (deed == "create" && verb == "create") Create(parsed);
    else if (deed == "create") With([&](Json& state) {
        Json labels = Json::object();
        for (const auto& [option, value] : parsed.options) labels[value.substr(0, value.find('='))] = value.substr(value.find('=') + 1);
        state["volumes"][parsed.words.at(0)] = {{"Labels", labels}};
    });
    else if (deed == "build") Build(parsed);
    else if (deed == "pull") With([&](Json& state) { state["images"][parsed.words.at(0)] = {{"Id", "sha256:" + parsed.words.at(0)}, {"Config", {{"Labels", nullptr}}}}; });
    else if (deed == "inspect") Inspect((verb + "s").c_str(), parsed.words.at(0));
    else if (deed == "ps" || deed == "ls") With([&](Json& state) {
        for (const auto& [name, each] : state[deed == "ps" ? "containers" : "volumes"].items())
            if (Matches(deed == "ps" ? each["Config"]["Labels"] : each.value("Labels", Json()), parsed)) std::puts(name.c_str());
    });
    else if (deed == "start" || deed == "stop") With([&](Json& state) { Container(state, parsed.words.at(0))["State"]["Running"] = deed == "start", LetBoxRun(deed == "start"); });
    else if (deed == "rename") With([&](Json& state) { Container(state, parsed.words.at(0))["Name"] = "/" + parsed.words.at(1); });
    else if (deed == "rm" && verb == "image") With([&](Json& state) {
        for (const Json& each : state["containers"])
            if (each["Image"] == parsed.words.at(0)) throw Failure{"conflict: image is being used"};
        Json left = Json::object();
        for (const auto& [name, each] : state["images"].items())
            if (each["Id"] != parsed.words.at(0)) left[name] = each;
        state["images"] = left;
    });
    else if (deed == "rm" && verb == "volume") With([&](Json& state) { state["volumes"].erase(parsed.words.at(0)); });
    else if (deed == "rm") With([&](Json& state) { Container(state, parsed.words.at(0)), state["containers"].erase(parsed.words.at(0)); });
    else throw Failure{"unknown command: " + deed};
    return 0;
}

/// The true docker.exe does nothing then: it waits 5 seconds and ends with 1, for a person who opened it with two presses.
bool IsOfDesktop() {
    DWORD desktop = 0;
    GetWindowThreadProcessId(GetShellWindow(), &desktop);
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W each{.dwSize = sizeof each};
    bool isOfDesktop = false;
    for (BOOL has = Process32FirstW(all, &each); has; has = Process32NextW(all, &each))
        if (each.th32ProcessID == GetCurrentProcessId()) isOfDesktop = desktop && each.th32ParentProcessID == desktop;
    CloseHandle(all);
    return isOfDesktop;
}

} // namespace

int wmain(int count, wchar_t** arguments) {
    if (IsOfDesktop()) return 1;
    wchar_t folder[MAX_PATH]{};
    GetEnvironmentVariableW(L"FAKE_DOCKER", folder, MAX_PATH);
    g_folder = folder;
    if (g_folder.empty()) return 99;
    if (OwnProgram().filename() == L"Docker Desktop.exe") return fs::remove(g_folder / "stopped") ? 0 : 1;
    Words all;
    for (int i = 1; i < count; ++i) {
        const std::u8string text = fs::path(arguments[i]).u8string(); // as it is, which PathText does not keep
        all.emplace_back(text.begin(), text.end());
    }
    wchar_t builder[100]{};
    GetEnvironmentVariableW(L"BUILDX_BUILDER", builder, 100);
    With([&](Json&) {
        Json line = all;
        if (all.size() > 2 && all[2] == "build") line.push_back("builder " + PathText(fs::path(builder)));
        std::ofstream(g_folder / "log.jsonl", std::ios::app | std::ios::binary) << line.dump() << "\n";
    });
    try {
        if (all.size() > 3 && !Has("stopped") && IsOfBox(all[2], all)) return GiveToBox(count, arguments);
        return Do(all);
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Error response from daemon: %s\n", failure.text.c_str());
    } catch (const std::exception& problem) {
        std::fprintf(stderr, "fake_docker: %s\n", problem.what());
    }
    return 1;
}
