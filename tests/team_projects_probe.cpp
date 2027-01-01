/// Lets the shared projects of one PC be made, changed and read again, for test_team_projects.py: team_projects_probe <steps as JSON>. Each step is
/// [what, ...], and the answer has one value for each.
#include "nexthost/team/projects.h"
#include "platform/files.h"
#include <cstdio>
#include <format>
#include <random>

using namespace next;
using namespace next::team;

namespace {

std::string IdOf(const std::string& content) { return std::format("{:0>64}", content); }

} // namespace

int main(int count, char** arguments) {
    if (count < 2) return 2;
    const Json asked = Json::parse(ReadFile(PathFrom(arguments[1])));
    std::map<uint32_t, std::string> people = {{1, "ana"}, {2, "bia"}, {3, "caio"}};
    std::mt19937 random(7);
    const auto signOf = [](uint32_t pc, const std::string& bytes) { return std::format("pc{}-{}", pc, std::hash<std::string>()(bytes)); };
    // The PC that runs is number 1, and "records of" makes what another one would send
    Projects projects({[&](uint32_t pc) { return people.contains(pc) ? people[pc] : ""; }, [&](const std::string& bytes) { return signOf(1, bytes); },
                       [&](uint32_t pc, const std::string& bytes, const std::string& sign) { return sign == signOf(pc, bytes); }, [&] { return static_cast<uint32_t>(random()); }});
    Json said = Json::array();
    int64_t time = 1000;
    for (const Json& step : asked) {
        const std::string what = step[0], id = step.size() > 1 && step[1].is_string() ? step[1].get<std::string>() : "";
        Projects::Project* const project = projects.Find(id);
        ++time;
        if (what == "open") said.push_back(projects.Open(PathFrom(id), 1));
        else if (what == "close") projects.Close(), said.push_back("");
        else if (what == "share") {
            std::string problem;
            const auto shared = ReadShared(step[1], problem);
            said.push_back(shared ? projects.Share(*shared) : problem);
        } else if (what == "remove") said.push_back(projects.Remove(id));
        else if (what == "folder") said.push_back(projects.SetFolder(id, PathFrom(step[2])));
        else if (what == "allow") said.push_back(projects.AllowKind(id, step[2], step[3]));
        else if (what == "save") said.push_back(projects.Save(id));
        else if (what == "people") {
            people.clear();
            for (const auto& [pc, person] : step[1].items()) people[static_cast<uint32_t>(std::stoul(pc))] = person;
            projects.LookAtRights(), said.push_back("");
        } else if (what == "right") said.push_back(static_cast<int>(projects.RightOf(id, step[2])));
        else if (what == "changed") {
            const State::Made made = project->state.Changed(step[2], IdOf(step[3]), 5, time);
            said.push_back(made.record ? "told" : made.problem);
        } else if (what == "records of") { // [, project, pc, path, content]
            const uint32_t pc = step[2];
            State other(id, pc, {[&](const std::string& bytes) { return signOf(pc, bytes); }, [](const Record&, const std::string&) { return true; }, [&] { return static_cast<uint32_t>(random()); }});
            const State::Received received = project->state.Receive({{"records", {RecordJson(*other.Changed(step[3], IdOf(step[4]), 5, time).record)}}});
            said.push_back(received.refused.empty() ? std::to_string(received.news.size()) : received.refused[0]);
        } else if (what == "sign again") said.push_back(projects.SignAgain(id, step[2]).size());
        else if (what == "lines") {
            Json lines = Json::object();
            for (const std::string* const path : project->state.Paths()) {
                const State::Line line = project->state.LineOf(*path, project->Rules([](const std::string&) { return true; }));
                lines[*path] = {static_cast<int>(line.what), line.refused};
            }
            said.push_back(lines);
        } else { // "all"
            Json all = Json::object();
            for (const auto& [name, each] : projects.All()) all[name] = {{"shared", SharedJson(each->shared)}, {"folder", PathText(each->folder)}, {"kinds", each->kinds}, {"whole", each->isWhole}, {"count", each->state.Count()}};
            said.push_back(all);
        }
    }
    std::puts(said.dump(-1, ' ', false, Json::error_handler_t::replace).c_str());
    return 0;
}
