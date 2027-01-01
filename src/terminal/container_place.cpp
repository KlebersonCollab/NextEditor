#include "terminal/container_place.h"
#include "machines/container.h"
#include "platform/process.h"
#include <algorithm>
#include <format>
#include <random>
#include <windows.h>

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

bool IsOfProject(const ContainerPlace& place, const std::filesystem::path& project) {
    const std::filesystem::path docker = FindDocker();
    if (docker.empty() || !IsWellFormed(place)) return false;
    const ProgramResult result = RunProgram(docker, {"--context", place.context, "container", "inspect", place.container}, HomeOfUser());
    const Json all = Json::parse(result.output, nullptr, false);
    if (result.code || !all.is_array() || all.size() != 1) return false;
    const Json label = all[0].value(Json::json_pointer("/Config/Labels/" + std::string(kProjectLabel)), Json());
    return label.is_string() && label.get<std::string>() == NumberOfProject(project);
}

void EndRuns(const ContainerPlace& place, const std::vector<std::string>& runs, bool andContainer) {
    const std::filesystem::path docker = FindDocker();
    if (docker.empty() || !IsWellFormed({place.context, place.container, "0"})) return;
    Arguments all{"--context", place.context};
    for (const std::string& each : StopArguments(place.container, runs, andContainer)) all.push_back(each);
    if (const HANDLE process = OpenApart(docker, all, HomeOfUser())) CloseHandle(process);
}

} // namespace next
