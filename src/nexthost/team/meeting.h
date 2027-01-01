#pragma once
#include "nexthost/team/catalogue.h"
#include "nexthost/team/get.h"
#include "nexthost/team/link.h"
#include "nexthost/team/look.h"
#include "nexthost/team/members.h"
#include "nexthost/team/projects.h"
#include "nexthost/team/store.h"
#include <atomic>
#include <deque>
#include <future>
#include <memory>
#include <set>
#include <unordered_set>

namespace next::team {

/// The records of the shared projects on their way between this PC and the others: what was changed here is signed, written and told, and what
/// others say is checked before it counts. The connection program signs and checks, many at once.
///
/// Each project has one queue. Nothing of it goes on while the program works for it, so its state is the same at the answer as at the ask.
class Meeting {
public:
    /// What happened in the folder of the project.
    struct Change {
        enum class Kind {
            kSeen,
            /// It is not there any more, and nobody said that it is deleted.
            kLost,
            /// The person deleted it.
            kDeleted,
            /// The version with this id was put there, or the file was deleted after a deletion, which has no id.
            kTook,
            /// The person wants what is there to count above all others.
            kNewest,
            /// What the person wanted came and goes to its place now. Only from Get.
            kPut,
        };
        Kind kind = Kind::kSeen;
        std::string path, id = {};
        uint64_t size = 0;
        int64_t time = 0;
        /// When the folder said so, 0 when nobody knows, and if no file was there before: that is how a renamed one is found.
        double at = 0;
        bool isNew = false;
    };

    Meeting(Link& link, const Store& store, const Members& members);

    /// `me` is the id of this PC. Opens the projects when the network is ready for it, and does what waits.
    void Update(HostBase& host, const std::string& me);
    /// Writes what may be written. The network is over, or the host ends.
    void Close();
    /// The connection program fell. What it was asked for is asked again, and the others say theirs again.
    void HasFallen();
    void ListChanged();
    void SetOn(const std::string& pc);
    void SetOff(const std::string& pc);
    /// The words "state", "taken" and "project" of another PC. They can be anything.
    void TakeWord(const std::string& pc, const Json& word);
    /// "signed-records" and "checked-records".
    void TakeBatch(const Json& line);
    /// "hashed", or that it failed, without an id then.
    void TakeHash(const std::string& path, const std::string& id);
    /// "whole" and "piece-count", and that a download failed.
    void TakeFetched(const Json& line);

    // What these give as text is what went wrong, empty when nothing did.
    /// Shares a folder from now on, or says another name, parts and rights of a project. Without a folder it stays where it is.
    std::string Share(Shared shared, const std::filesystem::path& folder);
    /// A project that somebody shares gets this folder here. `withFiles`: what is in it already may go to the team. `seen`: the parts that the person saw, or null.
    std::string TakeProject(const std::string& id, const std::filesystem::path& folder, bool withFiles, const Json& seen = nullptr);
    std::string Unshare(const std::string& id);
    bool Has(const std::string& id) const { return m_projects.Find(id) != nullptr; }
    void Changed(const std::string& id, std::vector<Change> changes);
    /// Brings these assets from the others, or stops that: a path, a folder with a / at its end, or "" for all.
    std::string Want(const std::string& id, const std::vector<std::string>& paths);
    /// Does these to the assets that are still as they were shown. `changed` gets the others, each with its path and why, and nothing of them is done.
    std::string Do(const std::string& id, std::vector<Deed> deeds, Json& changed);
    std::string StopGet(const std::string& id, const std::vector<std::string>& paths);
    /// The shared projects for the page.
    Json List() const;
    /// 500 assets of a project from the one with this number on, as they are now. Without a `list` their paths are looked up, and the answer has
    /// the number of that list for the next call. Null when that list is not there any more. A new list has only `in` when that is not empty: an
    /// asset, or a folder with a / at its end.
    Json Assets(const std::string& id, long long list, size_t from, const std::string& in = "");

private:
    struct Step {
        /// Who said the message, and on which of their connections. Empty for a change here.
        std::string from;
        int connection = 0;
        Json message;
        Change change;
    };
    /// What is told when the state is on the disk: to one PC on this connection, or to all but one.
    struct Word {
        std::string to, butNot;
        int connection = 0;
        std::vector<State::Give> gives;
    };
    struct Queue {
        std::deque<Step> steps;
        /// The number of what the program was asked for, 0 when it has nothing of this project.
        uint64_t batch = 0;
        /// New records of this PC that the program signs now, and those after them.
        std::vector<Record> asked, unsign;
        /// What the program checks now: the bytes of each record and the signature behind them.
        std::vector<std::string> checks;
        std::vector<Word> words;
        /// Versions of who was taken out may be there, to be signed again.
        bool looksForRemoved = true;
        bool isDirty = false;
        /// The state is written on another thread, and does not change until that is done.
        std::atomic<bool> isWritten = false;
        std::future<std::string> save;
        double savedAt = 0, saveTook = 0;
        size_t refused = 0;
        std::string why, problem;
        /// By the id of what it was: the files that are gone, each with the time. One that is new elsewhere right then was renamed.
        std::multimap<std::string, std::pair<std::string, double>> gone;
        /// By their id: the new files that were told before an old path of them was lost.
        std::multimap<std::string, Change> came;
        /// None when the person has no copy.
        std::unique_ptr<Look> look;
        std::unique_ptr<Get> get;
        /// Paths whose file the program may give to others, before anybody hears that it is here. At the start, and when it fell, all.
        bool offersAll = true;
        std::deque<std::string> toOffer;
        /// The PCs that the last offers named. When others may have the project now, all is offered again.
        std::vector<std::string> offeredTo;
        /// Paths of which the others hear if their current version is here.
        std::vector<std::string> toHave;
    };
    struct Peer {
        int connection = 0;
        bool isOn = false, meetsAgain = false;
        /// One of the two begins. What the other one says before it heard that can come too early, and is lost then.
        bool hasBegun = false;
        /// The projects of which it knows what is here, and those of which it asks for each one, as its state was not equal.
        std::set<std::string> knowsHave = {}, asksHave = {};
        /// Orders for the program that wait, and how many messages the other one has not taken yet.
        std::deque<std::string> out;
        /// The records that go after them, by the project. They become messages only when one may go.
        std::map<std::string, std::deque<State::Give>> gives;
        int open = 0;
        /// Messages from there that were not looked at.
        int in = 0;
    };
    /// What the page reads in pieces.
    struct Lines {
        std::string project;
        std::vector<const std::string*> paths;
        double usedAt = 0;
    };

    void TryOpen(const std::string& me);
    /// The project is in this folder, and is as the catalogue says.
    std::string SetHere(const Shared& shared, const std::filesystem::path& folder);
    /// What the catalogue says of a project counts for the one here too.
    void Follow(const std::string& id);
    /// Other parts of the folder are shared now: what is not in them is not given any more.
    void PartsChanged(const std::string& id, Queue& queue);
    /// Has the next one of the catalogue signed or checked, one at a time.
    void WorkCatalogue();
    void TakeProjectBatch(const Json& line);
    void SayProject(const Said& said, const std::string& butNot);
    void SayProjectTo(const Said& said, const std::string& pc);
    void TakeProjectWord(const std::string& pc, const Json& word);
    /// True when there is more to do at once.
    bool Work(const std::string& id, Queue& queue, double until);
    void TakeStep(const std::string& id, Queue& queue);
    /// What the look at the folder has to say and to ask. True when it has more.
    bool TakeLook(HostBase& host, const std::string& id, Queue& queue);
    /// What comes from the others. True when it has more.
    bool TakeGet(HostBase& host, const std::string& id, Queue& queue, double until);
    std::vector<State::Made> TakeChange(Projects::Project& project, Queue& queue, const Change& change);
    void TakeMessage(const std::string& id, Queue& queue, const Step& step);
    void AskSigns(const std::string& id, Queue& queue);
    /// Asks who signed these records, whose message stays at the front of the queue until the answer.
    void AskCheck(const std::string& id, Queue& queue, const Json& records);
    void SaveAndTell(HostBase& host, const std::string& id, Queue& queue);
    /// Says to the program which files it may not give any more. True when there is more.
    bool Withdraw(double until);
    /// The other PCs that may have files of this project, sorted.
    std::vector<std::string> PcsOf(const std::string& id) const;
    /// Every cause is seen here: the rights, the list of the people and the catalogue.
    void LookWhoMayHave(const std::string& id, Queue& queue);
    /// The id of the file with this path that others may have from here, or empty.
    static std::string GivenAt(const Projects::Project& project, const PathRules& rules, const std::string& path);
    /// Says to it which files it may give, and to whom. True when there is more.
    bool Offer(const std::string& id, Queue& queue, double until);
    /// Says to the others which current versions are here. Only after the records of these, and after Offer: who asks sooner gets nothing.
    void TellHave(const std::string& id, Queue& queue);
    /// Another PC says what it has, or asks for that.
    void TakeHave(const std::string& id, const std::string& pc, const Json& message);
    void AskHave(const std::string& id);
    /// The other PCs that have this version, those that are connected first. What a PC said stays known while it is off.
    std::vector<std::string> WhoHas(const std::string& id, const Record& version) const;
    /// Waits for what another thread writes, before somebody changes the state or takes it away.
    static void EndSave(Queue& queue);
    /// To all but one, when it is on the disk.
    void TellLater(const std::string& id, Queue& queue, const std::vector<Record>& records, const std::string& butNot);
    void Give(const std::string& id, const std::string& pc, const std::vector<State::Give>& gives);
    /// From the changes of the list: the numbers of all PCs that were taken out. Who did it may have none of their versions, or be off.
    void FindRemoved();
    bool MayHear(const std::string& id, const std::string& pc) const;
    /// Null when this PC is not connected, or may not hear of the project.
    Peer* Hearing(const std::string& id, const std::string& pc);
    void Say(const std::string& id, const std::string& pc, const Json& message);
    /// The next order for the program, empty when nothing waits.
    std::string NextOrder(const std::string& pc, Peer& peer);
    /// It has all when it took what is on its way, and then the two meet again.
    static void DropAll(Peer& peer) { peer.out.clear(), peer.gives.clear(), peer.knowsHave.clear(), peer.meetsAgain = true; }
    void SayTaken(const std::string& pc, int connection);
    void Pump(const std::string& pc, Peer& peer);
    void Meet(const std::string& pc);

    Link& m_link;
    const Store& m_store;
    const Members& m_members;
    Projects m_projects;
    Catalogue m_catalogue;
    /// What others said of projects, each with the PC that it came from, until its signature was checked.
    std::deque<std::pair<std::string, Said>> m_heard;
    /// What the program signs or checks of the catalogue now, and the number of that, 0 when it has nothing.
    Said m_askedSaid;
    uint64_t m_saidBatch = 0;
    bool m_isOpen = false;
    double m_triesAgainAt = 0;
    std::string m_me, m_problem;
    std::map<std::string, Queue> m_queues;
    std::map<std::string, Peer> m_peers;
    /// By the PC and the project: the marks of the versions that it has.
    std::map<std::string, std::map<std::string, std::unordered_set<uint64_t>>> m_has;
    /// The ids and paths of a project that is not shared any more.
    std::deque<std::pair<std::string, std::string>> m_toWithdraw;
    uint64_t m_lastBatch = 0;
    int m_lastConnection = 0;
    /// Those of `checks` that are good, while their message is taken.
    std::unordered_set<std::string> m_good;
    std::set<uint32_t> m_removed;
    /// By their numbers. Each window reads its own.
    std::map<long long, Lines> m_lists;
    long long m_lastList = 0;
};

} // namespace next::team
