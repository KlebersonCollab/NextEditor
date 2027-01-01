/// Lets states of a team change, lose messages and meet, for test_team_state.py: team_state_probe <question as JSON>. The "deed" of the question
/// says which part. The answer is one line of JSON.
#include "nexthost/team/rules.h"
#include "nexthost/team/state.h"
#include "platform/files.h"
#include <algorithm>
#include <bitset>
#include <cstdio>
#include <format>
#include <memory>
#include <random>
#include <ranges>
#include <windows.h>

namespace {

using namespace next;
using namespace next::team;
using Random = std::mt19937_64;
using What = State::What;

constexpr const char* kProject = "first-commit";
constexpr const char* kWhats[] = {"same", "behind", "both", "not here", "deleted", "renamed", "only here"};

uint64_t Number(std::string_view text) {
    uint64_t hash = 14695981039346656037ull;
    for (const unsigned char each : text) hash = (hash ^ each) * 1099511628211ull;
    return hash;
}

std::string IdOf(const std::string& content) { return std::format("{0:016x}{1:016x}{0:016x}{1:016x}", Number(content), Number(content + "-")); }

/// In place of nextlink: what only the PC of this number could sign.
std::string SignOf(uint32_t pc, const std::string& bytes) { return std::format("pc{}-{:016x}", pc, Number(bytes)); }

using Removed = std::shared_ptr<std::set<uint32_t>>;

/// It refuses what those signed that it knows to be taken out.
State MakeState(uint32_t pc, std::shared_ptr<Random> random, Removed removed = std::make_shared<std::set<uint32_t>>()) {
    return {kProject, pc, {[pc](const std::string& bytes) { return SignOf(pc, bytes); }, [removed](const Record& record, const std::string& bytes) { return !removed->contains(record.by.pc) && record.sign == SignOf(record.by.pc, bytes); },
                           [random] { return static_cast<uint32_t>((*random)()); }}};
}

Json MessageOf(const Record& record) { return {{"records", {RecordJson(record)}}}; }

/// All that a PC says to such a message.
std::vector<Json> AnswersOf(const State& state, const State::Received& received) {
    std::deque<State::Give> gives(received.gives.begin(), received.gives.end());
    std::vector<Json> answers = received.answers;
    for (Json message; !(message = state.NextMessage(gives)).is_null();) answers.push_back(std::move(message));
    return answers;
}

std::vector<State::Line> LinesOf(const State& state, const PathRules& rules) {
    std::vector<State::Line> lines;
    for (const std::string* const path : state.Paths()) lines.push_back(state.LineOf(*path, rules));
    return lines;
}

/// Gives each message to the other one until nothing is left to say. Returns the bytes that moved. Of a hundred messages some are lost.
template<typename News> size_t Meet(State& one, State& other, Random& random, int lost, News news) {
    std::vector<std::pair<bool, Json>> messages = {{true, one.Digests()}};
    size_t bytes = 0;
    for (size_t i = 0; i < messages.size(); ++i) {
        const auto [isForOther, message] = std::move(messages[i]);
        if (lost && static_cast<int>(random() % 100) < lost) continue;
        bytes += message.dump().size();
        State::Received received = (isForOther ? other : one).Receive(message);
        for (Json& answer : AnswersOf(isForOther ? other : one, received)) messages.emplace_back(!isForOther, std::move(answer));
        news(isForOther, received);
    }
    return bytes;
}

constexpr auto kNobody = [](bool, const State::Received&) {};

std::vector<Record> HeadsOf(const State& state, const std::string& path = {}) {
    std::vector<std::pair<std::string, Record>> heads;
    std::string problem;
    const std::string text = state.Text();
    for (size_t start = 0, end; (end = text.find('\n', start)) != std::string::npos; start = end + 1) {
        if (!text.compare(start, 8, "{\"path\":") && (path.empty() || !text.compare(start + 9, path.size() + 1, path + "\""))) {
            const Json line = Json::parse(text.substr(start, end - start));
            if (auto record = ReadRecord(line, problem)) heads.emplace_back(line["path"].dump() + line["versions"].dump() + record->id + std::format("{:020}", record->time) + record->sign, std::move(*record));
        }
    }
    std::ranges::sort(heads, {}, &std::pair<std::string, Record>::first); // the time decides only between two that are the same for the person
    std::vector<Record> records;
    for (auto& [key, record] : heads) records.push_back(std::move(record));
    return records;
}

PathRules AllAllowed() {
    return {.project = "C:/p", .isAsset = [](const std::string&) { return true; }, .allowedKinds = {}};
}

/// What really was known to who made each change, told apart from what the versions say of it.
class Team {
    using Past = std::bitset<256>;
    struct File {
        std::string id;
        Past past;
        bool isHere = false;
    };
    struct Pc {
        std::unique_ptr<State> state;
        std::map<std::string, File> files;
        std::vector<Json> inbox;
        int64_t clock = 0;
        /// The state and the files of before, and how many changes there were.
        std::string backup = {};
        std::map<std::string, File> backupFiles = {};
        size_t backupAt = 0;
        /// Who was taken out, as far as it heard.
        Removed removed = std::make_shared<std::set<uint32_t>>();
    };

public:
    enum class Trouble { kNone, kLosesStates, kGoesBack };

    Team(uint64_t seed, uint64_t clocks) : m_random(std::make_shared<Random>(seed)) {
        Random clock(clocks);
        for (uint32_t i = 0; i < 5; ++i) {
            m_pcs.push_back({nullptr, {}, {}, static_cast<int64_t>(clock() % 4'000'000'000)});
            Begin(i);
        }
    }

    /// Empty when all holds.
    std::string Run(Trouble trouble, bool takesOut) {
        m_trouble = trouble, m_takesOut = takesOut;
        for (int i = 0; i < 60 && m_changes.size() < 240; ++i) Step(), Show(i);
        for (size_t at = 0; at < m_pcs.size(); ++at) Hear(at);
        for (int round = 0; round < 3; ++round)
            for (size_t one = 0; one < m_pcs.size(); ++one)
                for (size_t other = one + 1; other < m_pcs.size(); ++other)
                    if (!IsOut(one) && !IsOut(other)) MeetWhole(one, other), Show(100 + round);
        return Check();
    }
    size_t TakenOut() const { return m_out.size(); }
    /// Says on the error output what each step changed at this path, to see how a red seed came about.
    void Trace(const std::string& path) { m_trace = path; }
    size_t Changes() const { return m_changes.size(); }
    size_t Conflicts() const { return m_conflicts; }
    std::string Result() const {
        std::string all;
        for (const Record& each : HeadsOf(*m_pcs[0].state)) all += each.path + each.id + VersionsJson(each.versions).dump();
        return all;
    }

private:
    size_t Any(size_t count) { return (*m_random)() % count; }
    bool IsOut(size_t at) const { return m_out.contains(static_cast<uint32_t>(at + 1)); }
    size_t PartnerOf(size_t at) {
        size_t other = (at + 1 + Any(4)) % 5;
        while (other == at || IsOut(other)) other = (other + 1) % 5;
        return other;
    }

    void Begin(size_t at) { m_pcs[at].state = std::make_unique<State>(MakeState(static_cast<uint32_t>(at + 1), m_random, m_pcs[at].removed)); }

    void SignAgain(size_t at) {
        Pc& pc = m_pcs[at];
        const std::vector<Record> before = HeadsOf(*pc.state);
        for (const Record& each : pc.state->SignAgain(*pc.removed)) {
            const auto same = std::ranges::find_if(before, [&](const Record& one) { return one.path == each.path && one.id == each.id && one.versions == each.versions; });
            if (same == before.end()) m_problem = "who signed it again changed it: " + RecordJson(each).dump();
            Keep(each, same == before.end() ? Past() : PastOf(*same), false);
            Send(at, each);
        }
    }

    void Hear(size_t at) {
        if (IsOut(at) || *m_pcs[at].removed == m_out) return;
        *m_pcs[at].removed = m_out;
        SignAgain(at);
    }

    /// What it has is at one of the others, and what it says later counts only for who did not hear of it.
    void TakeOut(size_t who, size_t by) {
        Hear(who), Hear(by); // two that meet have the same list first
        MeetWhole(who, by);
        m_out.insert(static_cast<uint32_t>(who + 1));
        for (Pc& each : m_pcs) each.backup.clear(); // one of before could be without what nobody else has
        Hear(by);
    }

    void Show(int step) {
        for (size_t at = 0; !m_trace.empty() && at < m_pcs.size(); ++at) {
            std::string now;
            const std::string text = m_pcs[at].state->Text();
            for (size_t start = 0, end; (end = text.find('\n', start)) != std::string::npos; start = end + 1)
                if (const std::string line = text.substr(start, end - start); line.contains("\"" + m_trace + "\"") || line.contains("\"lives\"")) now += "    " + line.substr(0, line.find(",\"sign\"")) + "\n";
            if (std::exchange(m_shown[at], now) != now) std::fprintf(stderr, "step %d, PC %zu, %zu changes\n%s", step, at + 1, m_changes.size(), now.c_str());
        }
    }

    void Keep(const Record& record, Past past, bool isChange = true) {
        if (isChange) past.set(m_changes.size()), m_changes.push_back(record);
        m_pasts[m_pcs[0].state->MarkOf(record)] = past;
    }
    Past PastOf(const Record& record) { return m_pasts.at(m_pcs[0].state->MarkOf(record)); }

    /// The content that two have in common was known to both.
    void Absorb(Pc& pc, const std::string& path, File& file) {
        for (const Record& head : HeadsOf(*pc.state, path))
            if (head.id == file.id) file.past |= PastOf(head);
    }

    void Send(size_t from, const Record& record) {
        for (size_t i = 0; i < m_pcs.size(); ++i)
            if (i != from && Any(10) < 7) m_pcs[i].inbox.push_back(MessageOf(record));
    }

    void Learn(size_t at, const State::Received& received) {
        if (!received.refused.empty() && m_pcs[at].removed->empty()) m_problem = "refused: " + received.refused[0];
        for (const Record& each : received.news) {
            const auto file = m_pcs[at].files.find(each.path);
            if (file != m_pcs[at].files.end() && file->second.id == each.id) file->second.past |= PastOf(each);
            if (Any(2)) Send(at, each);
        }
        for (const Record& each : received.made) {
            Past& past = m_pcs[at].files[each.path].past;
            Keep(each, past), past = PastOf(each), Send(at, each);
        }
    }

    void MeetWhole(size_t one, size_t other, int lost = 0) {
        Meet(*m_pcs[one].state, *m_pcs[other].state, *m_random, lost, [&](bool isForOther, const State::Received& received) { Learn(isForOther ? other : one, received); });
    }

    void Made(size_t at, const std::string& path, File& file, const State::Made& made, Past past) {
        if (!made.problem.empty()) m_problem = made.problem;
        file.past = past;
        if (made.record) Keep(*made.record, past), file.past = PastOf(*made.record), Send(at, *made.record);
        file.id = made.record ? made.record->id : file.id;
        Absorb(m_pcs[at], path, file);
    }

    void Step() {
        const size_t at = Any(m_pcs.size()), what = Any(100);
        if (IsOut(at)) return;
        Pc& pc = m_pcs[at];
        const std::string path = std::format("art/{}.png", Any(4));
        const int64_t now = pc.clock += static_cast<int64_t>(Any(100));
        const auto known = pc.files.find(path);
        const bool isHere = known != pc.files.end() && known->second.isHere;
        if (what < 30) {
            File& file = pc.files[path];
            const std::string id = IdOf(Any(6) && m_contents ? std::to_string(++m_contents) : std::to_string(Any(++m_contents)));
            const State::Made made = pc.state->Changed(path, id, 5, now);
            file.id = id, file.isHere = true;
            Made(at, path, file, made, file.past);
        } else if (what < 36 && isHere) {
            File& file = known->second;
            const State::Made made = pc.state->Deleted(path, now);
            file.id.clear(), file.isHere = false;
            Made(at, path, file, made, file.past);
        } else if (what < 41 && isHere) {
            const std::string to = std::format("art/{}.png", Any(4));
            if (to == path || pc.files[to].isHere) return;
            File &file = pc.files[path], &target = pc.files[to];
            const std::vector<State::Made> made = pc.state->Renamed(path, to, 5, now);
            target.id = file.id, target.isHere = true;
            Made(at, to, target, made[0], target.past);
            file.id.clear(), file.isHere = false;
            if (made.size() > 1) Made(at, path, file, made[1], file.past);
        } else if (what < 52) {
            std::vector<Record> heads = HeadsOf(*pc.state, path);
            if (std::ranges::any_of(heads, [](const Record& each) { return !each.IsDeleted(); })) std::erase_if(heads, [](const Record& each) { return each.IsDeleted(); });
            if (heads.empty()) return;
            const Record version = heads[Any(heads.size())];
            File& file = pc.files[path];
            const State::Made made = pc.state->Took(version, now);
            file.id = version.id, file.isHere = !version.IsDeleted();
            Made(at, path, file, made, made.record ? file.past | PastOf(version) : PastOf(version));
        } else if (what < 57 && isHere) {
            Past all = known->second.past;
            for (const Record& each : HeadsOf(*pc.state, path)) all |= PastOf(each);
            Made(at, path, known->second, pc.state->MakeNewest(path, known->second.id, 5, now), all);
        } else if (what < 59 && isHere) {
            pc.state->Lost(path), known->second.isHere = false;
        } else if (what < 61) {
            if (const size_t who = Any(5); !m_takesOut) return;
            else if (who > 0 && who != at && !IsOut(who) && m_out.size() < 2) TakeOut(who, at); // the first one stays, as Check reads it
            else Hear(at);
        } else if (what < 64) {
            const std::string text = pc.state->Text();
            Begin(at);
            if (!pc.state->Read(text) || pc.state->Text() != text) m_problem = "the state is not what was saved";
            SignAgain(at);
        } else if (what < 67 && m_trouble == Trouble::kGoesBack) {
            if (pc.backup.empty() || Any(3) == 0) {
                pc.backup = pc.state->Text(), pc.backupFiles = pc.files, pc.backupAt = m_changes.size();
                return;
            }
            Begin(at);
            if (!pc.state->Read(pc.backup)) m_problem = "the backup is not whole";
            SignAgain(at);
            if (Any(2)) pc.files = pc.backupFiles; // otherwise only the state was put back
            for (size_t i = pc.backupAt; i < m_changes.size(); ++i)
                if (m_changes[i].by.pc == at + 1) m_left.set(i);
            for (auto& [name, file] : pc.files) {
                if (file.isHere) Made(at, name, file, pc.state->Changed(name, file.id, 5, now), file.past);
                else pc.state->Lost(name);
            }
        } else if (what < 66 && m_trouble == Trouble::kLosesStates) {
            const size_t partner = PartnerOf(at);
            Hear(at), Hear(partner);
            MeetWhole(at, partner);
            Begin(at);
            SignAgain(at);
            for (auto& [name, file] : pc.files) {
                if (file.isHere) Made(at, name, file, pc.state->Changed(name, file.id, 5, now), file.past);
                else file = {};
            }
        } else if (what < 70) {
            MeetWhole(at, PartnerOf(at), 30);
        } else if (!pc.inbox.empty()) {
            const auto message = pc.inbox.begin() + static_cast<std::ptrdiff_t>(Any(pc.inbox.size()));
            const Json taken = *message;
            pc.inbox.erase(message);
            Learn(at, pc.state->Receive(taken));
        }
    }

    std::string Check() {
        if (!m_problem.empty()) return m_problem;
        const auto text = [](const State& state) {
            std::string all;
            for (const Record& each : HeadsOf(state)) all += RecordJson(each).dump();
            return all;
        };
        const std::string first = text(*m_pcs[0].state);
        for (size_t at = 0; at < m_pcs.size(); ++at)
            if (const State& state = *m_pcs[at].state; !IsOut(at) && (text(state) != first || state.Digests() != m_pcs[0].state->Digests())) return "two states are not equal: " + text(state) + " and " + first;
        const std::vector<Record> heads = HeadsOf(*m_pcs[0].state);
        for (const Record& head : heads)
            if (m_out.contains(head.by.pc)) return "a new PC would refuse " + RecordJson(head).dump();
        std::map<std::string, Past> known;
        for (const Record& head : heads) known[head.path] |= PastOf(head);
        // A PC that was put back made a content that the team has from another change: that one stands for both, and what the same PC changed
        // before it was replaced by its own person. What others changed before it has to be known all the same
        for (size_t i = 0; m_trouble == Trouble::kGoesBack && i < m_changes.size(); ++i) {
            const Record& one = m_changes[i];
            if (std::ranges::none_of(std::views::iota(size_t{0}, m_changes.size()), [&](size_t other) { return known[one.path][other] && one.path == m_changes[other].path && one.id == m_changes[other].id; })) continue;
            const Past past = PastOf(one);
            for (size_t before = 0; before < m_changes.size(); ++before)
                if (before == i || (past[before] && m_changes[before].by.pc == one.by.pc && m_changes[before].path == one.path)) m_left.set(before);
        }
        for (size_t i = 0; i < m_changes.size(); ++i) {
            if (!known[m_changes[i].path][i] && !m_left[i]) return "a change was forgotten: " + RecordJson(m_changes[i]).dump();
            if (m_trouble != Trouble::kNone) continue;
            for (const Record& head : heads)
                if (head.path == m_changes[i].path && PastOf(head)[i] != head.versions.Covers(m_changes[i].versions)) return "a conflict that is none: " + RecordJson(m_changes[i]).dump() + RecordJson(head).dump();
        }
        for (size_t at = 0; at < m_pcs.size(); ++at) {
            if (IsOut(at)) continue;
            const Pc& pc = m_pcs[at];
            for (const State::Line& line : LinesOf(*pc.state, AllAllowed())) {
                m_conflicts += line.what == What::kBoth;
                const auto file = pc.files.find(line.path);
                if (line.here != (file != pc.files.end() && file->second.isHere ? file->second.id : "")) return "another file is here: " + line.path;
                if (line.what == What::kBehind && (file->second.past & ~known[line.path] & ~m_left).any()) return "it says behind and would lose a change: " + line.path;
            }
        }
        return "";
    }

    std::shared_ptr<Random> m_random;
    std::vector<Pc> m_pcs;
    std::vector<Record> m_changes;
    std::map<uint64_t, Past> m_pasts;
    std::string m_problem, m_trace;
    std::array<std::string, 5> m_shown;
    size_t m_contents = 0, m_conflicts = 0;
    Trouble m_trouble = Trouble::kNone;
    bool m_takesOut = false;
    /// The numbers of those that were taken out.
    std::set<uint32_t> m_out;
    /// Changes that a PC made after its backup and does not have any more. What another PC has of them is an old version when it makes more.
    Past m_left;
};

Json Simulate(const Json& asked) {
    const uint64_t seed = asked["seed"], runs = asked["runs"];
    size_t changes = 0, conflicts = 0, takenOut = 0;
    for (uint64_t i = 0; i < runs; ++i) {
        const uint64_t kind = (seed + i) % 4; // of the seed alone, so that one run can be done again
        const bool takesOut = (seed + i) / 4 % 2 == 1;
        const auto trouble = kind == 3 ? Team::Trouble::kLosesStates : kind == 1 ? Team::Trouble::kGoesBack : Team::Trouble::kNone;
        Team team(seed + i, seed + i);
        team.Trace(asked.value("trace", ""));
        const std::string problem = team.Run(trouble, takesOut);
        if (!problem.empty()) return {{"problem", problem}, {"seed", seed + i}, {"run", i}};
        changes += team.Changes(), conflicts += team.Conflicts(), takenOut += team.TakenOut();
        // Where one version can be there twice, the time in its bytes has a part in which one stays. What a PC then sends is more or less, and the
        // random steps after it are others
        if (i % 10 || takesOut || trouble == Team::Trouble::kGoesBack) continue;
        Team other(seed + i, ~seed - i); // the same with other clocks
        if (const std::string problem = other.Run(trouble, takesOut); !problem.empty() || other.Result() != team.Result()) return {{"problem", "the clock changed the result " + problem}, {"seed", seed + i}};
    }
    return {{"problem", ""}, {"changes", changes}, {"conflicts", conflicts}, {"taken out", takenOut}};
}

/// Seconds of the processor that this thread had, so that what other programs take is not in it.
double Worked() {
    FILETIME made, ended, system, user;
    GetThreadTimes(GetCurrentThread(), &made, &ended, &system, &user);
    const auto of = [](const FILETIME& time) { return static_cast<double>((static_cast<uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime) / 1e7; };
    return of(system) + of(user);
}

Json Many(const Json& asked) {
    const auto random = std::make_shared<Random>(1);
    const size_t count = asked["count"];
    State one = MakeState(1, random), other = MakeState(2, random), empty = MakeState(3, random);
    const auto path = [](size_t i) { return std::format("art/characters/part {}/door with a name {}.fbx", i % 300, i); };
    for (size_t i = 0; i < count; ++i) (i % 2 ? one : other).Changed(path(i), IdOf(std::to_string(i)), 1000, 1'800'000'000);
    Json result;
    const auto measure = [&](const char* name, State& from, State& to) {
        const auto start = Worked();
        const size_t bytes = Meet(from, to, *random, 0, kNobody);
        result[name] = {{"seconds", Worked() - start}, {"bytes", bytes}, {"equal", from.Digests() == to.Digests()}, {"count", to.Count()}};
    };
    measure("halves", one, other);
    measure("empty", empty, one);
    measure("nothing", one, other);
    one.Changed(path(7), IdOf("new"), 1000, 1'800'000'100);
    measure("one", one, other);
    measure("one the other way", empty, one);
    auto start = Worked();
    const std::string text = one.Text();
    State read = MakeState(1, random);
    const bool isWhole = read.Read(text);
    result["disk"] = {{"seconds", Worked() - start}, {"bytes", text.size()}, {"equal", isWhole && read.Text() == text}};
    start = Worked();
    const size_t lines = LinesOf(one, AllAllowed()).size();
    result["lines"] = {{"seconds", Worked() - start}, {"count", lines}};
    std::unordered_set<uint64_t> has;
    size_t bytes = 0;
    bool isEqual = true;
    for (const Json& each : one.Have()) bytes += each.dump().size(), isEqual = other.ReadHave(each, has) && isEqual;
    result["have"] = {{"bytes", bytes}, {"equal", isEqual}, {"count", has.size()}};
    return result;
}

/// What a person who means harm or a broken disk gives.
Json Harm(const Json& asked) {
    Random random(asked["seed"].get<uint64_t>());
    const auto lives = std::make_shared<Random>(2);
    State state = MakeState(1, lives), other = MakeState(2, lives);
    for (int i = 0; i < 20; ++i) state.Changed(std::format("a/{}.png", i), IdOf(std::to_string(i)), 9, 5), other.Changed(std::format("a/{}.png", i % 7), IdOf(std::to_string(i + 9)), 9, 5);
    std::vector<std::string> good = {state.Digests().dump(), other.Text()};
    for (const Json& each : other.Receive(state.Digests()).answers) {
        good.push_back(each.dump());
        for (const Json& answer : AnswersOf(state, state.Receive(each))) good.push_back(answer.dump());
    }
    for (const Json& each : state.Have()) good.push_back(each.dump());
    const Json kinds[] = {nullptr, true, -1, 1.5, 18446744073709551615ull, "", "x", Json::array(), Json::object(), Json::array({1}), {{"a", 1}}};
    size_t parsed = 0;
    std::unordered_set<uint64_t> has;
    const auto give = [&](const Json& json) {
        ++parsed;
        std::string problem;
        ReadRecord(json, problem);
        state.Receive(json);
        state.ReadHave(json, has);
    };
    for (uint64_t i = 0; i < asked["runs"].get<uint64_t>(); ++i) {
        std::string text = i % 3 ? good[random() % good.size()] : std::string(random() % 200, 'x');
        if (i % 3 == 0) for (char& each : text) each = static_cast<char>(random());
        else for (size_t many = random() % 4; many > 0; --many) text[random() % text.size()] = static_cast<char>(random() % 3 ? "0123456789\"{}[],:-.a"[random() % 20] : random());
        if (Json json = Json::parse(text, nullptr, false); !json.is_discarded()) give(json);
        if (Json json = Json::parse(good[2 + random() % (good.size() - 2)]); json.is_object()) { // one value is of another kind
            Json* place = &json;
            for (size_t deep = random() % 5; deep > 0 && place->is_structured() && !place->empty(); --deep) place = &*std::next(place->begin(), static_cast<std::ptrdiff_t>(random() % place->size()));
            *place = kinds[random() % std::size(kinds)];
            give(json);
        }
        if (i % 20 == 0) {
            State read = MakeState(1, lives);
            read.Read(text);
            WrongPath(text), FoldedPath(IsUtf8(text) ? text : ""), KindThatRuns(text), PathBeside("a.png", text, IdOf(""));
        }
    }
    State read = MakeState(1, lives);
    return {{"parsed", parsed}, {"whole", read.Read(state.Text()) && read.Digests() == state.Digests()}, {"count", state.Count()}};
}

/// The steps of a story, each one [PC, what, ...]. The answer has what each "see" shows.
Json Tell(const Json& asked) {
    const auto lives = std::make_shared<Random>(3);
    std::map<std::string, State> states;
    std::map<std::string, std::string> saved;
    std::map<std::string, std::unordered_set<uint64_t>> has;
    const auto stateOf = [&](const std::string& name) -> State& { return states.try_emplace(name, MakeState(static_cast<uint32_t>(name[0] - 'A' + 1), lives)).first->second; };
    PathRules rules = AllAllowed();
    Json seen = Json::array();
    int64_t time = 1000;
    for (const Json& step : asked["steps"]) {
        const std::string who = step[0], what = step[1], path = step.size() > 2 && step[2].is_string() ? step[2].get<std::string>() : "", more = step.size() > 3 && step[3].is_string() ? step[3].get<std::string>() : "";
        State& state = stateOf(who);
        State::Made made;
        const auto version = [&](const std::string& content) {
            for (const Record& each : HeadsOf(state, path))
                if (each.id == (content.empty() ? "" : IdOf(content))) return each;
            return Record{.path = path, .id = {}};
        };
        ++time;
        if (what == "changed") made = state.Changed(path, IdOf(more), 5, step.size() > 4 ? step[4].get<int64_t>() : time);
        else if (what == "deleted") made = state.Deleted(path, time);
        else if (what == "lost") state.Lost(path);
        else if (what == "renamed") seen.push_back(state.Renamed(path, more, 5, time).size());
        else if (what == "took") made = state.Took(version(more), time);
        else if (what == "newest") made = state.MakeNewest(path, IdOf(more), 5, time);
        else if (what == "sign again") {
            std::set<uint32_t> removed;
            for (const char each : path) removed.insert(static_cast<uint32_t>(each - 'A' + 1));
            seen.push_back(state.SignAgain(removed).size());
        }
        else if (what == "another folder") state.LeaveFolder();
        else if (what == "may not change") state.SetMayChange(false);
        else if (what == "save") saved[who] = state.Text();
        else if (what == "restore") seen.push_back(state.Read(saved[who]));
        else if (what == "load") seen.push_back(state.Read(path));
        else if (what == "text") seen.push_back(state.Text());
        else if (what == "meet") Meet(state, stateOf(path), *lives, 0, kNobody);
        else if (what == "receive") {
            const State::Received received = state.Receive(step[2]);
            seen.push_back({{"answers", AnswersOf(state, received)},{"refused", received.refused}, {"news", received.news.size()}, {"made", received.made.size()}});
        } else if (what == "lost with") seen.push_back(state.LostWith(IdOf(path)));
        else if (what == "have") {
            bool isEqual = true;
            for (const Json& each : state.Have()) isEqual = stateOf(path).ReadHave(each, has[who]) && isEqual;
            Json paths = Json::array();
            for (const Record& each : HeadsOf(stateOf(path)))
                if (has[who].contains(state.MarkOf(each))) paths.push_back(each.path);
            seen.push_back({isEqual, paths});
        } else if (what == "heads") seen.push_back(HeadsOf(state, path).size());
        else {
            Json lines = Json::object();
            for (const State::Line& line : LinesOf(state, rules)) {
                Json by = Json::array();
                for (const Record& each : line.versions) by.push_back(std::string(1, static_cast<char>('A' + each.by.pc - 1)));
                lines[line.path] = {kWhats[static_cast<int>(line.what)], by};
                if (!line.from.empty()) lines[line.path].push_back(line.from);
                if (!line.refused.empty()) lines[line.path].push_back(line.refused);
            }
            seen.push_back(lines);
        }
        if (!made.problem.empty()) seen.push_back({{"problem", made.problem}});
    }
    return seen;
}

Json Paths(const Json& asked) {
    Json answers = Json::array();
    PathRules rules{.project = PathFrom(asked["project"]), .isAsset = [&](const std::string& path) { return !path.ends_with(".txt"); }, .allowedKinds = asked["allowed"]};
    for (const Json& path : asked["paths"]) answers.push_back({WrongPath(path), RefusedHere(path, rules), GoesThroughLink(rules.project, path)});
    Json records = Json::array();
    for (const Json& each : asked["records"]) {
        std::string problem;
        records.push_back(ReadRecord(each, problem) ? "" : problem);
    }
    Json beside = Json::array();
    for (const Json& each : asked["beside"]) beside.push_back(PathBeside(each[0], each[1], "4f2a99"));
    Record one{.path = "ab", .id = "c"}, other{.path = "a", .id = "bc"};
    return {{"paths", answers}, {"records", records}, {"beside", beside}, {"differs", SignedBytes("p", one) != SignedBytes("p", other) && SignedBytes("p", one) != SignedBytes("q", one)}};
}

/// The paths that are assets by this .gitignore, and null when it says nothing of assets.
Json Assets(const Json& asked) {
    const AssetRules rules(asked["gitignore"].get_ref<const std::string&>());
    Json assets = Json::array();
    for (const Json& path : asked["paths"])
        if (rules.IsAsset(path.get_ref<const std::string&>())) assets.push_back(path);
    return rules.IsThere() ? assets : Json();
}

} // namespace

int main(int count, char** arguments) {
    if (count < 2) return 2;
    const Json asked = Json::parse(ReadFile(PathFrom(arguments[1])));
    const std::string deed = asked["deed"];
    const Json answer = deed == "simulate" ? Simulate(asked) : deed == "many" ? Many(asked) : deed == "harm" ? Harm(asked) : deed == "paths" ? Paths(asked) : deed == "assets" ? Assets(asked) : Tell(asked);
    std::puts(answer.dump(-1, ' ', false, Json::error_handler_t::replace).c_str());
    return 0;
}
