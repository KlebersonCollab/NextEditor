#include "agent/plan_usage.h"
#include "agent/provider_login.h"
#include "platform/process.h"
#include "platform/web_send.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <thread>

namespace next {
namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

/// The server of Kimi is there after about four seconds, and Grok answers in one.
constexpr std::chrono::seconds kLongestStart{30};
constexpr std::chrono::milliseconds kLookEvery{20};
constexpr double kLongestAnswer = 15;
constexpr size_t kLargestAnswer = 1 << 20;
constexpr int64_t kPauseOfKimi = 300, kPauseOfGrok = 60;
constexpr double kNearlyFull = 0.9;

double UsedNow(const AccountLimit& limit) { return limit.returns && limit.returns <= Now() ? 0 : std::clamp(limit.used, 0.0, 1.0); }

std::string ShortName(const std::string& kind) {
    if (kind == "five_hour") return "5 h";
    if (kind == "seven_day") return "week";
    if (kind == "month") return "month";
    if (kind == "month_code") return "month, coding";
    return kind;
}

std::optional<double> NumberIn(const Json& json, const char* name) {
    const auto found = json.is_object() ? json.find(name) : json.end();
    return found != json.end() && found->is_number() ? std::optional(found->get<double>()) : std::nullopt;
}

/// The seconds in "resets in 6d 18h 8m", 0 when it has none.
int64_t SecondsIn(const std::string& hint) {
    int64_t all = 0, number = 0;
    for (const char c : hint) {
        if (c >= '0' && c <= '9') {
            number = std::min<int64_t>(number * 10 + (c - '0'), 100000);
            continue;
        }
        all += number * (c == 'd' ? 86400 : c == 'h' ? 3600 : c == 'm' ? 60 : c == 's' ? 1 : 0);
        number = 0;
    }
    return all;
}

/// A limit as version 0.29 of Kimi tells it, with the words of its own page.
void AddTold(std::vector<AccountLimit>& limits, const Json& told) {
    const std::optional<double> used = NumberIn(told, "used"), most = NumberIn(told, "limit");
    if (!used || !most || *most <= 0) return;
    const std::string label = TextOf(told, "label");
    const int64_t left = SecondsIn(TextOf(told, "reset_hint"));
    limits.push_back({label == "5h limit" ? "five_hour" : label == "Weekly limit" ? "seven_day" : label.empty() ? "Plan" : label, *used / *most, left ? Now() + left : 0});
}

std::vector<AccountLimit> LimitsOfKimi(const Json& answer) {
    std::vector<AccountLimit> limits;
    const Json data = PartOf(answer, "data");
    if (TextOf(data, "kind") != "ok") return limits;
    if (const Json list = PartOf(data, "limits"); list.is_array())
        for (const Json& each : list) AddTold(limits, each);
    AddTold(limits, PartOf(data, "summary"));
    const Json usages = PartOf(PartOf(data, "quota"), "usages"); // from version 2 on
    constexpr std::pair<const char*, const char*> kNames[] = {{"limit5h", "five_hour"}, {"limit7d", "seven_day"}, {"monthTotal", "month"}, {"monthCode", "month_code"}};
    for (const auto& [name, kind] : kNames)
        if (const Json each = PartOf(usages, name); const std::optional<double> used = NumberIn(each, "usedRatio")) limits.push_back({kind, *used, TimeOf(TextOf(each, "resetAt"))});
    return limits;
}

std::vector<AccountLimit> LimitsOfGrok(const Json& result) {
    const Json config = PartOf(result, "config"), period = PartOf(config, "currentPeriod");
    const std::optional<double> percent = NumberIn(config, "creditUsagePercent");
    if (!percent) return {};
    const std::string type = TextOf(period, "type");
    return {{type.ends_with("_WEEKLY") ? "seven_day" : type.ends_with("_MONTHLY") ? "month" : "Plan", *percent / 100, TimeOf(TextOf(period, "end"))}};
}

/// Hears the lines of a program until one is what is looked for. False when it ends or takes too long.
bool HearUntil(ChildProcess& process, const std::function<bool(const std::string&)>& isIt) {
    const auto giveUp = Clock::now() + kLongestStart;
    for (bool isRunning = true; isRunning && Clock::now() < giveUp;) {
        isRunning = process.IsRunning(); // before the reading, so that the last words are read too
        for (std::vector<std::string> lines = process.ReadLines(); !lines.empty(); lines = process.ReadLines())
            for (const std::string& line : lines)
                if (isIt(line)) return true;
        std::this_thread::sleep_for(kLookEvery);
    }
    return false;
}

/// One of the ports that Windows leaves to anybody. Kimi takes the next one when it is in use, and says which.
int PortToTry() {
    std::random_device chance;
    return std::uniform_int_distribution(50000, 64000)(chance);
}

/// What follows `before` in a line, as far as it is made of letters, digits and "-_.".
std::string WordAfter(const std::string& line, std::string_view before) {
    size_t from = line.find(before);
    if (from == std::string::npos) return {};
    from = line.find_first_not_of(' ', from + before.size());
    if (from == std::string::npos) return {};
    const auto isPart = [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_' || c == '.'; };
    return {line.begin() + static_cast<std::ptrdiff_t>(from), std::find_if_not(line.begin() + static_cast<std::ptrdiff_t>(from), line.end(), isPart)};
}

/// Asks the server that Kimi has for its own page. It says its address and the word that opens it, which stays in this function.
Json AskKimi(ChildProcess& process) {
    std::string port;
    std::shared_ptr<const SecretText> token;
    const bool isThere = HearUntil(process, [&](const std::string& line) {
        if (const std::string found = WordAfter(line, "http://127.0.0.1:"); !found.empty()) port = found;
        if (const std::string found = WordAfter(line, "Token:"); !found.empty()) token = std::make_shared<const SecretText>(found);
        return !port.empty() && token;
    });
    if (!isThere) return {};
    const std::string server = "http://127.0.0.1:" + port + "/";
    WebRequest request;
    request.address = server + "api/v1/oauth/usage";
    request.headers = {{"Authorization", "Bearer {key}"}};
    request.seconds = kLongestAnswer;
    const WebReply reply = SendWeb(request, {{{"key", token}}, {server}}, kLargestAnswer);
    return reply.status == 200 ? Json::parse(reply.body, nullptr, false) : Json();
}

/// Asks Grok as an editor does, without a conversation.
Json AskGrok(ChildProcess& process) {
    const auto ask = [&](int id, const char* method, const Json& params) {
        process.SendLine(OneLine({{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}}));
        Json result;
        HearUntil(process, [&](const std::string& line) {
            const Json answer = Json::parse(line, nullptr, false);
            if (NumberIn(answer, "id") != id || answer.contains("method")) return false;
            result = PartOf(answer, "result");
            return true;
        });
        return result;
    };
    if (!ask(1, "initialize", {{"protocolVersion", 1}, {"clientCapabilities", Json::object()}, {"clientInfo", {{"name", "nexteditor"}, {"version", "0.1"}}}}).is_object()) return {};
    return ask(2, "_x.ai/billing", Json::object());
}

} // namespace

PlanUsage::Answer PlanUsage::Ask(const ProviderSpec& spec, const fs::path& folder) {
    const bool isKimi = spec.id == "kimi";
    fs::path program = spec.program;
    std::vector<std::string> arguments = isKimi ? std::vector<std::string>{"web", "--no-open", "--port", std::to_string(PortToTry())} : spec.args;
    const std::wstring variables = VariablesOfAgent(spec.program, spec.envHomeVar, folder);
    ChildProcess process;
    if (!PrepareProgramLaunch(program, arguments) || !process.StartWithChildren(program, arguments, HomeOfUser(), variables)) return {{}, "", spec.name + " could not be started"};
    const Json told = isKimi ? AskKimi(process) : AskGrok(process);
    process.Kill(); // with all that it started
    Answer answer{isKimi ? LimitsOfKimi(told) : LimitsOfGrok(told), isKimi ? "" : TextOf(told, "subscription_tier"), ""};
    if (answer.limits.empty()) answer.problem = spec.name + " did not say how much of the plan is used";
    return answer;
}

void PlanUsage::Update(const ProviderSpec& spec, const fs::path& folder, const ProviderLogin& login) {
    if (login.IsWaiting() || login.Now() == ProviderLogin::State::Out) return void(*this = PlanUsage()); // the next login can be of another person
    if (std::optional<Answer> answer = m_asked.Take()) {
        m_problem = std::move(answer->problem);
        if (m_problem.empty()) m_limits = std::move(answer->limits), m_plan = std::move(answer->plan), m_readAt = Now();
    }
    const bool isDue = !m_askedAt || (m_isWanted && Now() - m_askedAt >= (spec.id == "kimi" ? kPauseOfKimi : kPauseOfGrok));
    if (!isDue || m_asked.IsWorking() || spec.program.empty() || login.Now() != ProviderLogin::State::In) return;
    m_isWanted = false;
    m_askedAt = Now();
    m_asked.Start([spec, folder] { return Ask(spec, folder); });
}

std::string PlanUsage::Text() const {
    std::string text;
    for (const AccountLimit& limit : m_limits) text += std::format("{}{} {:.0f}%", text.empty() ? "" : " \u00b7 ", ShortName(limit.kind), UsedNow(limit) * 100);
    return text;
}

bool PlanUsage::IsNearlyFull() const {
    return std::ranges::any_of(m_limits, [](const AccountLimit& limit) { return UsedNow(limit) >= kNearlyFull; });
}

} // namespace next
