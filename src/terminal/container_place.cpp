#include "terminal/container_place.h"
#include "machines/container.h"
#include "platform/files.h"
#include "platform/process.h"
#include <algorithm>
#include <format>
#include <random>

namespace next {
namespace {

bool IsOf(const std::string& text, std::string_view others) {
    const auto isGood = [&](char each) { return (each >= 'a' && each <= 'z') || (each >= 'A' && each <= 'Z') || (each >= '0' && each <= '9') || others.contains(each); };
    return !text.empty() && isGood(text.front()) && !others.contains(text.front()) && std::ranges::all_of(text, isGood);
}

} // namespace

std::string NewRun() {
    std::random_device random;
    return std::format("{:08x}{:08x}", random(), random());
}

bool IsWellFormed(const ContainerPlace& place) { return IsOf(place.context, "_.+-") && IsOf(place.container, "") && IsOf(place.run, ""); }

KnownContainer LookAtContainer(const ContainerPlace& place, const std::filesystem::path& project, const std::filesystem::path& file) {
    const std::filesystem::path docker = FindDocker();
    if (docker.empty() || !IsWellFormed(place)) return {};
    const ProgramResult result = RunProgram(docker, {"--context", place.context, "container", "inspect", place.container}, HomeOfUser());
    const Json all = Json::parse(result.output, nullptr, false);
    if (result.code || !all.is_array() || all.size() != 1) return {};
    const auto labelOf = [&](const std::string& name) {
        const Json label = all[0].value(Json::json_pointer("/Config/Labels/" + name), Json());
        return label.is_string() ? label.get<std::string>() : "";
    };
    if (labelOf(kProjectLabel) != NumberOfProject(project)) return {};
    KnownContainer known{.isOurs = true, .isRunning = all[0].value(Json::json_pointer("/State/Running"), Json()) == true, .ports = {}};
    if (known.isRunning && !file.empty()) known.ports = ReadDevcontainer(ReadFile(file), labelOf("devcontainer.metadata"), {project, file, "", [](const std::string&) { return std::optional<std::string>(); }}).ports;
    return known;
}

void EndRuns(const ContainerPlace& place, const std::vector<std::string>& runs, bool andContainer) {
    const std::filesystem::path docker = FindDocker();
    if (docker.empty() || !IsWellFormed({place.context, place.container, "0"})) return;
    Arguments all = StopArguments(place.container, runs, andContainer);
    // Docker has all of it in a moment and goes on without docker.exe, so that one may end with an editor that an agent opened.
    all.insert(all.begin() + 1, "--detach");
    all.insert(all.begin(), {"--context", place.context});
    OpenProgram(docker, all);
}

} // namespace next
