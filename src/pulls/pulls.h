#pragma once
#include "platform/files.h"
#include "platform/later.h"
#include "pulls/forge.h"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace next {

class App;
class Notice;

/// Start of the name of the tab of a pull request, before its key.
inline constexpr std::string_view kPullDocument = "pull:";
/// Name of the tab where the person chooses the repositories.
inline constexpr std::string_view kRepositoriesDocument = "Repositories";

/// The pull requests of the repositories that the person chose. One window asks the servers for all of them, and the others
/// read what it wrote.
class Pulls {
public:
    Pulls();
    ~Pulls();
    /// `store` is the folder of what the editor remembers, empty for none.
    void Open(const std::filesystem::path& store, ForgePrograms programs);
    /// Asks when it is time, and tells what is new. Call once per frame.
    void Update(App& app, double now);
    const ForgePrograms& Programs() const { return m_programs; }

    const std::vector<ForgeRepository>& Chosen() const { return m_chosen; }
    bool IsChosen(const ForgeRepository& repository) const;
    void Choose(const ForgeRepository& repository, bool isChosen);

    /// Those of the chosen repositories, as the servers told them last.
    const std::vector<PullRequest>& List() const { return m_pulls; }
    const std::map<std::string, std::string>& Problems() const { return m_problems; }
    const PullRequest* Find(std::string_view key) const;
    /// The person did not open its page yet.
    bool IsNew(const PullRequest& pull) const { return !m_seen.contains(pull.Key()); }
    size_t NewCount() const;
    void MarkSeen(const PullRequest& pull);

    /// Asks the servers now, whichever window does it.
    void Refresh();
    bool IsAsking() const { return m_asking.IsWorking(); }
    /// When the servers answered last, in seconds since 1970. 0 is never.
    int64_t Asked() const { return m_asked; }
    /// What the tab of one reads.
    std::string TabTitle(std::string_view document) const;
    /// For the checks, as JSON.
    std::string State() const;

private:
    /// Reads the choices, changes them and writes them, while no other window does the same.
    void Change(const std::function<void(Json&)>& change);
    void TakeState(const Json& state);
    void TakeList(const Json& list);
    /// Reads the files again when another window wrote them. Returns true when the list is a newer one.
    bool FollowFiles();
    void TakeNews(App& app, ForgeNews news, double now);
    /// Over the window in front, or by Windows when none of the editor is.
    void Tell(App& app, const std::vector<std::string>& keys);

    ForgePrograms m_programs;
    std::filesystem::path m_folder;
    std::filesystem::file_time_type m_stateTime;
    std::filesystem::file_time_type m_listTime;
    /// Held by the one window that asks.
    std::unique_ptr<FileTurn> m_turn;
    Later<ForgeNews> m_asking;
    std::unique_ptr<Notice> m_notice;

    // What the files have.
    Json m_state = Json::object();
    std::vector<ForgeRepository> m_chosen;
    std::set<std::string> m_seen;
    /// Goes up when the person wants to know now, in any window.
    int64_t m_wanted = 0;
    std::vector<PullRequest> m_pulls;
    std::map<std::string, std::string> m_problems;
    std::vector<std::string> m_news;
    int64_t m_newsNumber = 0;
    int64_t m_told = 0;
    int64_t m_asked = 0;
    /// What the person was told last, for the checks.
    std::vector<std::string> m_said;

    /// The one of m_wanted that was asked for last.
    int64_t m_askedFor = 0;
    double m_nextLook = 0;
    double m_nextAsk = 0;
    double m_giveUp = 0;
    double m_lastChange = 0;
    double m_wait = 0;
};

} // namespace next
