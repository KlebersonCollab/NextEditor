#pragma once
#include "nexthost/team/state.h"

namespace next::team {

/// What a person does to one asset with a button of its line, and what the line showed then. It is done only while the line still shows that:
/// at the press, before each step, and last when nothing else can change the project.
///
/// It is logic only. Get has the order of the steps, and the disk.
struct Deed {
    enum class Kind {
        /// For all: what is here goes to the bin.
        kDelete,
        /// Somebody deleted it, and here it goes to the bin too.
        kDeleteToo,
        /// Somebody deleted it, and it is an asset again for all.
        kKeep,
        /// Somebody gave it another name, and the file here gets that one.
        kRenameToo,
        /// Both changed it: the one of somebody comes in the place of mine, which goes to the bin.
        kTake,
        /// Both changed it: theirs comes beside mine.
        kTakeBoth,
        /// Both changed it: mine is the newest one.
        kMineCounts,
    };
    Kind kind = Kind::kDelete;
    std::string path;
    /// As in the line: the id of the file here, and the ids of the versions, with an empty one for a deletion.
    std::string here = {};
    std::vector<std::string> versions = {};
    /// The id of the version that comes.
    std::string take = {};
    /// The path that the file has here until it is renamed.
    std::string from = {};
    /// Where the other one comes to, beside mine.
    std::string beside = {};

    bool Fetches() const { return kind == Kind::kTake || kind == Kind::kTakeBoth; }
    bool Deletes() const { return kind == Kind::kDelete || kind == Kind::kDeleteToo; }
    /// The path of the file that it takes away, replaces or makes. Empty when it touches none: then no program that has one open can stop it.
    std::string At() const;
};

/// The fields of one of the `files` of an operation. Throws when one is not what it has to be.
Deed ReadDeed(Deed::Kind kind, const Json& file);
/// Why it may not be done, empty when it may.
std::string WhyNot(const Deed& deed, const State::Line& line, bool mayChange);

/// What is so in the folder now and the state has to know.
struct Took {
    std::string path, id;
    uint64_t size = 0;
    int64_t time = 0;
    /// It counts above all that is known, and is not only in its place.
    bool isNewest = false;
};
/// What the state has to hear after the deed, in this order. `sizeHere` is that of the file here, and `now` in seconds since 1970.
std::vector<Took> AfterDeed(const Deed& deed, const State::Line& line, uint64_t sizeHere, int64_t now);

} // namespace next::team
