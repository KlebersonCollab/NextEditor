#include "agent/work.h"

#include "agent/accounts.h"
#include "agent/claude_link.h"

#include <algorithm>
#include <array>
#include <format>

namespace next {

namespace {

/// Without a sign of the model that it took one up.
constexpr int kMostInARow = 3;
/// Without an entry less in what is open, for a model that uses a tool each time and does not come nearer. After an advice it is the one above.
constexpr int kMostWithoutLess = 10;
/// In all since the person wrote, for one that adds an entry for each that it closes.
constexpr int kMostTold = 50;
/// A limit that comes back a third time is for the person.
constexpr int kMostLimits = 2;
/// A build or a suite of tests can say nothing for half an hour, so it has this many times the patience.
constexpr double kOfCommand = 6;
constexpr size_t kMostNamed = 5, kMostNeeded = 3, kLongestLine = 80, kLongestNeed = 400;

std::string Short(std::string text, size_t longest = kLongestLine) {
    std::ranges::replace_if(text, [](char letter) { return letter == '\n' || letter == '\r'; }, ' ');
    if (text.size() <= longest) return text;
    size_t end = longest;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;
    return text.substr(0, end) + "...";
}

std::string Minutes(int64_t seconds) { return seconds < 60 ? std::format("{} s", seconds) : std::format("{} min", seconds / 60); }

/// What stands still becomes no reason to rest, and each message for nothing doubles the wait.
double PatienceOf(const Work::Running& running, double still, int inARow) { return still * (1 << std::min(inARow, kMostInARow)) * (running.isInCommand ? kOfCommand : 1); }

} // namespace

bool BeginsWork(const std::string& tool) {
    constexpr std::array kOnlyLook = {"read", "grep", "glob", "search", "fetch", "list", "view", "think", "find", "askuserquestion", "status", "screenshot", "output"};
    std::string name = tool.substr(tool.rfind("__") == std::string::npos ? 0 : tool.rfind("__") + 2);
    std::ranges::transform(name, name.begin(), [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
    return !name.empty() && name != "ls" && std::ranges::none_of(kOnlyLook, [&](const char* word) { return name.contains(word); });
}

size_t Work::CountOpen() const {
    return m_reports.size() + static_cast<size_t>(std::ranges::count_if(m_list, [](const TodoStep& step) { return step.state != TodoStep::State::Done; }));
}

void Work::TakeWords(const std::string& text, bool isPerson) {
    m_words = Short(text);
    m_wasAsked = false, m_inARow = 0;
    if (isPerson) m_isStopped = false, m_wasAdvised = m_waitsForAdvice = false, m_told = m_withoutLess = m_limits = 0, m_limitUntil = m_stuckSince = 0;
    else if (m_isStopped || m_rest == Rest::Limit) return;
    m_rest = Rest::Working;
}

void Work::TakeTool(const std::string& name) {
    m_reports.clear();
    if (!BeginsWork(name)) return;
    m_hasBegun = true, m_inARow = 0, m_stuckSince = 0;
}

void Work::TakeList(const std::vector<TodoStep>& list) {
    const size_t before = CountOpen();
    m_list = list;
    if (CountOpen() < before) m_withoutLess = 0, m_stuckSince = 0;
}

void Work::TakeReport(const std::string& agent, const std::string& text) { m_reports.push_back({Short(agent), Short(text)}); }

void Work::TakeLimit(int64_t until) {
    m_rest = Rest::Limit;
    m_limitUntil = m_limits < kMostLimits ? until : 0;
}

bool Work::HasLimitEnded(int64_t time) {
    if (!m_limitUntil || time < m_limitUntil) return false;
    m_limitUntil = 0, ++m_limits, m_rest = Rest::Working;
    return true;
}

void Work::LeaveLimit() {
    m_limitUntil = 0;
    if (m_rest == Rest::Limit) m_rest = Rest::Working;
}

Work::Step Work::Next(const Facts& facts) {
    if (m_isStopped) return m_rest = Rest::Stopped, Step::Nothing;
    if (!m_hasBegun) { // a question and its answer, or work that rests already
        if (m_rest == Rest::Working) m_rest = m_stuckSince ? Rest::GaveUp : Rest::Done; // another window wrote, and it only answered
        return Step::Nothing;
    }
    if (facts.asksInText && !facts.hasFailed) return m_rest = Rest::Asks, Step::Nothing;
    const size_t open = CountOpen();
    const bool asksWithoutList = facts.isAskedWithoutList && m_list.empty() && !m_wasAsked;
    bool hasStill = false;
    for (const Running& each : facts.running) {
        if (!each.isAgent && !open && !asksWithoutList) continue; // such as a server that it left running
        if (static_cast<double>(facts.now - std::max(each.moved, m_lastTold)) < PatienceOf(each, facts.still, m_inARow)) return m_rest = Rest::Waits, Step::Nothing;
        hasStill |= each.isAgent || open;
    }
    const bool isSpent = m_withoutLess >= (m_wasAdvised ? kMostInARow : kMostWithoutLess) || m_told >= kMostTold;
    if (!facts.hasFailed && !hasStill && !open && (m_wasAsked || isSpent || !facts.isAskedWithoutList || !m_list.empty())) {
        m_hasBegun = false;
        return m_rest = Rest::Done, Step::Nothing;
    }
    if (m_inARow >= kMostInARow || isSpent) {
        m_hasBegun = false;
        return m_rest = Rest::GaveUp, Step::GiveUp;
    }
    if (facts.hasFailed && static_cast<double>(facts.now - std::max(facts.ended, m_lastTold)) < facts.still / 5 * (1 << m_inARow)) return m_rest = Rest::Waits, Step::Nothing;
    ++m_told, ++m_inARow, ++m_withoutLess;
    m_lastTold = facts.now, m_rest = Rest::Working;
    return facts.hasFailed ? Step::Repeat : Step::Ask;
}

std::string Work::Text(const Facts& facts) {
    std::string open;
    size_t named = 0, left = 0;
    m_wasAsked |= !CountOpen(); // also when a command still runs, which is named below
    const auto add = [&](const std::string& line) { named < kMostNamed ? (++named, void(open += "\n- " + line)) : void(++left); };
    for (const Report& each : m_reports) add(each.agent + " handed back: " + each.line);
    for (const Running& each : facts.running) add(std::format("{}: no sign for {}, does it wait for you?", Short(each.name), Minutes(facts.now - each.moved)));
    for (const TodoStep& each : m_list)
        if (each.state != TodoStep::State::Done) add(Short(each.text));
    if (left) open += std::format("\n- and {} more", left);
    m_reports.clear();
    if (open.empty()) return std::string(kWorkStart) + " Is something of the work left that needs nobody? Do it now. If you need the person, ask with your question tool. If all of it is done, answer only DONE.";
    return std::string(kWorkStart) + " Your turn ended with this open:" + open + "\nGo on with it now, and close in your list what is done. If you need the person, ask with your question tool.";
}

void Work::StandStill(const Facts& facts, int64_t time) {
    if (!m_stuckSince) m_stuckSince = time;
    m_needs = facts.hasFailed ? "Its last request failed" : Why(facts);
    size_t named = 0;
    for (const TodoStep& each : m_list)
        if (each.state != TodoStep::State::Done && named < kMostNeeded) m_needs += (named++ ? ", " : ": ") + Short(each.text);
    if (named && CountOpen() > named) m_needs += ", ...";
}

bool Work::TakeAdvice(const std::string& act, bool needsPerson) {
    if (!std::exchange(m_waitsForAdvice, false) || !m_stuckSince || act.empty()) return false; // it moved meanwhile, or there is no answer
    if (needsPerson) return m_needs = "Only you can do this: " + Short(act, kLongestNeed), false;
    m_hasBegun = true, m_inARow = m_withoutLess = 0;
    return true;
}

std::string Work::Why(const Facts& facts) const {
    const size_t open = CountOpen();
    if (!m_reports.empty()) return m_reports.front().agent + " handed back and nobody took it up";
    if (open) return std::format("{} open in its list", open);
    if (!facts.running.empty()) return facts.running.front().name + " stands still";
    return "nothing says that the work is done";
}

Json Work::Told() const {
    constexpr const char* kRests[] = {"", "working", "stopped by the person", "asks the person in its text", "done", "waits for what it started", "waits for the limit of its model", "stands still with work left"};
    Json told = {{"rests", m_waitsForAdvice ? "a larger model is asked what it does next" : kRests[static_cast<int>(m_rest)]}, {"open", CountOpen()}, {"told", m_told}, {"began", m_words}};
    if (IsStuck()) told["since"] = ClockText(m_stuckSince), told["needs"] = m_needs;
    return told;
}

Json Work::Saved() const {
    Json list = Json::array(), reports = Json::array();
    for (const TodoStep& each : m_list) list.push_back({{"id", each.id}, {"text", each.text}, {"state", static_cast<int>(each.state)}});
    for (const Report& each : m_reports) reports.push_back({{"agent", each.agent}, {"line", each.line}});
    return {{"words", m_words}, {"list", list}, {"reports", reports}, {"begun", m_hasBegun}, {"stopped", m_isStopped}, {"asked", m_wasAsked}, {"told", m_told}, {"inARow", m_inARow},
            {"withoutLess", m_withoutLess}, {"limitUntil", m_limitUntil}, {"limits", m_limits}, {"advised", m_wasAdvised}, {"stuckSince", m_stuckSince}, {"needs", m_needs}, {"rest", static_cast<int>(m_rest)}};
}

void Work::Restore(const Json& saved) {
    *this = {}; // a conversation whose process is gone takes its record a second time
    if (!saved.is_object()) return;
    m_words = TextOf(saved, "words");
    for (const Json& each : PartOf(saved, "list")) m_list.push_back({TextOf(each, "id"), TextOf(each, "text"), static_cast<TodoStep::State>(std::clamp(static_cast<int>(NumberOf(each, "state")), 0, 2))});
    for (const Json& each : PartOf(saved, "reports")) m_reports.push_back({TextOf(each, "agent"), TextOf(each, "line")});
    m_hasBegun = FlagOf(saved, "begun"), m_isStopped = FlagOf(saved, "stopped"), m_wasAsked = FlagOf(saved, "asked");
    m_told = static_cast<int>(NumberOf(saved, "told")), m_inARow = std::clamp(static_cast<int>(NumberOf(saved, "inARow")), 0, kMostInARow);
    m_withoutLess = static_cast<int>(NumberOf(saved, "withoutLess")), m_limits = static_cast<int>(NumberOf(saved, "limits"));
    m_limitUntil = static_cast<int64_t>(NumberOf(saved, "limitUntil"));
    m_wasAdvised = FlagOf(saved, "advised");
    m_stuckSince = static_cast<int64_t>(NumberOf(saved, "stuckSince")), m_needs = TextOf(saved, "needs");
    m_rest = static_cast<Rest>(std::clamp(static_cast<int>(NumberOf(saved, "rest")), 0, static_cast<int>(Rest::GaveUp)));
}

} // namespace next
