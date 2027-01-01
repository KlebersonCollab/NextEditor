/// Says what the editor makes of a devcontainer.json, for test_container.py: container_probe <question as JSON>.
#include "machines/docker.h"
#include "platform/files.h"
#include <cstdio>

int main(int count, char** arguments) {
    using namespace next;
    if (count < 2) return 2;
    const Json asked = Json::parse(ReadFile(PathFrom(arguments[1])));
    if (asked.contains("context")) {
        const DockerState state = ReadDockerContext(asked["context"].get<std::string>());
        std::puts(Json{{"problem", state.problem}, {"context", state.context}}.dump().c_str());
        return 0;
    }
    const DevcontainerPlaces places{PathFrom(asked["project"]), PathFrom(asked["file"]), "id0", [&](const std::string& name) {
        const Json& all = asked["variables"];
        return all.contains(name) ? std::optional(all[name].get<std::string>()) : std::nullopt;
    }};
    const ContainerPlan plan = ReadDevcontainer(ReadFile(places.file), asked["label"], places, {asked["withoutFile"], asked["withoutImage"]});
    Json reaches = Json::array(), commands = Json::array(), remote = Json::object();
    for (const ContainerReach& each : plan.reaches) reaches.push_back({each.what, each.line, each.isOfImage});
    for (const ContainerCommand& each : plan.commands) commands.push_back({each.name, each.command});
    for (const auto& [name, value] : plan.remoteEnv) remote[name] = value ? Json(WithContainerVariables(*value, {{"PATH", "/usr/bin"}})) : Json();
    std::puts(Json{{"problem", plan.problem}, {"name", plan.name}, {"reaches", reaches}, {"commands", commands}, {"remoteEnv", remote}, {"remoteUser", plan.remoteUser}, {"folder", plan.workspaceFolder},
                   {"waitFor", plan.waitFor}, {"stops", plan.stopsWithWindow}, {"features", plan.features}, {"notUsed", plan.notUsed}, {"build", plan.image.empty() && plan.problem.empty() ? Json(BuildArguments(plan, "tag")) : Json()},
                   {"create", CreateArguments(plan, "IMAGE", {{kProjectLabel, "7"}}, {"/own", "start"})}}.dump().c_str());
    return 0;
}
