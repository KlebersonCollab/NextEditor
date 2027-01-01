#pragma once
#include "nexthost/services/jobs.h"
#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

/// The files of a run of a 3D script on their way to the project, the same for the one of this PC and the one of the team.
namespace next::services::own {

struct Bringing {
    std::atomic<bool> isDone = false, isStopped = false;
    /// From the folder of the project. To read when it is done.
    std::vector<std::string> files = {};
    std::string problem = {};
};

/// Brings what `list` gives, on a thread of its own, because it can be a gigabyte. All of it is in `folder`, which is the one of the
/// run `name` and keeps what came already, so that the next host does not bring it again. `list` runs on that thread and may throw.
std::shared_ptr<Bringing> Bring(const Job& job, const std::string& name, const std::filesystem::path& folder, std::function<std::vector<std::filesystem::path>()> list);
/// What that means for the job: it works, it is done with these files, or it failed after them.
Outcome OutcomeOf(const Bringing& bringing);

} // namespace next::services::own
