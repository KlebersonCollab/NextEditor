/// Says what the editor makes of a devcontainer.json, for test_container.py: container_probe <question as JSON>. With a "deed" in the question
/// it does that one, answers what it asks by "answers", and writes each thing that happens as a line of JSON.
#include "machines/container.h"
#include "platform/files.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <thread>

namespace {

using namespace next;

void Tell(const Json& event) {
    std::puts(event.dump(-1, ' ', false, Json::error_handler_t::replace).c_str());
    std::fflush(stdout);
}

int Work(const Json& asked) {
    constexpr const char* kDeeds[] = {"open", "rebuild", "stop", "takeAway", "takeAwayWithVolumes"};
    constexpr const char* kKinds[] = {"startDocker", "features", "reaches"};
    const std::filesystem::path project = PathFrom(asked["project"]), file = PathFrom(asked["file"]);
    ContainerWork work;
    const CardOfPc card{asked["card"][0], asked["card"][1]};
    work.Start(static_cast<ContainerDeed>(std::ranges::find(kDeeds, asked["deed"].get<std::string>()) - kDeeds), {FindDocker(), PathFrom(asked["store"]), project, file, card}, asked["attaches"]);
    Json answers = asked["answers"];
    std::string said;
    for (bool isOver = false; !isOver; std::this_thread::sleep_for(std::chrono::milliseconds(5))) {
        isOver = work.IsOver(); // before the last of what it said is taken
        if (const std::string text = work.TakeText(); !text.empty()) Tell({{"text", text}}), said += text;
        if (const auto question = work.Question()) {
            Json reaches = Json::array();
            for (const ContainerReach& each : question->reaches) reaches.push_back(each.line);
            const std::string answer = answers.empty() ? "stop" : answers[0].get<std::string>();
            if (!answers.empty()) answers.erase(0);
            Tell({{"question", kKinds[static_cast<int>(question->kind)]}, {"says", question->text}, {"reaches", reaches}, {"answer", answer}});
            if (answer == "stop") {
                work.Stop();
                while (!work.IsOver()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
            } else work.Answer(answer == "yes" ? ContainerAnswer::Yes : answer == "without" ? ContainerAnswer::Without : ContainerAnswer::No);
        }
        if (const auto ready = work.TakeReady()) Tell({{"ready", ready->run.container}, {"notice", ready->notice}, {"stops", ready->stopsWithWindow}, {"terminal", TerminalArguments(*ready, "run1")}});
        if (const std::string when = asked["stopWhen"]; !when.empty() && said.find(when) != std::string::npos) work.Stop();
    }
    Tell({{"problem", work.Problem()}, {"refused", work.WasRefused()}});
    return 0;
}

} // namespace

int main(int count, char** arguments) {
    using namespace next;
    if (count < 2) return 2;
    const Json asked = Json::parse(ReadFile(PathFrom(arguments[1])));
    if (asked.contains("deed")) return Work(asked);
    if (asked.contains("runs")) {
        std::puts(Json(StopArguments(asked["container"], asked["runs"], asked["andContainer"])).dump().c_str());
        return 0;
    }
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
