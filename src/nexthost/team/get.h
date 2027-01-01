#pragma once
#include "nexthost/part.h"
#include "nexthost/team/deeds.h"
#include "nexthost/team/link.h"
#include "nexthost/team/projects.h"
#include "nexthost/team/replace.h"
#include <deque>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <set>

namespace next::team {

/// The assets of one project that the person wants from the others, from the press until each is in its place. The connection program brings
/// them into `.next-team/`, 4 at once. Only the thread of the host calls it, and it never waits there but in Close.
///
/// The deeds of the person go the same way, also those that bring nothing: each is done only while its line is as it was shown. After a kill
/// they are pressed again.
///
/// It reads the state and never changes it: the queue of the project gives each file its turn (Put), and then notes it as taken.
class Get {
public:
    struct Given {
        const Projects::Project& project;
        Link& link;
        /// `projects/<id>`, for what is wanted (get.json) and the file that goes to the bin right now (bin.json).
        std::filesystem::path place;
        TeamPrograms programs;
        /// In a check nothing may go to the true Recycle Bin.
        bool isCheck = false;
        /// The PCs that are connected and have it.
        std::function<std::vector<std::string>(const Record& version)> from;
        /// The PCs that may have files of the project, connected or not. Nobody else gets what came so far.
        std::function<std::vector<std::string>()> to;
        /// Another project gets the same content now. This one waits, or the same pieces would come twice at once.
        std::function<bool(const std::string& id)> isTaken;
        /// Any thread calls it.
        std::function<void()> wake;
    };

    explicit Get(Given given);
    ~Get() { Close(); }
    Get(const Get&) = delete;
    Get& operator=(const Get&) = delete;

    /// False while a file that a kill left beside its asset goes to the bin. The look at the folder begins after that, or it would be offered.
    bool IsClean();
    /// What of these is not here or behind: a path, a folder with a / at its end, or "" for all.
    void Want(const std::vector<std::string>& paths);
    /// Gives why it cannot be done, and nothing of it is then. Empty when it began.
    std::string Do(Deed deed);
    /// The same words. What came so far is deleted.
    void Stop(const std::vector<std::string>& paths);
    /// The paths whose turn in the queue has to come. `sees` when the first look at the folder is done. `rules` are those of that look, or null.
    std::vector<std::string> Update(double until, bool sees, std::shared_ptr<const AssetRules> rules);
    bool HasMore() const { return m_hasMore; }

    /// "whole", "piece-count" and "failed" of a download. False when it is not from here.
    bool TakeLine(const Json& line);
    bool TakeHash(const std::string& path, const std::string& id);
    void HasFallen();
    /// `to` is another one from now on, also for what is on its way.
    void RightsChanged() const;
    bool Fetches(const std::string& id) const { return m_fetched.contains(id); }

    /// It is at the front of the queue. Nothing of the project may change until IsPutting is false again. `isQuiet` says if nothing else of a path
    /// waits there.
    void Put(const std::string& path, const std::function<bool(const std::string& path)>& isQuiet);
    bool IsPutting() const { return !m_putting.empty(); }
    /// What the state has to hear now, in this order. Nothing while it still works, or when it was not done.
    std::vector<Took> EndPut();

    /// For the page: all of it, and one asset (null when it is not wanted).
    Json About() const;
    Json AboutOf(const std::string& path) const;
    /// Ends the process when the check wants it at this step.
    void AtStep(const char* step) const;

private:
    enum class Now { kWaits, kFetches, kStops, kWhole, kHolds, kHashes, kHashed, kReady, kPuts };
    struct Held {
        Place::Is is = Place::Is::kRefused;
        std::string programs;
    };
    struct Item {
        Now now = Now::kWaits;
        /// Of a deed that brings nothing only the id that has to be there, and no size.
        Record version;
        /// None when the newest version is wanted, whichever that is.
        std::optional<Deed> deed;
        /// Who was asked for it.
        std::set<std::string> asked;
        /// The .part of the version before, whose pieces may be the same.
        std::filesystem::path old;
        std::unique_ptr<Place> place;
        std::future<Held> hold;
        /// The id of what is there, empty when nothing is.
        std::string held;
        uint64_t have = 0;
        bool isOpen = false;
        std::string why;
        double againAt = 0;
        int tries = 0;

        bool Fetches() const { return !deed || deed->Fetches(); }
    };

    State::Line LineOf(const std::string& path) const;
    /// The version that has to come, or nothing when the line is not for that any more.
    std::optional<Record> Wanted(const std::string& path, bool counts);
    std::optional<Record> WantedBy(const Deed& deed) const;
    void Sweep(double until);
    void EndSweep();
    void CleanParts() const;
    bool Fetch(const std::string& path, Item& item);
    /// True when its turn has to come.
    bool Go(const std::string& path, Item& item);
    void Hold(Item& item);
    void Again(Item& item, double seconds, std::string why);
    /// It is wanted no more, or done.
    void Drop(const std::string& path);
    void StopFetch(const std::string& path, Item& item);
    /// Who may have the .part of this, while it comes and when it is whole.
    void GiveTo(const std::string& id, const std::vector<std::string>& pcs) const;
    void Fail(const std::string& path, const std::string& why);
    /// Its line changed: who pressed a button of it hears that, and what only had to come is here or changed by another way.
    void GiveUp(const std::string& path, const Item& item);
    void Keep();
    void Close();
    std::filesystem::path PartOf(const std::string& id) const { return m_parts / (id + ".part"); }
    std::filesystem::path FileOf(const std::string& path) const;
    ToBin Bin() const;
    std::string PutNow(Place& place, const std::filesystem::path& part, bool isMine) const;

    const Given m_given;
    const std::filesystem::path m_parts;
    std::map<std::string, Item> m_items;
    /// Those that do not wait for their turn to be fetched.
    std::set<std::string> m_active;
    std::deque<std::string> m_waiting;
    /// The deeds that bring nothing, so they do not wait for what comes.
    std::deque<std::string> m_deeds;
    double m_triesAt = 0;
    /// By the id: the path of each download that the program has.
    std::map<std::string, std::string> m_fetched;
    /// The downloads that end before they are whole.
    std::set<std::string> m_stopping;
    /// Where a content came to, for the next path with the same one.
    std::map<std::string, std::string> m_placed;

    std::vector<std::string> m_words;     // what was pressed and not looked at
    std::vector<const std::string*> m_sweep; // the paths of it
    size_t m_swept = 0;
    std::vector<std::string> m_new;       // wanted since the press
    std::map<std::string, std::string> m_before; // of get.json: the path and the version that came then
    bool m_isFirst = true, m_hasMore = false;
    /// What is an asset here. Another one could say that code is, and nothing comes before the first look has read it.
    std::shared_ptr<const AssetRules> m_rules;

    std::future<std::string> m_cleaning, m_put;
    std::string m_putting;
    bool m_isThere = false;
    size_t m_done = 0, m_both = 0, m_failed = 0;
    uint64_t m_have = 0, m_of = 0;
    std::string m_problem;
};

} // namespace next::team
