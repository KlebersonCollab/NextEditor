#include "machines/docker.h"
#include "platform/files.h"
#include "platform/process.h"
#include <algorithm>
#include <format>

namespace next {
namespace {

namespace fs = std::filesystem;

/// Keeps a container without a program of its own alive, and lets it end at once when it is asked to. By the reference it
/// is the first program, and it starts the ones of the image or of its Features.
constexpr const char* kStay = "trap \"exit 0\" 15\n{}exec \"$@\"\nwhile sleep 1 & wait $!; do :; done";

/// All that a run started has its variable, also what left its group. Process 1 is the container itself. A shell for a person
/// does not end by TERM, so HUP comes first. The root of a container may not read the variables of a process of another user, so each user
/// looks at its own: by chroot, which takes numbers, or by su where chroot is the one of busybox. The container gives no more rights for it.
constexpr const char* kStop = R"sh(look='for p in /proc/[0-9]*; do n=${p#/proc/}; [ "$n" = 1 ] || { tr "\0" "\n" < $p/environ | grep -q "^NEXT_RUN=$r" && echo $n; } 2>/dev/null; done; :'
owners() { for p in /proc/[0-9]*; do while read -r k v w; do case $k in Uid:) u=$v;; Gid:) echo "$u:$v"; break;; esac; done < $p/status; done 2>/dev/null | sort -u; }
all() { for o in $(owners); do t="r='$1'; $look"
if [ "$o" = 0:0 ]; then sh -c "$t"; else chroot --userspec="+${o%:*}:+${o#*:}" / /bin/sh -c "$t" || su -s /bin/sh -c "$t" "$(grep "^[^:]*:[^:]*:${o%:*}:" /etc/passwd | head -n 1 | cut -d: -f1)"; fi 2>/dev/null; done; }
stops=$1; shift
of() { for r in "$@"; do all "$r\$"; done; }
p=$(of "$@"); [ -z "$p" ] || { kill -HUP $p; kill -TERM $p; } 2>/dev/null
for i in 1 2 3 4 5; do p=$(of "$@"); [ -z "$p" ] && break; sleep 1; done
[ -z "$p" ] || kill -KILL $p 2>/dev/null
[ "$stops" = 1 ] && [ -z "$(all "")" ] && kill -TERM 1
exit 0)sh";

constexpr const char* kShell = R"sh(s=$(grep "^$(id -un):" /etc/passwd 2>/dev/null | cut -d: -f7)
case "$s" in *nologin|*false|"") s=/bin/bash;; esac
[ -x "$s" ] || s=/bin/sh
export SHELL="$s"; exec "$s" -l)sh";

void Add(Arguments& to, std::initializer_list<std::string> more) { to.insert(to.end(), more); }

} // namespace

fs::path FindDocker() { return FindProgram(L"docker.exe"); }

fs::path FindDockerDesktop(const fs::path& docker) {
    const fs::path program = docker.parent_path().parent_path().parent_path() / "Docker Desktop.exe"; // from resources/bin
    std::error_code problem;
    return fs::is_regular_file(program, problem) ? program : fs::path();
}

DockerState ReadDockerContext(const std::string& answer) {
    const Json all = Json::parse(answer, nullptr, false);
    DockerState state;
    try {
        const Json& context = all.at(0);
        state.context = context.at("Name").get<std::string>();
        // Only the pipe of Windows is for sure of this PC: behind a port of it another one can answer.
        if (!context.at("Endpoints").at("docker").at("Host").get<std::string>().starts_with("npipe:////./pipe/")) state.problem = std::format("Docker is set to another computer (context {}).", state.context);
    } catch (const std::exception&) {
        state.problem = "Docker does not say which computer it is set to.";
    }
    return state;
}

DockerState LookAtDocker(const fs::path& docker) {
    if (docker.empty()) return {"Docker is not installed.", false, ""};
    const ProgramResult context = RunProgram(docker, {"context", "inspect"}, {});
    DockerState state = ReadDockerContext(context.output);
    if (!state.problem.empty()) return state;
    const ProgramResult version = RunProgram(docker, {"--context", state.context, "version", "--format", "{{.Server.Os}}"}, {});
    if (version.code) state.isStopped = true, state.problem = "Docker does not run.";
    else if (!version.output.starts_with("linux")) state.problem = "Docker is set to containers of Windows. NextEditor starts those of Linux.";
    return state;
}

Arguments BuildArguments(const ContainerPlan& plan, const std::string& tag) {
    Arguments all{"build", "--progress", "plain"};
    all.insert(all.end(), plan.buildOptions.begin(), plan.buildOptions.end());
    for (const std::string& each : plan.buildArguments) Add(all, {"--build-arg", each});
    for (const std::string& each : plan.cacheFrom) Add(all, {"--cache-from", each});
    if (!plan.target.empty()) Add(all, {"--target", plan.target});
    Add(all, {"--tag", tag, "--file", PathText(plan.dockerfile), PathText(plan.context)});
    return all;
}

Arguments CreateArguments(const ContainerPlan& plan, const std::string& image, const Labels& labels, const Arguments& usual) {
    Arguments all{"create"};
    all.insert(all.end(), plan.runArgs.begin(), plan.runArgs.end());
    if (!plan.workspaceMount.empty()) Add(all, {"--mount", plan.workspaceMount});
    for (const std::string& each : plan.mounts) Add(all, {"--mount", each});
    for (const auto& [name, value] : plan.containerEnv) Add(all, {"--env", std::format("{}={}", name, value)});
    if (!plan.containerUser.empty()) Add(all, {"--user", plan.containerUser});
    if (plan.init) all.push_back("--init");
    if (plan.privileged) all.push_back("--privileged");
    if (plan.card != CardUse::None && std::ranges::none_of(plan.runArgs, [](const std::string& each) { return each == "--gpus" || each.starts_with("--gpus="); })) Add(all, {"--gpus", "all"});
    for (const std::string& each : plan.capAdd) Add(all, {"--cap-add", each});
    for (const std::string& each : plan.securityOpt) Add(all, {"--security-opt", each});
    for (const auto& [name, value] : labels) Add(all, {"--label", std::format("{}={}", name, value)}); // after those of the file, because the last one counts
    std::string entrypoints;
    for (const std::string& each : plan.entrypoints) entrypoints += each + "\n";
    Add(all, {"--entrypoint", "/bin/sh", image, "-c", std::vformat(kStay, std::make_format_args(entrypoints)), "-"});
    if (!plan.overrideCommand) all.insert(all.end(), usual.begin(), usual.end());
    return all;
}

Arguments ExecArguments(const ContainerRun& run, const Arguments& program) {
    Arguments all{"exec"};
    // Docker leaves the terminal by Ctrl+P Ctrl+Q, so it holds every Ctrl+P back until the next key. Nobody types these four.
    if (run.hasTerminal) Add(all, {"--interactive", "--tty", "--detach-keys", "ctrl-^,ctrl-@,ctrl-^,ctrl-@", "--env", "TERM=xterm-256color", "--env", "COLORTERM=truecolor"});
    for (const auto& [name, value] : run.variables) Add(all, {"--env", std::format("{}={}", name, value)});
    if (!run.run.empty()) Add(all, {"--env", std::format("{}={}", kRunVariable, run.run)});
    if (!run.user.empty()) Add(all, {"--user", run.user});
    if (!run.folder.empty()) Add(all, {"--workdir", run.folder});
    all.push_back(run.container);
    all.insert(all.end(), program.begin(), program.end());
    return all;
}

Arguments ShellInContainer() { return {"/bin/sh", "-c", kShell}; }

Arguments StopArguments(const std::string& container, const std::vector<std::string>& runs, bool andContainer) {
    Arguments program{"/bin/sh", "-c", kStop, "-", andContainer ? "1" : "0"};
    program.insert(program.end(), runs.begin(), runs.end());
    return ExecArguments({.container = container, .user = "root", .folder = {}, .variables = {}, .run = {}}, program);
}

} // namespace next
