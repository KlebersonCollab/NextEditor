#pragma once
#include "nexthost/team/link.h"
#include "nexthost/team/members.h"
#include "nexthost/team/projects.h"
#include "nexthost/team/store.h"
#include <deque>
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
    /// What was seen in the folder of the project. Without an id the person deleted it.
    struct Change {
        std::string path, id;
        uint64_t size = 0;
        int64_t time = 0;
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
    /// The words "state" and "taken" of another PC. They can be anything.
    void TakeWord(const std::string& pc, const Json& word);
    /// "signed-records" and "checked-records".
    void TakeBatch(const Json& line);

    // What these give as text is what went wrong, empty when nothing did.
    std::string Share(const Shared& shared, const std::filesystem::path& folder);
    std::string Unshare(const std::string& id);
    bool Has(const std::string& id) const { return m_projects.Find(id) != nullptr; }
    void Changed(const std::string& id, std::vector<Change> changes);
    /// The shared projects for the page.
    Json List() const;
    /// 500 assets of a project from the one with this number on. Without a `list` they are looked up, and the answer has the number of that
    /// list for the next call. Null when that list is not there any more.
    Json Assets(const std::string& id, long long list, size_t from);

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
        std::vector<Record> records;
        /// For one PC: whole messages.
        std::vector<Json> messages;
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
        /// PCs that were taken out and whose versions were looked at already.
        std::set<uint32_t> signedAgain;
        bool isDirty = false;
        double savedAt = 0, saveTook = 0;
        size_t refused = 0;
        std::string why, problem;
    };
    struct Peer {
        int connection = 0;
        bool isOn = false, meetsAgain = false;
        /// Orders for the program that wait, and how many messages the other one has not taken yet.
        std::deque<std::string> out;
        int open = 0;
        /// Messages from there that were not looked at.
        int in = 0;
    };
    /// What the page reads in pieces.
    struct Lines {
        long long number = 0;
        std::string project;
        std::vector<State::Line> lines;
        double usedAt = 0;
    };

    void TryOpen(const std::string& me);
    /// True when there is more to do at once.
    bool Work(const std::string& id, Queue& queue, double until);
    void TakeStep(const std::string& id, Queue& queue);
    void TakeMessage(const std::string& id, Queue& queue, const Step& step);
    void AskSigns(const std::string& id, Queue& queue);
    /// Asks who signed these records, whose message stays at the front of the queue until the answer.
    void AskCheck(const std::string& id, Queue& queue, const Json& records);
    void SaveAndTell(const std::string& id, Queue& queue);
    /// To all but one, when it is on the disk.
    void TellLater(Queue& queue, std::vector<Record> records, const std::string& butNot);
    /// From the changes of the list: the numbers of the PCs that this one took out.
    void FindRemoved();
    bool MayHear(const std::string& id, const std::string& pc) const;
    void Say(const std::string& id, const std::string& pc, const Json& message);
    void SayTaken(const std::string& pc, int connection);
    void Pump(const std::string& pc, Peer& peer);
    void Meet(const std::string& pc);

    Link& m_link;
    const Store& m_store;
    const Members& m_members;
    Projects m_projects;
    bool m_isOpen = false;
    double m_triesAgainAt = 0;
    std::string m_me, m_problem;
    std::map<std::string, Queue> m_queues;
    std::map<std::string, Peer> m_peers;
    uint64_t m_lastBatch = 0;
    int m_lastConnection = 0;
    /// Those of `checks` that are good, while their message is taken.
    std::unordered_set<std::string> m_good;
    std::vector<uint32_t> m_removed;
    Lines m_list;
    long long m_lastList = 0;
};

} // namespace next::team
