#pragma once
#include "nexthost/lend/desk.h"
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
/// run, so the next host goes on with what this one began. Those for somebody of the team come behind all of this computer.
namespace next::services::own {

class Runs : public lend::Maker {
public:
    ~Runs() override;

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

    std::optional<lend::Able> AbleNow() const override;
    size_t Ahead() const override;
    std::string MakeLent(long long number, const std::vector<std::filesystem::path>& pictures, const std::string& words, double most) override;
    lend::LentRun LookAtLent(long long number) const override;
    void KeepLent(std::set<long long> wanted) override { m_lent = std::move(wanted); }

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
    /// Writes the folder of a run with what the script starts from. Throws when it cannot.
    void Prepare(const std::string& name, const Work& work, int number, double minutes);
    bool IsRunning(const std::string& name, const Run& run) const;
    bool HasEnded(const std::string& name) const;
    Outcome Start(const std::string& name, Run& run);
    Outcome TakeEnded(const Job& job, Run& run);

    /// Those of this computer first, and then by the order in which they were asked for: the number of the job, and then the one of the run.
    struct Earlier {
        bool operator()(const std::string& one, const std::string& other) const;
    };

    std::filesystem::path m_store;
    std::optional<Entry> m_entry;
    std::map<std::string, Run, Earlier> m_runs;
    /// The runs for the team that stay. Nothing until the part with the network said it.
    std::optional<std::set<long long>> m_lent;
};

} // namespace next::services::own
