#pragma once
#include "platform/json_text.h"
#include "platform/later.h"
#include "team_page/asset_list.h"
#include "team_page/press_guard.h"
#include "team_page/shared_deletion.h"
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace next {

class App;

/// What the git of the folder says of it, for the network to know that it is the same project on two PCs.
struct ProjectOrigin {
    /// The first commit. Empty for a folder without git.
    std::string id;
    /// Where it comes from, without a name or a password. Empty when that cannot be given.
    std::string address;
    /// Only the last commits are here, so nobody knows the first one.
    bool isShallow = false;
};

/// Asks git, so not on the thread of the interface.
ProjectOrigin OriginOf(const std::filesystem::path& folder);

/// The assets of the project of this window that wait for the person, as the host of the team says them. It asks often only while
/// somebody looks. See docs/specs/team-network.md.
class AssetsDesk {
public:
    /// Once in each frame.
    void Update(App& app);
    /// The view is on the screen.
    void NoteDrawn();
    /// This PC is in a network and the window has a folder.
    static bool IsHere(const App& app);

    /// The project of this folder as the host has it, null when it is not shared or nobody knows yet.
    const Json& Project() const { return m_known->project; }
    /// What the host says of a project that somebody else shares and that this folder is, null when there is none.
    Json Offered() const;
    /// The host said which projects are shared.
    bool IsKnown() const { return m_known->isKnown; }
    const std::string& Problem() const { return m_known->problem.empty() ? m_listProblem : m_known->problem; }
    /// Null until it was read once.
    const AssetList* List() const { return m_list.get(); }
    const std::vector<AssetRow>& Rows() const { return m_rows; }
    /// How often the rows became other ones.
    size_t RowsVersion() const { return m_rowsVersion; }
    /// How many wait for something that a person can do.
    size_t Waiting() const;
    /// Of this folder, null while it is being asked.
    const ProjectOrigin* Origin() const { return m_origin.get(); }

    void Fold(const AssetRow& row);
    /// Brings these assets and folders, or stops that. An empty path is all of them.
    void Get(App& app, std::vector<std::string> paths) { Press(app, "team.get", std::move(paths)); }
    void StopGet(App& app, std::vector<std::string> paths) { Press(app, "team.stop-get", std::move(paths)); }
    /// Does `operation` with one asset as its line shows it. `take` is the version that the person chose, for those that bring one.
    void Do(App& app, const char* operation, const AssetLine& line, const std::string& take = "");
    /// Deletes what the question of the explorer was about. Each of `files` is as its line showed it. False when the press does not count.
    bool DeleteForAll(App& app, Json files, std::function<void(const Json& answer)> then);
    /// Those that go on after that question.
    std::vector<std::shared_ptr<SharedDeletion>> deletions;
    /// What the host says of the project is asked now, and not when it is due.
    void AskAgain() { m_known->at = kLongAgo; }
    /// Asks once more, and deletes it for all after that.
    void AskDelete(App& app, const AssetLine& line);
    /// Asks once more, and this PC shares the project no more after that.
    void AskUnshare(App& app);
    /// Makes this folder the one of a project that somebody else shares, after a question.
    void AskUse(App& app);
    /// When the menu of the project opened, for its entries not to take the second click of a double one.
    double projectMenuAt = 0;
    /// Assets to which the last press did nothing, and why.
    const std::map<std::string, std::string>& Untouched() const { return m_untouched; }
    /// What is under the mouse may be pressed.
    PressGuard guard;
    /// The menu of a line. It is for the line as it was when the person opened it.
    struct Menu {
        AssetLine line;
        double openedAt = 0;
        bool isNew = true;
    };
    std::optional<Menu> menu;

    /// What the view shows, which of it has no place, and the hint of the line under the mouse, for a check.
    std::vector<std::string> shown, cut;
    std::string hint;
    /// The marks that the explorer shows, for a check.
    std::vector<std::string> marks;
    /// A download that began in the explorer has no answer yet.
    bool isAskedInExplorer = false;
    /// Of the entry Download in the explorer.
    PressGuard menuGuard;
    Json State(const App& app) const;

private:
    static constexpr double kLongAgo = -1000;
    struct Known {
        Json project;
        /// Those of others without a folder on this PC.
        Json offered = Json::array();
        bool isKnown = false, isAsking = false;
        /// When the host answered last.
        double at = kLongAgo;
        std::string problem;
    };
    /// A list that comes, 500 at a time.
    struct Reading {
        std::vector<AssetLine> lines;
        size_t all = 0, from = 0;
        bool isDone = false, isOld = false;
        std::string problem;
        double began = 0;
    };

    bool IsSeen() const;
    void Forget();
    void Press(App& app, const char* operation, std::vector<std::string> paths);
    /// What to do with the answer to a press: the list here is old after it, and it can name assets to which nothing was done.
    std::function<void(const Json& answer)> AfterPress();
    void AskProjects(App& app);
    void AskPage(App& app, const Json& list);
    void Follow(App& app);

    /// An answer may come after another folder or network, and then it counts for nothing.
    std::shared_ptr<Known> m_known = std::make_shared<Known>();
    std::shared_ptr<Reading> m_reading;
    Later<std::shared_ptr<AssetList>> m_arranging;
    std::shared_ptr<AssetList> m_list;
    Later<std::shared_ptr<ProjectOrigin>> m_looking;
    std::shared_ptr<ProjectOrigin> m_origin;
    std::vector<AssetRow> m_rows;
    std::map<std::string, bool> m_isOpen;
    std::map<std::string, std::string> m_untouched;
    size_t m_rowsVersion = 0;
    /// What the project was when the list was read.
    std::string m_readOf;
    /// Why the last list did not come.
    std::string m_listProblem;
    /// When to read again, how long the last one took, and how long to wait when another window took its place.
    double m_readAt = 0, m_took = 0, m_wait = 0;
    int m_drawnIn = -2;
};

} // namespace next
