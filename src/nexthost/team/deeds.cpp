#include "nexthost/team/deeds.h"
#include <algorithm>

namespace next::team {
namespace {

using Kind = Deed::Kind;
using What = State::What;

bool IsFor(Kind kind, What what) {
    switch (kind) {
    case Kind::kDelete: return what == What::kSame || what == What::kBehind || what == What::kBoth || what == What::kNotHere;
    case Kind::kDeleteToo:
    case Kind::kKeep: return what == What::kDeleted;
    case Kind::kRenameToo: return what == What::kRenamed;
    case Kind::kTake:
    case Kind::kTakeBoth:
    case Kind::kMineCounts: return what == What::kBoth;
    }
    return false;
}

/// The others hear of it as a change that this person made.
bool IsChange(Kind kind) { return kind != Kind::kDeleteToo && kind != Kind::kRenameToo && kind != Kind::kTake; }

std::vector<std::string> Sorted(std::vector<std::string> ids) {
    std::ranges::sort(ids);
    return ids;
}

const Record* VersionWith(const State::Line& line, const std::string& id) {
    const auto found = std::ranges::find(line.versions, id, &Record::id);
    return found == line.versions.end() ? nullptr : &*found;
}

} // namespace

std::string Deed::At() const {
    if (kind == Kind::kRenameToo) return from;
    if (kind == Kind::kTakeBoth) return beside;
    return kind == Kind::kTake || (Deletes() && !here.empty()) ? path : "";
}

Deed ReadDeed(Kind kind, const Json& file) {
    Deed deed{.kind = kind, .path = file.at("path"), .here = file.at("here"), .versions = file.at("versions").get<std::vector<std::string>>()};
    if (deed.Fetches()) deed.take = file.at("take");
    if (kind == Kind::kRenameToo) deed.from = file.at("from");
    return deed;
}

std::string WhyNot(const Deed& deed, const State::Line& line, bool mayChange) {
    std::vector<std::string> versions;
    for (const Record& version : line.versions) versions.push_back(version.id);
    if (!IsFor(deed.kind, line.what) || deed.here != line.here || deed.from != (deed.kind == Kind::kRenameToo ? line.from : "") || Sorted(deed.versions) != Sorted(std::move(versions))) return "it changed meanwhile";
    if (!mayChange && IsChange(deed.kind)) return "you may not change this project";
    // Who deletes what has no file here touches none, so a name that cannot be here does not matter
    if (!line.refused.empty() && !(deed.Deletes() && deed.here.empty())) return line.refused;
    if (deed.Fetches() && (deed.take.empty() || deed.take == deed.here || !VersionWith(line, deed.take))) return "this version is not one to choose from";
    if ((deed.kind == Kind::kTakeBoth || deed.kind == Kind::kMineCounts) && (deed.here.empty() || !VersionWith(line, deed.here))) return "the team does not know the file here yet";
    return "";
}

std::vector<Took> AfterDeed(const Deed& deed, const State::Line& line, uint64_t sizeHere, int64_t now) {
    const auto took = [&](const std::string& id) {
        const Record* const version = VersionWith(line, id);
        return Took{.path = deed.path, .id = id, .size = version ? version->size : 0, .time = version ? version->time : now};
    };
    const auto newest = [&](Took each) { return each.isNewest = true, std::vector<Took>{std::move(each)}; };
    switch (deed.kind) {
    case Kind::kDelete: return newest({.path = deed.path, .id = {}, .time = now});
    case Kind::kDeleteToo: return {took("")};
    case Kind::kKeep: return newest({.path = deed.path, .id = deed.here, .size = sizeHere, .time = now});
    case Kind::kRenameToo: return {took(line.versions.front().id), {.path = deed.from, .id = {}, .time = now}};
    case Kind::kTake: return {took(deed.take)};
    case Kind::kTakeBoth:
    case Kind::kMineCounts: return newest(took(deed.here));
    }
    return {};
}

} // namespace next::team
