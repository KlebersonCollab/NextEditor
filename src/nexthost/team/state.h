#pragma once
#include "nexthost/team/records.h"
#include <array>
#include <deque>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace next::team {

/// What the team knows of the assets of one project, and which version of each is in the folder here.
///
/// For each path it keeps the versions that no other one is newer than: one, or several when PCs changed it without knowing of each other. Two
/// states that got the same records are equal, in whatever order they came and however often. No clock has a part in it.
///
/// It is logic only: it reads no asset, and who uses it sends the messages. What it says has to be on the disk (Save) before it is told to
/// another PC, or a crash in between makes this PC count the same number twice.
class State {
public:
    struct Means {
        /// The signature of these bytes by this PC, empty when there is none.
        std::function<std::string(const std::string& bytes)> sign;
        /// If the PC of record.by signed the bytes, and may change this project.
        std::function<bool(const Record& record, const std::string& bytes)> check;
        /// Any number, for a new life of the state.
        std::function<uint32_t()> random;
    };
    /// What a change here gave: a record to tell to all, or nothing when the team knew it already. Or why it was not done.
    struct Made {
        std::optional<Record> record = {};
        std::string problem = {};
    };
    /// A current version that somebody has to hear of. The path is the one that the state has, which stays as long as the state.
    struct Give {
        const std::string* path = nullptr;
        uint64_t mark = 0;
    };
    struct Received {
        /// For the PC that sent the message, and what it does not have. The project is to be added.
        std::vector<Json> answers = {};
        std::vector<Give> gives = {};
        /// What was new here, for every other PC that is connected, and what this PC made because of it, for all.
        std::vector<Record> news = {}, made = {};
        /// Each with its reason, at most 20 of them.
        std::vector<std::string> refused = {};
    };
    enum class What {
        kSame,
        kBehind,
        /// Changed by two without knowing of each other: the person has to choose.
        kBoth,
        kNotHere,
        /// Deleted by somebody, and still here.
        kDeleted,
        /// It is here with its old path: one press renames it.
        kRenamed,
        /// Changed here by a person who may not change the project.
        kOnlyHere,
    };
    struct Line {
        std::string path;
        What what = What::kSame;
        /// The versions to choose from, those of the later time first. That order is all that a clock decides. When deleted, the deletion.
        std::vector<Record> versions = {};
        /// Id of the file that is here, empty when none is.
        std::string here = {};
        std::string from = {};
        /// Why this PC neither offers nor fetches it.
        std::string refused = {};
    };

    State(std::string project, uint32_t pc, Means means);
    /// A copy would point at the paths of the other one.
    State(const State&) = delete;
    State& operator=(const State&) = delete;
    State(State&&) = default;
    State& operator=(State&&) = default;

    /// Without it a change stays a difference of this copy.
    void SetMayChange(bool mayChange) { m_mayChange = mayChange; }
    bool MayChange() const { return m_mayChange; }

    /// A file of the rules has this content now, also when it is found for the first time.
    Made Changed(const std::string& path, const std::string& id, uint64_t size, int64_t time);
    /// The person deleted it. A file that only is not there, such as after a pull of git, is Lost.
    Made Deleted(const std::string& path, int64_t time);
    void Lost(const std::string& path);
    /// The project is in another folder now, and the files there can be older ones. So nothing is known of them, and this PC counts as a new one:
    /// an older file says both, and is not told as the newest.
    void LeaveFolder();
    /// Two records: the new path with the old one in it, and the old path as deleted.
    std::vector<Made> Renamed(const std::string& from, const std::string& to, uint64_t size, int64_t time);
    /// The path of a file with this content that was lost, for a caller that saw a new file appear within a minute.
    std::string LostWith(const std::string& id) const;
    /// This version is in its place now, or the file was deleted after a deletion. When a change made here is not in it, the person has chosen
    /// against their own, and that is told.
    Made Took(const Record& version, int64_t time);
    /// What is here counts above all that is known: Mine counts, Keep it, Get both, and Take back the version of somebody.
    Made MakeNewest(const std::string& path, const std::string& id, uint64_t size, int64_t time);
    /// The PCs that were ever taken out of the team. Who is new would refuse what they signed, so this PC signs those versions, and nothing else
    /// of them changes: a change that was made on top of one is newer than it, whoever signed it. Of two that did so at once, one stays.
    std::vector<Record> SignAgain(std::set<uint32_t> removed);
    /// What Means::sign gives when the signature comes later. Until SetSign, nothing of this state may be told.
    static constexpr const char* kSignedLater = "-";
    /// False when the record is no current version any more, so that nobody has to hear of it.
    bool SetSign(const Record& record);
    /// The current versions that wait for SetSign.
    std::vector<Record> Unsigned() const;

    /// The first message of a meeting. One side sends it, and each gives what Receive answers to the other until nothing is answered.
    Json Digests() const;
    /// Nothing when the record is no current version any more.
    std::optional<Give> GiveOf(const Record& record) const;
    /// Takes as many as one message has room for. What is no current version any more is left out, as the newer one is told too. Null when none is left.
    Json NextMessage(std::deque<Give>& gives) const;
    Received Receive(const Json& message);

    /// Which current versions are whole here, as messages: after a meeting, or only those of these paths. When `mayCount` is false they name each
    /// one that is here, for a PC whose state is not equal yet.
    std::vector<Json> Have(bool mayCount = true) const;
    Json Have(const std::vector<std::string>& paths) const;
    /// Takes such a message of another PC into what is known of it. False when the two states are not equal yet, so a meeting has to come first.
    bool ReadHave(const Json& message, std::unordered_set<uint64_t>& has) const;
    /// What stands for the record in these messages.
    uint64_t MarkOf(const Record& record) const;

    /// The paths that have a line, sorted. They stay as long as the state.
    std::vector<const std::string*> Paths() const;
    bool Has(const std::string& path) const { return FindItem(path); }
    /// The line of one of them as it is now. A path that has none any more says deleted.
    Line LineOf(const std::string& path, const PathRules& rules) const;
    size_t Count() const { return m_count; }
    /// The paths of the files that are in the folder.
    std::vector<std::string> Here() const;
    /// The id of the file that is there with this path, empty when none is or when it may not be told.
    std::string HereAt(const std::string& path) const;
    uint64_t SizeHere(const std::string& path) const;
    /// If this PC made the version that is there, so that nobody else may have it.
    bool IsMadeHere(const std::string& path) const;

    std::string Text() const;
    /// Takes the place of all. False when something in it was not whole: what could be read is there, and this PC counts as a new one.
    bool Read(const std::string& text);
    std::string Save(const std::filesystem::path& file) const;
    bool Load(const std::filesystem::path& file);

private:
    struct Mark {
        uint64_t first = 0, second = 0;
        bool operator==(const Mark&) const = default;
    };
    struct Head {
        Record record;
        Mark mark;
    };
    /// The file in the folder here.
    struct Mine {
        /// Of the version that it is or was made from. Without any the file was never seen.
        Versions versions = {};
        std::string id = {};
        uint64_t size = 0;
        bool isHere = false;
        /// The life in which this PC made that version, and its count in it before that.
        std::optional<uint32_t> life = {};
        uint64_t before = 0;
        /// Id of what is here and may not be told.
        std::string untold = {};
    };
    struct Entry {
        std::vector<Head> heads = {};
        Mine mine = {};
    };
    using Group = std::map<std::string, Entry>;
    using Item = Group::value_type;
    struct ByPath {
        bool operator()(const Item* one, const Item* other) const { return one->first < other->first; }
    };
    enum class Merged { kNew, kKnown, kRefused };

    /// What a path is, and its versions to choose from. Nothing when it has no line.
    static std::optional<What> WhatOf(const Entry& entry, std::vector<const Record*>& versions);
    /// The old path when the file that is missing here only has another name now.
    const Item* RenamedFrom(const Record& version) const;
    /// Its path, when another one has the same file on Windows and that one is taken.
    const std::string* TakenBy(const Item& item) const;

    const Item* FindItem(const std::string& path) const;
    Entry* Find(const std::string& path);
    Entry* FindOrMake(const std::string& path);
    Merged Merge(const Record& record, bool isOurs, std::string& problem, std::vector<Record>* made);
    Made Issue(Record record);
    Made Make(const std::string& path, const std::string& id, uint64_t size, const Versions& base, int64_t time, const std::string& from = {});
    Made Change(const std::string& path, const std::string& id, uint64_t size, int64_t time, const std::string& from);
    /// Which of two records of the same version stays: the same one on every PC that knows who was taken out.
    bool IsBefore(const Head& one, const Head& other) const;
    std::optional<Writer> CountedTwice(const Entry& entry, const Record& record) const;
    static void JoinEqual(Entry& entry);
    /// If the team knows what the file here is or was made from. Otherwise it is a change that nobody has.
    static bool IsKnown(const Entry& entry);
    void BeginLife();
    Writer Me() const { return {m_pc, m_lives.back()}; }
    uint64_t Total() const;

    std::string m_project;
    uint32_t m_pc;
    Means m_means;
    bool m_mayChange = true;
    std::set<uint32_t> m_removed;
    /// The last one is that of now.
    std::vector<uint32_t> m_lives;
    std::array<Group, 256> m_groups;
    /// All of them by their paths, and by a hash of what Windows takes for the same path, so that the page does not wait for a sort.
    std::set<const Item*, ByPath> m_sorted;
    std::unordered_multimap<size_t, const Item*> m_folded;
    /// The sum of the marks of each group, so that one record more changes it without reading the others.
    std::array<uint64_t, 256> m_digests = {};
    size_t m_count = 0;
};

} // namespace next::team
