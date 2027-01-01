#include "nexthost/services/ceiling.h"
#include "nexthost/week.h"
#include "platform/files.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace next::services {
namespace {

constexpr int kWeeksKept = 8;
constexpr unsigned long kLongestTurn = 2000; // milliseconds
constexpr int kTries = 5;
constexpr std::chrono::milliseconds kBetweenTries{20};
constexpr double kMostLimit = 1e12;
constexpr const char *kLimits = "limits", *kWeeks = "weeks", *kThings = "things", *kDearest = "dearest";

Json Empty() { return {{kLimits, Json::object()}, {kWeeks, Json::object()}}; }

/// If `json` has objects in so many steps, and numbers below.
bool HasShape(const Json& json, int steps) {
    return steps ? json.is_object() && std::ranges::all_of(json, [&](const Json& each) { return HasShape(each, steps - 1); }) : json.is_number();
}

/// Throws when the file is there and cannot be read: what is not known may not be taken for nothing.
Json ReadCounts(const std::filesystem::path& file) {
    std::error_code problem;
    const bool isThere = std::filesystem::exists(file, problem);
    if (!isThere && !problem) return Empty();
    Json counts = Json::parse(ReadFile(file), nullptr, false);
    for (int tries = 1; counts.is_discarded() && tries < kTries; ++tries) {
        std::this_thread::sleep_for(kBetweenTries); // another program holds it at this moment
        counts = Json::parse(ReadFile(file), nullptr, false);
    }
    if (!counts.is_object() || !HasShape(counts.value(kLimits, Json()), 2) || !HasShape(counts.value(kWeeks, Json()), 4)) throw std::runtime_error("The count of what the services used this week cannot be read. Without its file, ceiling.json, it begins anew and has no limit");
    return counts;
}

void WriteCounts(const std::filesystem::path& file, const Json& counts) {
    if (const std::string wrong = WriteWhole(file, counts.dump(1)); !wrong.empty()) throw std::runtime_error("The count of what the services used this week could not be written: " + wrong);
}

/// Nothing else counts while this is there.
class Turn {
public:
    explicit Turn(const std::filesystem::path& file) : m_turn(file, kLongestTurn) {
        if (!m_turn.IsMine()) throw std::runtime_error("Another window is writing the count of the services. Try again");
    }

private:
    FileTurn m_turn;
};

double NumberOf(const Json& json, std::initializer_list<std::string> path) {
    const Json* at = &json;
    for (const std::string& name : path) {
        const auto found = at->is_object() ? at->find(name) : at->end();
        if (!at->is_object() || found == at->end()) return 0;
        at = &*found;
    }
    return at->is_number() ? at->get<double>() : 0;
}

bool HasLimit(const Json& counts, const std::string& service, const std::string& kind) { return counts[kLimits].contains(service) && counts[kLimits][service].contains(kind); }

/// Of all kinds of work together.
double DollarsOf(const Json& counts, const std::string& week, const std::string& service) {
    double sum = 0;
    if (counts[kWeeks].contains(week) && counts[kWeeks][week].contains(service))
        for (const auto& [kind, used] : counts[kWeeks][week][service].items()) sum += NumberOf(used, {kDollars});
    return sum;
}

/// "Monday, 4 January".
std::string DayOf(int64_t time) {
    const std::tm day = LocalOf(time);
    char text[32] = {};
    std::strftime(text, sizeof text, "%B", &day);
    return std::format("Monday, {} {}", day.tm_mday, std::string(text)); // the array itself would be written with its zeros
}

std::string WhyNotIn(const Json& counts, const std::string& service, const std::string& name, const std::string& kind, double things, int64_t now) {
    const int64_t week = WeekOf(now);
    const std::string key = std::to_string(week), until = DayOf(MidnightBefore(week, -7));
    if (HasLimit(counts, service, kind)) {
        const double most = NumberOf(counts, {kLimits, service, kind}), used = NumberOf(counts, {kWeeks, key, service, kind, kThings});
        if (used + things > most) return std::format("{} is at the limit that the person set for a week: {:.0f} of {:.0f} are used and this can take {:.0f}. It begins anew on {}", name, used, most, things, until);
    }
    if (HasLimit(counts, service, kDollars)) {
        const double most = NumberOf(counts, {kLimits, service, kDollars}), used = DollarsOf(counts, key, service), dearest = NumberOf(counts, {kWeeks, key, service, kind, kDearest});
        if (used >= most || used + dearest > most) return std::format("{} is at the limit that the person set for a week: ${:.2f} of ${:.2f} are used. It begins anew on {}", name, used, most, until);
    }
    return {};
}

void Add(Json& counts, const Ceiling::Held& held, Amount amount) {
    Json& used = counts[kWeeks][std::to_string(held.week)][held.service][held.kind];
    used[kThings] = std::max(0.0, NumberOf(used, {kThings}) + amount.things);
    used[kDollars] = std::max(0.0, NumberOf(used, {kDollars}) + amount.dollars);
}

} // namespace

std::string Ceiling::WhyNot(const std::string& service, const std::string& name, const std::string& kind, double things, int64_t now) const {
    try {
        return WhyNotIn(ReadCounts(m_file), service, name, kind, things, now);
    } catch (const std::exception& wrong) { return wrong.what(); }
}

std::string Ceiling::Take(const std::string& service, const std::string& name, const std::string& kind, double things, int64_t now, Held& held) const {
    try {
        const Turn turn(m_file);
        Json counts = ReadCounts(m_file);
        if (std::string why = WhyNotIn(counts, service, name, kind, things, now); !why.empty()) return why;
        const int64_t week = WeekOf(now), oldest = MidnightBefore(week, 7 * (kWeeksKept - 1));
        const Held taken{service, kind, week, {things, NumberOf(counts, {kWeeks, std::to_string(week), service, kind, kDearest})}};
        Add(counts, taken, taken.most);
        std::vector<std::string> old;
        for (const auto& [key, of] : counts[kWeeks].items())
            if (std::strtoll(key.c_str(), nullptr, 10) < oldest) old.push_back(key);
        for (const std::string& key : old) counts[kWeeks].erase(key);
        WriteCounts(m_file, counts);
        held = taken;
        return {};
    } catch (const std::exception& wrong) { return wrong.what(); }
}

void Ceiling::Settle(Held& held, Amount used) const {
    const Held was = std::exchange(held, {});
    if (!was || (used.things == was.most.things && used.dollars == was.most.dollars && !used.dollars)) return;
    try {
        const Turn turn(m_file);
        Json counts = ReadCounts(m_file);
        Add(counts, was, {used.things - was.most.things, used.dollars - was.most.dollars});
        Json& dearest = counts[kWeeks][std::to_string(was.week)][was.service][was.kind][kDearest];
        dearest = std::max(dearest.is_number() ? dearest.get<double>() : 0, used.dollars);
        WriteCounts(m_file, counts);
    } catch (const std::exception&) {
        return; // the larger number stays
    }
}

void Ceiling::SetLimit(const std::string& service, const std::string& kind, double most) const {
    if (!(most <= kMostLimit)) throw std::runtime_error("That is not a number for a limit");
    const Turn turn(m_file);
    Json counts = ReadCounts(m_file);
    if (most >= 0) counts[kLimits][service][kind] = kind == kDollars ? std::round(most * 100) / 100 : std::floor(most);
    else if (HasLimit(counts, service, kind)) counts[kLimits][service].erase(kind);
    WriteCounts(m_file, counts);
}

Json Ceiling::State(int64_t now) const {
    Json state = Empty();
    state["problem"] = "";
    try {
        state.update(ReadCounts(m_file));
    } catch (const std::exception& wrong) { state["problem"] = wrong.what(); }
    state["week"] = WeekOf(now);
    return state;
}

} // namespace next::services
