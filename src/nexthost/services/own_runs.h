#pragma once
#include "nexthost/services/jobs.h"
#include "nexthost/services/own_script.h"
#include <atomic>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

/// Makes the jobs of the script of the person, one at a time for the whole computer. All of it is on the disk, in one folder for each
/// run, so the next host goes on with what this one began.
namespace next::services::own {

class Runs {
public:
    ~Runs();

    /// Reads the entry and finds the runs of the hosts before. Returns what is wrong with the entry, empty when nothing is.
    std::string Open(const std::filesystem::path& store);
    const std::optional<Entry>& Current() const { return m_entry; }
    /// Without one the script is off. Throws when it cannot be written.
    void Set(std::optional<Entry> entry);

    /// Why the script cannot make this work, empty when it can.
    std::string WhyNot(const Work& work) const;
    /// Puts the next run of a job in the queue. Never waits. The handle of the outcome is its name.
    Outcome Begin(const Job& job);
    /// How its run is. It starts the next one of the queue when nothing runs, and takes the files when the script ended.
    Outcome Look(const Job& job);
    /// Ends and takes away what belongs to no job any more.
    void Tidy(const std::vector<std::unique_ptr<Job>>& jobs);

private:
    /// Files on their way to the project, on a thread of their own, because they can be a gigabyte.
    struct Copy {
        std::atomic<bool> isDone = false, isStopped = false;
        /// From the folder of the project. To read when it is done.
        std::vector<std::string> files;
        std::string problem;
    };
    struct Run {
        /// The keeper that this host started. Null for one of a host before.
        void* keeper = nullptr;
        std::shared_ptr<Copy> copy = {};
        bool isStopped = false;
    };

    std::filesystem::path Folder(const std::string& name) const { return m_store / "own" / name; }
    bool IsRunning(const std::string& name, const Run& run) const;
    bool HasEnded(const std::string& name) const;
    Outcome Start(const std::string& name, Run& run);
    Outcome TakeEnded(const Job& job, Run& run);

    /// By the order in which they were asked for: the number of the job, and then the one of the run.
    struct Earlier {
        bool operator()(const std::string& one, const std::string& other) const;
    };

    std::filesystem::path m_store;
    std::optional<Entry> m_entry;
    std::map<std::string, Run, Earlier> m_runs;
};

} // namespace next::services::own
