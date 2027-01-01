#include "nexthost/team/meeting.h"
#include "nexthost/windows.h"
#include "platform/files.h"
#include <algorithm>
#include <charconv>

namespace next::team {
namespace {

constexpr size_t kMostInBatch = 500, kMostWaiting = 3000, kInPage = 500;
constexpr int kMostOpen = 16, kMostFromOne = 64;
constexpr double kBetweenTries = 5, kBetweenSaves = 1, kListStays = 60;
/// How long one pass may hold the thread of the host, which also answers the page.
constexpr double kLongestPass = 0.02;

uint32_t Random() {
    std::string letters;
    uint32_t number = 0;
    if (AddRandomHex(4, letters)) std::from_chars(letters.data(), letters.data() + letters.size(), number, 16);
    return number;
}

const char* NameOf(State::What what) {
    switch (what) {
    case State::What::kSame: return "same";
    case State::What::kBehind: return "behind";
    case State::What::kBoth: return "both";
    case State::What::kNotHere: return "not-here";
    case State::What::kDeleted: return "deleted";
    case State::What::kRenamed: return "renamed";
    default: return "only-here";
    }
}

template<typename Each> void Append(std::vector<Each>& to, std::vector<Each> more) {
    if (to.empty()) to = std::move(more);
    else std::ranges::move(more, std::back_inserter(to));
}

} // namespace

Meeting::Meeting(Link& link, const Store& store, const Members& members)
    : m_link(link), m_store(store), m_members(members), m_projects({.personOf =
                                                                        [this](uint32_t pc) {
                                                                            const auto person = m_members.WithNumber(pc).first;
                                                                            return person ? person->id : std::string();
                                                                        },
                                                            .sign = [](const std::string&) { return std::string(State::kSignedLater); },
                                                            .isSigned = [this](uint32_t, const std::string& bytes, const std::string& sign) { return m_good.contains(bytes + sign); },
                                                            .random = Random}) {}

// ─── The start and the end ──────────────────────────────────────────────────

void Meeting::TryOpen(const std::string& me) {
    const Members::Person* const person = m_members.Me();
    if (!person || !m_store.IsSettled() || SteadySeconds() < m_triesAgainAt) return;
    const auto pc = std::ranges::find(person->pcs, me, &Members::Pc::id);
    if (pc == person->pcs.end() || !pc->number) return;
    m_problem = m_projects.Open(m_store.Place() / "projects", pc->number);
    if (!m_problem.empty()) return void(m_triesAgainAt = SteadySeconds() + kBetweenTries);
    m_isOpen = true, m_me = me;
    for (const auto& [id, project] : m_projects.All()) {
        Queue& queue = m_queues[id];
        queue.unsign = project->state.Unsigned(), queue.isDirty = !queue.unsign.empty();
    }
    FindRemoved();
    for (const auto& [other, peer] : m_peers)
        if (peer.isOn) Meet(other);
}

void Meeting::Update(HostBase& host, const std::string& me) {
    if (m_link.Now() != Link::State::On) return;
    if (!m_isOpen) TryOpen(me);
    if (!m_isOpen) return;
    const double until = SteadySeconds() + kLongestPass;
    bool hasMore = false;
    for (auto& [id, queue] : m_queues) {
        SaveAndTell(id, queue);
        hasMore |= Work(id, queue, until);
        SaveAndTell(id, queue);
    }
    if (hasMore) host.Wake();
    if (m_list.number && SteadySeconds() - m_list.usedAt > kListStays) m_list = {};
}

void Meeting::Close() {
    for (const auto& [id, queue] : m_queues)
        if (queue.isDirty && queue.unsign.empty() && queue.asked.empty()) m_projects.Save(id);
    m_projects.Close();
    m_queues.clear(), m_peers.clear(), m_removed.clear(), m_problem.clear(), m_list = {};
    m_isOpen = false, m_triesAgainAt = 0;
}

void Meeting::HasFallen() {
    for (auto& [pc, peer] : m_peers) peer = {};
    for (auto& [id, queue] : m_queues) {
        std::erase_if(queue.steps, [](const Step& step) { return !step.from.empty(); });
        queue.batch = 0, queue.checks.clear();
        Append(queue.unsign, std::exchange(queue.asked, {}));
    }
}

void Meeting::ListChanged() {
    std::erase_if(m_peers, [&](const auto& each) { return !m_members.PersonOf(each.first); });
    if (!m_isOpen) return;
    m_projects.LookAtRights();
    FindRemoved();
    // Each of the two begins: what came from a PC that was not in the list of one yet was refused there
    for (const auto& [pc, peer] : m_peers)
        if (peer.isOn) Meet(pc);
}

void Meeting::FindRemoved() {
    std::map<std::string, std::pair<uint32_t, std::string>> pcs; // the number and the person
    std::string owner;
    m_removed.clear();
    for (const Json& change : m_store.Changes()) {
        const std::string what = change.value("change", ""), key = change.value("key", ""), person = change.value("person", ""), by = change.value("by", "");
        const auto takeOut = [&](const auto& isOut) {
            for (const auto& [pc, known] : pcs)
                if (by == m_me && isOut(pc, known.second)) m_removed.push_back(known.first);
            std::erase_if(pcs, [&](const auto& each) { return isOut(each.first, each.second.second); });
        };
        if (what == "make" || what == "add") pcs[key] = {change.value("number", 0u), person};
        if (what == "make") owner = person;
        if (what == "remove") takeOut([&](const std::string& pc, const std::string&) { return pc == key; });
        if (what == "takes-over") {
            takeOut([&](const std::string&, const std::string& of) { return of == owner; });
            if (const auto known = pcs.find(by); known != pcs.end()) owner = known->second.second;
        }
    }
}

// ─── The queue of a project ─────────────────────────────────────────────────

bool Meeting::Work(const std::string& id, Queue& queue, double until) {
    while (!queue.batch) {
        for (const uint32_t pc : m_removed) {
            if (!queue.signedAgain.insert(pc).second) continue;
            Append(queue.unsign, m_projects.SignAgain(id, {pc}));
            queue.isDirty |= !queue.unsign.empty();
        }
        // Many changes of here are signed at once, and a message waits until all are
        const bool takesMore = !queue.steps.empty() && queue.steps.front().from.empty() && queue.unsign.size() < kMostInBatch;
        if (!queue.unsign.empty() && !takesMore) return AskSigns(id, queue), false;
        if (queue.steps.empty()) return false;
        if (SteadySeconds() > until) return true;
        TakeStep(id, queue);
    }
    return false;
}

void Meeting::TakeStep(const std::string& id, Queue& queue) {
    Step& step = queue.steps.front();
    if (!step.from.empty() && step.message.contains("records") && MayHear(id, step.from)) {
        AskCheck(id, queue, step.message["records"]);
        if (queue.batch) return;
    }
    const Step taken = std::move(step);
    queue.steps.pop_front();
    if (!taken.from.empty()) return TakeMessage(id, queue, taken);
    State& state = m_projects.Find(id)->state;
    const Change& change = taken.change;
    State::Made made = change.id.empty() ? state.Deleted(change.path, change.time) : state.Changed(change.path, change.id, change.size, change.time);
    queue.isDirty = true;
    if (made.record) queue.unsign.push_back(std::move(*made.record));
    if (!made.problem.empty()) queue.problem = change.path + ": " + made.problem;
}

void Meeting::TakeMessage(const std::string& id, Queue& queue, const Step& step) {
    if (const auto peer = m_peers.find(step.from); peer != m_peers.end()) peer->second.in = std::max(0, peer->second.in - 1);
    if (MayHear(id, step.from)) {
        State::Received received = m_projects.Find(id)->state.Receive(step.message);
        queue.isDirty |= !received.news.empty() || !received.made.empty();
        queue.refused += received.refused.size();
        if (!received.refused.empty()) queue.why = received.refused.front();
        Append(queue.unsign, std::move(received.made));
        TellLater(queue, std::move(received.news), step.from);
        Word word{.to = step.from, .butNot = {}, .connection = step.connection, .records = {}, .messages = {}};
        for (Json& answer : received.answers) {
            if (answer.contains("records")) word.messages.push_back(std::move(answer));
            else Say(id, step.from, answer);
        }
        if (!word.messages.empty()) queue.words.push_back(std::move(word));
    }
    SayTaken(step.from, step.connection);
}

void Meeting::AskSigns(const std::string& id, Queue& queue) {
    const auto end = queue.unsign.begin() + static_cast<std::ptrdiff_t>(std::min(kMostInBatch, queue.unsign.size()));
    queue.asked.assign(std::make_move_iterator(queue.unsign.begin()), std::make_move_iterator(end));
    queue.unsign.erase(queue.unsign.begin(), end);
    queue.batch = ++m_lastBatch;
    Json records = Json::array();
    for (const Record& record : queue.asked) records.push_back(HexOf(SignedBytes(id, record)));
    m_link.Say({{"do", "sign-records"}, {"batch", queue.batch}, {"records", std::move(records)}});
}

void Meeting::AskCheck(const std::string& id, Queue& queue, const Json& records) {
    if (!records.is_array()) return;
    Json asks = Json::array();
    for (const Json& each : records) {
        std::string problem;
        const std::optional<Record> record = ReadRecord(each, problem);
        const Members::Pc* const pc = record ? m_members.WithNumber(record->by.pc).second : nullptr;
        if (!pc) continue;
        const std::string bytes = SignedBytes(id, *record);
        asks.push_back({{"key", pc->id}, {"bytes", HexOf(bytes)}, {"sign", record->sign}});
        queue.checks.push_back(bytes + record->sign);
    }
    if (asks.empty()) return;
    queue.batch = ++m_lastBatch;
    m_link.Say({{"do", "check-records"}, {"batch", queue.batch}, {"records", std::move(asks)}});
}

void Meeting::TakeBatch(const Json& line) {
    const auto found = std::ranges::find_if(m_queues, [batch = line.at("batch").get<uint64_t>()](const auto& each) { return each.second.batch == batch; });
    if (found == m_queues.end()) return; // the project is not shared any more
    auto& [id, queue] = *found;
    queue.batch = 0;
    if (line.at("is") == "signed-records") {
        State& state = m_projects.Find(id)->state;
        std::vector<Record> signedNow;
        size_t i = 0;
        for (Record& record : std::exchange(queue.asked, {})) {
            record.sign = line.at("signs").at(i++);
            if (state.SetSign(record)) signedNow.push_back(std::move(record));
        }
        return TellLater(queue, std::move(signedNow), "");
    }
    std::vector<std::string> checks = std::exchange(queue.checks, {});
    for (size_t i = 0; i < checks.size(); ++i)
        if (line.at("good").at(i).get<bool>()) m_good.insert(std::move(checks[i]));
    const Step step = std::move(queue.steps.front());
    queue.steps.pop_front();
    TakeMessage(id, queue, step);
    m_good.clear();
}

void Meeting::TellLater(Queue& queue, std::vector<Record> records, const std::string& butNot) {
    // Who is not connected now hears it at the next meeting
    if (records.empty() || std::ranges::none_of(m_peers, [&](const auto& each) { return each.second.isOn && each.first != butNot; })) return;
    if (queue.words.empty() || !queue.words.back().to.empty() || queue.words.back().butNot != butNot) queue.words.push_back({.to = {}, .butNot = butNot, .connection = 0, .records = {}, .messages = {}});
    Append(queue.words.back().records, std::move(records));
}

void Meeting::SaveAndTell(const std::string& id, Queue& queue) {
    if (!queue.unsign.empty() || !queue.asked.empty()) return;
    if (queue.isDirty) {
        const double now = SteadySeconds();
        if (queue.savedAt && now - queue.savedAt < std::max(kBetweenSaves, 10 * queue.saveTook)) return;
        queue.problem = m_projects.Save(id);
        queue.savedAt = SteadySeconds(), queue.saveTook = queue.savedAt - now;
        if (!queue.problem.empty()) return; // nobody hears what is not on the disk
        queue.isDirty = false;
    }
    for (const Word& word : std::exchange(queue.words, {})) {
        if (!word.to.empty()) {
            const auto peer = m_peers.find(word.to);
            if (peer == m_peers.end() || peer->second.connection != word.connection) continue;
            for (const Json& message : word.messages) Say(id, word.to, message);
            continue;
        }
        const std::vector<Json> messages = State::Tell(word.records);
        for (const auto& [pc, peer] : m_peers)
            if (pc != word.butNot)
                for (const Json& message : messages) Say(id, pc, message);
    }
}

// ─── The other PCs ──────────────────────────────────────────────────────────

bool Meeting::MayHear(const std::string& id, const std::string& pc) const {
    const Members::Person* const person = m_members.PersonOf(pc);
    return person && m_projects.RightOf(id, person->id) != Right::kNone;
}

void Meeting::Meet(const std::string& pc) {
    for (const auto& [id, project] : m_projects.All()) Say(id, pc, project->state.Digests());
}

void Meeting::SetOn(const std::string& pc) {
    m_peers[pc] = {.connection = ++m_lastConnection, .isOn = true, .meetsAgain = false, .out = {}, .open = 0, .in = 0};
    if (m_isOpen && m_me < pc) Meet(pc); // one of the two begins
}

void Meeting::SetOff(const std::string& pc) { m_peers.erase(pc); }

void Meeting::Say(const std::string& id, const std::string& pc, const Json& message) {
    const auto found = m_peers.find(pc);
    if (found == m_peers.end() || !found->second.isOn || found->second.meetsAgain || !MayHear(id, pc)) return;
    Peer& peer = found->second;
    Json line = message;
    line["say"] = "state", line["project"] = id;
    peer.out.push_back(Json{{"do", "send"}, {"to", pc}, {"line", std::move(line)}}.dump());
    if (peer.out.size() > kMostWaiting) peer.out.clear(), peer.meetsAgain = true; // it has all when it took what is on its way
    Pump(pc, peer);
}

void Meeting::Pump(const std::string& pc, Peer& peer) {
    for (; peer.open < kMostOpen && !peer.out.empty(); ++peer.open) {
        m_link.SayText(std::move(peer.out.front()));
        peer.out.pop_front();
    }
    if (peer.open || !peer.meetsAgain) return;
    peer.meetsAgain = false;
    Meet(pc);
}

void Meeting::SayTaken(const std::string& pc, int connection) {
    const auto peer = m_peers.find(pc);
    if (peer != m_peers.end() && peer->second.isOn && peer->second.connection == connection) m_link.Say({{"do", "send"}, {"to", pc}, {"line", {{"say", "taken"}}}});
}

void Meeting::TakeWord(const std::string& pc, const Json& word) {
    const auto found = m_peers.find(pc);
    if (found == m_peers.end() || !found->second.isOn) return;
    Peer& peer = found->second;
    if (word.at("say") == "taken") {
        peer.open = std::max(0, peer.open - 1);
        return Pump(pc, peer);
    }
    const Json project = word.value("project", Json());
    const auto queue = project.is_string() ? m_queues.find(project.get<std::string>()) : m_queues.end();
    if (queue == m_queues.end()) return SayTaken(pc, peer.connection); // it is not shared here
    if (peer.in >= kMostFromOne) return; // who waits for "taken" never has so many
    ++peer.in;
    queue->second.steps.push_back({.from = pc, .connection = peer.connection, .message = word, .change = {}});
}

// ─── What the page asks ─────────────────────────────────────────────────────

std::string Meeting::Share(const Shared& shared, const std::filesystem::path& folder) {
    if (!m_isOpen) return m_problem.empty() ? "The network is not ready yet. Try again in a moment" : m_problem;
    const bool isNew = !Has(shared.id);
    if (std::string problem = m_projects.Share(shared); !problem.empty()) return problem;
    const std::filesystem::path before = m_projects.Find(shared.id)->folder;
    if (std::string problem = m_projects.SetFolder(shared.id, folder); !problem.empty()) {
        if (isNew) m_projects.Remove(shared.id);
        return problem;
    }
    Queue& queue = m_queues[shared.id];
    if (m_projects.Find(shared.id)->folder != before) std::erase_if(queue.steps, [](const Step& step) { return step.from.empty(); }); // they are of the other folder
    for (const auto& [pc, peer] : m_peers) Say(shared.id, pc, m_projects.Find(shared.id)->state.Digests());
    return "";
}

std::string Meeting::Unshare(const std::string& id) {
    if (std::string problem = m_projects.Remove(id); !problem.empty()) return problem;
    const auto queue = m_queues.find(id);
    if (queue == m_queues.end()) return "";
    for (const Step& step : queue->second.steps) {
        if (step.from.empty()) continue;
        if (const auto peer = m_peers.find(step.from); peer != m_peers.end()) --peer->second.in;
        SayTaken(step.from, step.connection);
    }
    m_queues.erase(queue);
    if (m_list.project == id) m_list = {};
    return "";
}

void Meeting::Changed(const std::string& id, std::vector<Change> changes) {
    Queue& queue = m_queues.at(id);
    for (Change& change : changes) queue.steps.push_back({.from = {}, .connection = 0, .message = {}, .change = std::move(change)});
}

Json Meeting::List() const {
    Json projects = Json::array();
    for (const auto& [id, project] : m_projects.All()) {
        const Queue& queue = m_queues.at(id);
        const bool isBusy = queue.batch || queue.isDirty || !queue.steps.empty() || !queue.unsign.empty() || !queue.words.empty();
        projects.push_back({{"id", id}, {"name", project->shared.name}, {"git", project->shared.git}, {"folder", PathText(project->folder)}, {"assets", project->state.Count()}, {"isBusy", isBusy}, {"refused", queue.refused}, {"why", queue.why}, {"problem", queue.problem}});
    }
    return {{"projects", std::move(projects)}, {"problem", m_problem}};
}

Json Meeting::Assets(const std::string& id, long long list, size_t from) {
    if (!list) {
        const Projects::Project& project = *m_projects.Find(id);
        m_list = {.number = ++m_lastList, .project = id, .lines = project.state.Lines(project.Rules([](const std::string&) { return true; })), .usedAt = 0};
    } else if (list != m_list.number || m_list.project != id) {
        return nullptr;
    }
    m_list.usedAt = SteadySeconds();
    Json assets = Json::array();
    const size_t count = m_list.lines.size(), end = std::min(count, from + kInPage);
    for (size_t i = from; i < end; ++i) {
        const State::Line& line = m_list.lines[i];
        Json versions = Json::array();
        for (const Record& record : line.versions) {
            const auto [person, pc] = m_members.WithNumber(record.by.pc);
            versions.push_back({{"id", record.id}, {"size", record.size}, {"time", record.time}, {"by", person ? person->name : ""}, {"pc", pc ? pc->name : ""}});
        }
        assets.push_back({{"path", line.path}, {"what", NameOf(line.what)}, {"versions", std::move(versions)}, {"here", line.here}, {"from", line.from}, {"refused", line.refused}});
    }
    return {{"list", m_list.number}, {"count", count}, {"assets", std::move(assets)}};
}

} // namespace next::team
