#pragma once
#include "platform/json_text.h"
#include "platform/later.h"
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace next {

class App;
class Host;

/// What the person deletes in the explorer, when it is an asset that the team shares or a folder with some: first how many, for the
/// question, and then the deletion itself, for the whole team or only here. See docs/specs/team-network.md.
class SharedDeletion {
public:
    SharedDeletion(const App& app, std::string path, bool isFolder);

    /// Once in each frame, also after the question.
    void Update(App& app);
    /// The host did not say yet what the team shares of it.
    bool IsLooking() const { return m_now == Now::Begins || m_now == Now::Looks; }
    /// There is something in it that this person can delete for all.
    bool IsShared(const App& app) const;
    /// What the question says. No name of a person: agents see the explorer.
    std::string Text() const;
    std::string Detail() const;
    size_t Count() const { return m_files.size(); }
    /// The press of the person. False when it did not count, and then nothing is done.
    bool DeleteForAll(App& app);
    void DeleteHere(App& app);
    bool IsOver() const { return m_now == Now::Over; }

private:
    enum class Now { Begins, Looks, Asks, Pressed, Bins, Follows, Tidies, Over };
    /// Paths with capital letters, as Windows has one file for both.
    using Paths = std::set<std::wstring>;
    /// A list that comes, 500 at a time.
    struct Reading {
        /// Gets each asset. False when no other one matters.
        std::function<bool(const Json& asset)> take;
        size_t from = 0;
        double began = 0;
        bool isDone = false, hasFailed = false;
    };

    static std::string BinRest(const Host& host, const std::filesystem::path& folder, const std::string& name, const Paths& assets);
    static void AskPage(App& app, const std::string& id, const std::string& in, const std::shared_ptr<Reading>& reading, const Json& list);
    void Read(App& app, std::function<bool(const Json& asset)> take);
    void Look(App& app);
    void EndLook(App& app);
    bool TakeFound(const Json& asset);
    /// The answer of the host to the press.
    void Take(App& app, const Json& answer);
    void EndBin(App& app, const std::string& problem);
    void Follow(App& app);
    void Tidy(App& app);
    void Tell(App& app);

    std::string m_path, m_in, m_project;
    std::filesystem::path m_folder, m_file;
    bool m_isFolder;
    Now m_now = Now::Begins;
    std::shared_ptr<Reading> m_reading;
    /// As the host wants them: each with what its line showed.
    Json m_files = Json::array();
    size_t m_missing = 0, m_older = 0;
    /// Assets that stay in the team and here, and why.
    std::map<std::string, std::string> m_stays;
    /// Gone when this object is, so that a late answer finds nobody.
    std::shared_ptr<Json> m_answer;
    Later<std::string> m_working;
    bool m_isForAll = false;
    size_t m_all = 0;
    /// What the host took to delete, and what of it is still in the list.
    std::set<std::string> m_sent;
    std::vector<std::string> m_left;
    /// The host still works on one of them, and the one that waits for a program.
    bool m_waits = false, m_isSure = false, m_saidOpen = false;
    std::string m_open;
    int m_failures = 0;
    double m_nextAt = 0;
};

} // namespace next
