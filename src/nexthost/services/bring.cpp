#include "nexthost/services/bring.h"
#include "nexthost/services/project_files.h"
#include "platform/files.h"
#include <thread>
#include <utility>

namespace next::services::own {

namespace fs = std::filesystem;

std::shared_ptr<Bringing> Bring(const Job& job, const std::string& name, const fs::path& folder, std::function<std::vector<fs::path>()> list) {
    auto bringing = std::make_shared<Bringing>();
    std::thread([bringing, name, folder, list = std::move(list), project = job.project, to = job.to, number = job.made + 1] {
        try {
            // What a host before this one brought already is not brought again.
            const fs::path kept = folder / "saved.json";
            Json saved = Json::parse(next::ReadFile(kept), nullptr, false);
            if (!saved.is_object()) saved = Json::object();
            for (const fs::path& file : list()) {
                const std::string from = PathText(file.lexically_relative(folder));
                if (!saved.contains(from)) {
                    saved[from] = TakeMade(project, to, number, file, name, bringing->isStopped);
                    WriteWhole(kept, saved.dump());
                }
                bringing->files.push_back(saved[from]);
            }
        } catch (const std::exception& wrong) {
            bringing->problem = wrong.what();
        }
        bringing->isDone = true;
    }).detach();
    return bringing;
}

Outcome OutcomeOf(const Bringing& bringing) {
    if (!bringing.isDone) return {.answer = Answer::Working, .progress = "Its files are on their way to the project"};
    Outcome outcome{.answer = bringing.problem.empty() ? Answer::Done : Answer::Refused, .reason = bringing.problem};
    for (const std::string& file : bringing.files) outcome.results.push_back({.file = file});
    return outcome;
}

} // namespace next::services::own
