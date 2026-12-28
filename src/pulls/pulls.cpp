#include "pulls/pulls.h"
#include "agent/claude_link.h"
#include "app/app.h"
#include "platform/host.h"
#include "pulls/notice.h"
#include "remote/channel.h"
#include "settings/settings.h"
#include <algorithm>
#include <ctime>
#include <format>
#include <imgui.h>
#include <windows.h>

namespace next {
namespace {

namespace fs = std::filesystem;

constexpr const char* kStateFile = "state.json";
constexpr const char* kListFile = "list.json";
constexpr unsigned long kLongestTurn = 500; // milliseconds
constexpr double kLookEvery = 1;
// Seconds between two questions to the servers.
constexpr double kOften = 60;
constexpr double kSeldom = 5 * 60;
constexpr double kMostAfterFailure = 15 * 60;
/// For so long after something changed, it asks often.
constexpr double kStaysLively = 30 * 60;
/// A program that says nothing for so long is given up.
constexpr double kLongestAnswer = 2 * 60;
/// More than these at once are one notice with their number.
constexpr size_t kToldOneByOne = 3;
/// The servers tell no more than this for each repository, so one that is missing then may still be open.
constexpr size_t kMostOfRepository = 50;
/// Reviews that are remembered, the last ones.
constexpr size_t kMostReviews = 200;
/// The person stopped writing in a comment for so long.
constexpr double kWritesAfter = 0.5;
/// After the id of a review, while its comments are sent.
constexpr const char* kSends = "-sends";
constexpr const char* kLookFirst = "Look in the browser before you send again";

int64_t Clock() { return static_cast<int64_t>(std::time(nullptr)); }

std::set<std::string> SetOf(const Json& list) {
    std::set<std::string> set;
    if (list.is_array())
        for (const Json& each : list)
            if (each.is_string()) set.insert(each.get<std::string>());
    return set;
}

fs::file_time_type TimeOf(const fs::path& file) {
    std::error_code problem;
    const fs::file_time_type time = fs::last_write_time(file, problem);
    return problem ? fs::file_time_type() : time;
}

/// A review found problems, and nobody was told yet that the pull request changed after it.
bool HasProblems(const Json& review) { return TextOf(review, "state") == "problems" && !FlagOf(review, "isAnswered"); }

/// The window that asks does it at once when this number is another one.
void Want(Json& state) { state["wanted"] = static_cast<int64_t>(NumberOf(state, "wanted")) + 1; }

/// If the window in front of the screen is one of the editor.
bool IsEditorInFront() {
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process && IsEditor(process);
}

} // namespace

Pulls::Pulls() : m_notice(std::make_unique<Notice>()) {}
Pulls::~Pulls() { WriteDrafts(); }

void Pulls::Open(const fs::path& store, ForgePrograms programs) {
    m_programs = std::move(programs);
    if (!store.empty()) m_folder = store / "pulls", SweepReviews(m_folder);
    FollowFiles();
    m_told = m_newsNumber; // what came before this window opened is in the list
    m_nextAsk = 0;
}

// ─── The files ──────────────────────────────────────────────────────────────

void Pulls::TakeState(const Json& state) {
    m_state = state.is_object() ? state : Json::object();
    m_chosen.clear();
    if (const Json& list = PartOf(m_state, "repositories"); list.is_array())
        for (const Json& each : list) m_chosen.push_back(RepositoryFrom(each));
    m_seen = SetOf(PartOf(m_state, "seen"));
    m_wanted = static_cast<int64_t>(NumberOf(m_state, "wanted"));
    const std::map<std::string, PullReview> before = std::exchange(m_reviews, {});
    if (const Json& reviews = PartOf(m_state, "reviews"); reviews.is_object())
        for (const auto& [key, review] : reviews.items()) m_reviews[key] = ReviewFrom(review);
    std::erase_if(m_unwritten, [&](const std::string& key) { // another window started a new one, or removed it
        const auto now = m_reviews.find(key);
        const auto old = before.find(key);
        if (now == m_reviews.end() || old == before.end() || now->second.id != old->second.id) return true;
        now->second.draft = old->second.draft;
        return false;
    });
    std::erase_if(m_pulls, [&](const PullRequest& pull) { return !IsChosen(pull.repository); });
    std::erase_if(m_problems, [&](const auto& each) { return std::ranges::none_of(m_chosen, [&](const ForgeRepository& repository) { return repository.Key() == each.first; }); });
}

void Pulls::TakeList(const Json& list) {
    m_pulls.clear(), m_problems.clear(), m_news.clear();
    if (const Json& pulls = PartOf(list, "pulls"); pulls.is_array())
        for (const Json& each : pulls)
            if (PullRequest pull = PullFrom(each); IsChosen(pull.repository)) m_pulls.push_back(std::move(pull));
    if (const Json& problems = PartOf(list, "problems"); problems.is_object())
        for (const auto& [key, text] : problems.items())
            if (text.is_string()) m_problems[key] = text.get<std::string>();
    std::ranges::copy(SetOf(PartOf(list, "news")), std::back_inserter(m_news));
    m_newsNumber = static_cast<int64_t>(NumberOf(list, "newsNumber"));
    m_asked = static_cast<int64_t>(NumberOf(list, "asked"));
}

bool Pulls::FollowFiles() {
    if (m_folder.empty()) return false;
    if (const auto time = TimeOf(m_folder / kStateFile); time != m_stateTime)
        if (const Json state = Json::parse(ReadFile(m_folder / kStateFile), nullptr, false); state.is_object()) m_stateTime = time, TakeState(state);
    const auto time = TimeOf(m_folder / kListFile);
    if (time == m_listTime) return false;
    const Json list = Json::parse(ReadFile(m_folder / kListFile), nullptr, false);
    if (!list.is_object()) return false;
    m_listTime = time;
    TakeList(list);
    return true;
}

void Pulls::Change(const std::function<void(Json&)>& change) {
    if (m_folder.empty()) {
        Json state = m_state;
        change(state);
        return TakeState(state);
    }
    const FileTurn turn(m_folder / kStateFile, kLongestTurn);
    Json state = Json::parse(ReadFile(m_folder / kStateFile), nullptr, false);
    if (!state.is_object()) state = m_state;
    change(state);
    TakeState(state);
    WriteWhole(m_folder / kStateFile, JsonText(state));
}

// ─── What the person does ───────────────────────────────────────────────────

bool Pulls::IsChosen(const ForgeRepository& repository) const { return std::ranges::contains(m_chosen, repository); }

void Pulls::Choose(const ForgeRepository& repository, bool isChosen) {
    Change([&](Json& state) {
        Json list = Json::array();
        for (const Json& each : PartOf(state, "repositories"))
            if (!(RepositoryFrom(each) == repository)) list.push_back(each);
        if (isChosen) list.push_back(ToJson(repository));
        state["repositories"] = std::move(list);
        if (!isChosen && state.contains("looked")) {
            std::set<std::string> looked = SetOf(state["looked"]);
            looked.erase(repository.Key());
            state["looked"] = looked;
        }
        if (isChosen) Want(state);
    });
}

void Pulls::Refresh() { Change(Want); }

void Pulls::MarkSeen(const PullRequest& pull) {
    if (!IsNew(pull)) return;
    Change([key = pull.Key()](Json& state) {
        std::set<std::string> seen = SetOf(PartOf(state, "seen"));
        seen.insert(key);
        state["seen"] = seen;
    });
}

const PullRequest* Pulls::Find(std::string_view key) const {
    const auto found = std::ranges::find_if(m_pulls, [&](const PullRequest& pull) { return pull.Key() == key; });
    return found == m_pulls.end() ? nullptr : &*found;
}

size_t Pulls::NewCount() const {
    return static_cast<size_t>(std::ranges::count_if(m_pulls, [&](const PullRequest& pull) { return IsNew(pull); }));
}

std::string Pulls::TabTitle(std::string_view document) const {
    const std::string_view key = document.substr(std::min(kPullDocument.size(), document.size()));
    const PullRequest* pull = Find(key);
    return pull ? std::format("#{} {}", pull->number, pull->title) : std::string(key.substr(std::min(key.size(), key.rfind('#'))));
}

std::string Pulls::State() const {
    Json pulls = Json::array();
    for (const PullRequest& pull : m_pulls) pulls.push_back({{"key", pull.Key()}, {"title", pull.title}, {"new", IsNew(pull)}, {"checks", static_cast<int>(pull.checks)}, {"merge", pull.merge}});
    Json chosen = Json::array();
    for (const ForgeRepository& repository : m_chosen) chosen.push_back(repository.Key());
    Json reviews = Json::object();
    for (const auto& [key, review] : m_reviews) reviews[key] = ToJson(review)["state"];
    return OneLine({{"asks", m_turn != nullptr || (m_folder.empty() && !m_programs.isOff)}, {"asked", m_asked}, {"chosen", chosen}, {"list", pulls}, {"problems", m_problems}, {"told", m_told}, {"said", m_said}, {"asking", m_asking.IsWorking()}, {"rounds", m_rounds}, {"reviews", reviews}});
}

// ─── The review ─────────────────────────────────────────────────────────────

const PullReview* Pulls::ReviewOf(const std::string& key) const {
    const auto found = m_reviews.find(key);
    return found == m_reviews.end() || found->second.state == ReviewState::None ? nullptr : &found->second;
}

const std::string* Pulls::StepOf(const std::string& key) const {
    const auto work = m_works.find(key);
    return work == m_works.end() ? nullptr : &work->second->Step();
}

std::string Pulls::WhyNoReview(const App& app, const std::string& key) const {
    const PullReview* review = ReviewOf(key);
    if (m_folder.empty()) return "This editor remembers nothing, so it has no place for a review";
    if (!app.chat.HasProgram()) return "Claude Code was not found on this computer";
    if (m_works.contains(key) || (review && review->state == ReviewState::Working)) return "Another window of the editor reviews it now";
    if (review && review->isSending) return "Its comments are on their way";
    if (review && review->draft != review->problems && !review->draft.empty()) return "Send or discard your comments first: a new review writes new ones";
    return "";
}

void Pulls::ChangeReview(const std::string& key, const std::string& id, const std::function<void(PullReview&)>& change) {
    Change([&](Json& state) {
        const Json& reviews = PartOf(state, "reviews");
        PullReview review = ReviewFrom(PartOf(reviews, key.c_str()));
        if (!reviews.is_object() || !reviews.contains(key) || review.id != id) return;
        change(review);
        state["reviews"][key] = ToJson(review);
    });
}

void Pulls::StartReview(App& app, const PullRequest& pull) {
    const std::string key = pull.Key();
    if (!WhyNoReview(app, key).empty()) return;
    WriteDrafts();
    PullReview review;
    review.id = NewUuid(), review.commit = pull.commit, review.target = pull.target, review.state = ReviewState::Working, review.when = Clock();
    auto place = std::make_shared<ReviewPlace>(m_folder, review.id);
    if (!place->IsMine()) return app.Notify(LogLevel::Error, "Pull Requests", "The folder of the reviews cannot be written: " + PathText(m_folder));
    bool isMine = false;
    Change([&](Json& state) {
        Json& reviews = state["reviews"];
        if (!reviews.is_object()) reviews = Json::object();
        if (const PullReview other = ReviewFrom(PartOf(reviews, key.c_str())); other.state == ReviewState::Working || other.isSending) return; // another window was faster
        isMine = true;
        reviews[key] = ToJson(review);
        while (reviews.size() > kMostReviews) {
            auto oldest = reviews.begin();
            for (auto each = reviews.begin(); each != reviews.end(); ++each)
                if (NumberOf(*each, "when") < NumberOf(*oldest, "when")) oldest = each;
            reviews.erase(oldest);
        }
    });
    if (!isMine) return;
    const Account& account = app.chat.shared.accounts.InUse();
    const Settings& settings = GetSettings();
    ClaudeStart start;
    start.program = app.chat.shared.program, start.account = account.folder;
    start.model = settings.Text("agent.model");
    if (settings.Choice("agent.effort") > 0) start.effort = settings.Text("agent.effort");
    m_works[key] = std::make_unique<ReviewWork>(m_programs, pull, std::move(review), std::move(place), std::move(start), account.Id());
    app.Log(LogLevel::Info, "Pull Requests", std::format("Review of {} started with the account {}", key, account.name));
}

void Pulls::StopReview(const std::string& key) {
    if (const auto work = m_works.find(key); work != m_works.end()) work->second->Stop();
}

void Pulls::EditDraft(const std::string& key, std::vector<ReviewProblem> draft) {
    const auto review = m_reviews.find(key);
    if (review == m_reviews.end() || review->second.isSending) return;
    review->second.draft = std::move(draft);
    m_unwritten.insert(key);
    m_writeAt = ImGui::GetTime() + kWritesAfter;
}

void Pulls::WriteDrafts() {
    for (const std::string& key : std::set(m_unwritten)) {
        const auto review = m_reviews.find(key);
        if (review == m_reviews.end()) continue;
        const std::vector<ReviewProblem> draft = review->second.draft;
        ChangeReview(key, std::string(review->second.id), [&](PullReview& written) { written.draft = draft; });
    }
    m_unwritten.clear();
}

void Pulls::SendDraft(const PullRequest& pull) {
    const std::string key = pull.Key();
    WriteDrafts();
    const PullReview* found = ReviewOf(key);
    if (!found || found->isSending || found->draft.empty() || IsSending()) return;
    const std::string id = found->id;
    auto place = std::make_unique<ReviewPlace>(m_folder, id + kSends); // the folder of the review may still be on its way out
    PullContent content;
    std::vector<PullComment> comments;
    // Written before the first one leaves, so that a window that ends in the middle never sends one twice.
    if (place->IsMine())
        ChangeReview(key, id, [&](PullReview& review) {
            if (review.isSending || review.draft.empty()) return;
            review.isSending = true, review.sendProblem.clear();
            content.pull = pull, content.pull.commit = review.commit, content.base = review.base, content.start = review.start;
            for (const ReviewProblem& each : review.draft) {
                const std::string text = each.isInDiff || !each.line ? each.text : std::format("(line {}) {}", each.line, each.text);
                comments.push_back({each.file, each.from, each.isInDiff ? each.line : 0, each.before, text});
            }
        });
    if (comments.empty()) return;
    m_sendingKey = key, m_sendingPlace = std::move(place), m_sendingUntil = 0;
    m_sending.Start([programs = m_programs, content, comments] { return SendComments(programs, content, comments); });
}

void Pulls::EndLostReviews() {
    std::vector<std::pair<std::string, std::string>> lost;
    for (const auto& [key, review] : m_reviews)
        if ((review.state == ReviewState::Working && !m_works.contains(key)) || (review.isSending && m_sendingKey != key)) lost.emplace_back(key, review.id);
    for (const auto& [key, id] : lost) {
        if (const FileTurn turn(m_folder / PathFrom((id.empty() ? "none" : id) + (m_reviews[key].isSending ? kSends : "")), 0); !turn.IsMine()) continue; // its window is open
        ChangeReview(key, id, [](PullReview& review) {
            if (review.state == ReviewState::Working) review.state = ReviewState::Stopped, review.why = "The window that had it was closed. Start it again";
            if (review.isSending) review.isSending = false, review.sendProblem = std::format("The window was closed while they were sent, and some may be there already. {}", kLookFirst);
        });
    }
}

void Pulls::UpdateReviews(App& app, double now) {
    std::vector<std::string> done;
    for (const auto& [key, work] : m_works)
        if (work->Update(app, now)) done.push_back(key);
    for (const std::string& key : done) {
        const std::unique_ptr<ReviewWork> work = std::move(m_works[key]);
        const PullReview& result = work->Result();
        ChangeReview(key, result.id, [&](PullReview& review) { review = result; });
        m_works.erase(key);
        const char* const state = result.state == ReviewState::Clean ? "Reviewed, clean" : result.state == ReviewState::Problems ? "Problems found" : result.state == ReviewState::Stopped ? "Review stopped" : "Review failed";
        app.Log(LogLevel::Info, "Pull Requests", std::format("{}: {}", state, key)); // and not why, which can have words of somebody else
        const Document* front = app.ActiveDocument();
        const bool isSeen = app.host.IsFocused() && front && front->file == std::string(kPullDocument) + key;
        if (!isSeen) Say(app, state, {std::format("{}: {}\n{}#{}", state, work->Pull().title, work->Pull().repository.path, work->Pull().number)}, key, true);
        Refresh(); // a commit that came meanwhile makes it old
    }
    if (m_sending.IsWorking() && !m_sendingUntil) m_sendingUntil = now + kLongestAnswer;
    std::optional<SentComments> sent = m_sending.Take();
    if (!sent && m_sending.IsWorking() && now > m_sendingUntil) m_sending.Drop(), sent = {0, "The server took too long.", true};
    if (sent) {
        const PullReview* review = ReviewOf(m_sendingKey);
        ChangeReview(m_sendingKey, review ? std::string(review->id) : "", [&](PullReview& written) {
            written.isSending = false, written.sent += static_cast<int>(sent->count);
            written.sendProblem = sent->problem.empty() ? "" : sent->isUnsure ? std::format("{} The comment may be there already. {}", sent->problem, kLookFirst) : sent->problem;
            written.draft.erase(written.draft.begin(), written.draft.begin() + static_cast<std::ptrdiff_t>(std::min(sent->count, written.draft.size())));
        });
        app.Log(sent->problem.empty() ? LogLevel::Info : LogLevel::Warning, "Pull Requests", std::format("{} comments sent to {}", sent->count, m_sendingKey));
        m_sendingKey.clear(), m_sendingPlace.reset();
    }
    if (m_sending.IsWorking()) app.host.Wake();
    if (!m_unwritten.empty() && now > m_writeAt) WriteDrafts();
}

// ─── The servers ────────────────────────────────────────────────────────────

void Pulls::TakeNews(App& app, ForgeNews news, double now) {
    // What a repository had stays on the screen while its server does not answer.
    for (const PullRequest& pull : m_pulls)
        if (news.problems.contains(pull.repository.Key())) news.pulls.push_back(pull);
    std::erase_if(news.pulls, [&](const PullRequest& pull) { return !IsChosen(pull.repository); });

    std::vector<std::string> fresh;
    Change([&](Json& state) {
        std::set<std::string> looked = SetOf(PartOf(state, "looked")), told = SetOf(PartOf(state, "told")), seen = SetOf(PartOf(state, "seen"));
        for (const ForgeRepository& repository : news.repositories) {
            if (!IsChosen(repository) || news.problems.contains(repository.Key())) continue;
            std::set<std::string> open;
            for (const PullRequest& pull : news.pulls)
                if (pull.repository == repository) open.insert(pull.Key());
            const auto isGone = [&](const std::string& key) { return key.starts_with(repository.Key() + "#") && !open.contains(key); };
            if (open.size() < kMostOfRepository) std::erase_if(told, isGone), std::erase_if(seen, isGone);
            const bool isKnown = !looked.insert(repository.Key()).second;
            for (const std::string& key : open)
                if (told.insert(key).second && isKnown) fresh.push_back(key);
        }
        // What was reviewed with problems is told again when somebody sent more, and once.
        if (state.contains("reviews") && state["reviews"].is_object())
            for (const PullRequest& pull : news.pulls)
                if (const auto review = state["reviews"].find(pull.Key()); review != state["reviews"].end() && HasProblems(*review) && TextOf(*review, "commit") != pull.commit) {
                    (*review)["isAnswered"] = true;
                    if (!std::ranges::contains(fresh, pull.Key())) fresh.push_back(pull.Key());
                }
        state["looked"] = looked, state["told"] = told, state["seen"] = seen;
    });

    const auto shape = [](const std::vector<PullRequest>& pulls) {
        Json list = Json::array();
        for (const PullRequest& pull : pulls) list.push_back(ToJson(pull));
        return list;
    };
    const Json pulls = shape(news.pulls);
    if (pulls != shape(m_pulls)) m_lastChange = now;
    const bool isFailure = !m_chosen.empty() && news.problems.size() >= m_chosen.size();
    m_wait = isFailure ? std::clamp(m_wait * 2, kOften, kMostAfterFailure) : now - m_lastChange < kStaysLively ? kOften : kSeldom;
    m_nextAsk = now + std::max(m_wait, static_cast<double>(news.restsUntil - Clock()));
    if (news.repositories != m_chosen) m_nextAsk = now; // the person chose others meanwhile
    if (m_problems.empty() && !news.problems.empty()) app.Log(LogLevel::Warning, "Pull Requests", std::format("{} of {} repositories could not be read. The list says why", news.problems.size(), m_chosen.size()));

    const Json list = {{"asked", Clock()}, {"pulls", pulls}, {"problems", news.problems}, {"news", fresh.empty() ? m_news : fresh}, {"newsNumber", m_newsNumber + !fresh.empty()}};
    TakeList(list);
    if (!m_folder.empty()) WriteWhole(m_folder / kListFile, JsonText(list)), m_listTime = TimeOf(m_folder / kListFile);
}

void Pulls::Tell(App& app, const std::vector<std::string>& keys) {
    std::vector<std::string> texts;
    for (const std::string& key : keys)
        if (const PullRequest* pull = Find(key)) {
            const bool isAnswer = FlagOf(PartOf(PartOf(m_state, "reviews"), key.c_str()), "isAnswered");
            texts.push_back(std::format("{}{}\n{}#{} by {}", isAnswer ? "New commit: " : "", pull->title, pull->repository.path, pull->number, pull->author));
        }
    if (texts.empty()) return;
    const size_t count = texts.size();
    if (count > kToldOneByOne) texts = {std::format("{} pull requests wait for you", count)};
    Say(app, count == 1 ? "A pull request waits for you" : std::format("{} pull requests wait for you", count), texts, keys.size() == 1 ? keys.front() : "", m_turn || m_folder.empty());
    app.Log(LogLevel::Info, "Pull Requests", std::format("{} new", keys.size()));
}

void Pulls::Say(App& app, const std::string& title, const std::vector<std::string>& texts, const std::string& key, bool isBySystem) {
    m_said = texts;
    if (app.host.IsFocused()) { // not in the log, which never has a text of somebody else
        for (const std::string& text : texts) app.toasts.push_back({LogLevel::Info, text, static_cast<float>(GetSettings().Number("messages.seconds"))});
    } else if (isBySystem && !IsEditorInFront()) {
        m_noticed = key;
        m_notice->Show(title, texts.size() == 1 ? texts.front() : texts.front() + "\n\u2026");
    }
}

void Pulls::Update(App& app, double now) {
    if (m_programs.isOff) return;
    if (now >= m_nextLook) {
        m_nextLook = now + kLookEvery;
        FollowFiles();
        EndLostReviews();
        if (!m_turn && !m_folder.empty() && !m_chosen.empty())
            if (auto turn = std::make_unique<FileTurn>(m_folder / "asks", 0); turn->IsMine()) m_turn = std::move(turn);
    }
    if (std::optional<ForgeNews> news = m_asking.Take()) {
        TakeNews(app, std::move(*news), now);
    } else if (m_asking.IsWorking() && now > m_giveUp) {
        m_asking.Drop();
        ForgeNews none;
        none.repositories = m_chosen;
        for (const ForgeRepository& repository : m_chosen) none.problems[repository.Key()] = "The server took too long";
        TakeNews(app, std::move(none), now);
    }
    if ((m_turn || m_folder.empty()) && !m_chosen.empty() && !m_asking.IsWorking() && (now >= m_nextAsk || m_wanted != m_askedFor)) {
        m_giveUp = now + kLongestAnswer;
        m_askedFor = m_wanted;
        ++m_rounds;
        m_asking.Start([programs = m_programs, chosen = m_chosen] { return ReadPulls(programs, chosen); });
    }
    UpdateReviews(app, now);
    if (m_told != m_newsNumber) m_told = m_newsNumber, Tell(app, m_news);
    if (m_notice->WasPressed()) {
        if (void* window = ImGui::GetMainViewport()->PlatformHandleRaw) {
            if (IsIconic(static_cast<HWND>(window))) ShowWindow(static_cast<HWND>(window), SW_RESTORE);
            SetForegroundWindow(static_cast<HWND>(window));
        }
        app.ShowSide(SideView::Pulls);
        if (Find(m_noticed)) app.OpenDocument(std::string(kPullDocument) + m_noticed);
    }
}

} // namespace next
