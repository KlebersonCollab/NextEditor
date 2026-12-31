#include "agent/given_servers.h"
#include "agent/claude_link.h"
#include <algorithm>
#include <array>
#include <format>
#include <utility>

namespace next {
namespace {

/// The nearest one first.
constexpr std::array<std::string_view, 3> kScopes = {"local", "project", "user"};

size_t PlaceOf(const GivenServer& server) { return static_cast<size_t>(std::ranges::find(kScopes, server.scope) - kScopes.begin()); }

/// If this is what the agent called when it uses this tool. Each maker writes the server and the tool in its own way, and Grok has them inside of another tool.
bool IsSameUse(std::string_view tool, const Json& input, const ServerUses::Use& use) {
    if (tool == "use_tool" && input.contains("tool_name")) return IsSameUse(TextOf(input, "tool_name"), PartOf(input, "tool_input"), use);
    if (tool.starts_with("mcp__")) tool.remove_prefix(5);
    const bool isNamed = tool == use.server.name + "__" + use.tool || tool == use.server.name + "_" + use.tool;
    return isNamed && nlohmann::json(input) == nlohmann::json(use.input); // as values: the order of the names is not the same on each way
}

} // namespace

std::set<GivenServer> GivenFrom(const Json& saved) {
    std::set<GivenServer> servers;
    for (const Json& each : saved) {
        GivenServer server{TextOf(each, "name"), TextOf(each, "scope"), TextOf(each, "config"), TextOf(each, "folder"), TextOf(each, "mark")};
        const bool isKnown = PlaceOf(server) < kScopes.size() && server.folder.empty() == (server.scope == "user");
        if (isKnown && !server.name.empty() && !server.mark.empty()) servers.insert(std::move(server));
    }
    return servers;
}

Json SavedGiven(const std::set<GivenServer>& servers) {
    Json saved = Json::array();
    for (const GivenServer& each : servers) saved.push_back({{"name", each.name}, {"scope", each.scope}, {"config", each.config}, {"folder", each.folder}, {"mark", each.mark}});
    return saved;
}

std::set<GivenServer> MergedGiven(std::set<GivenServer> there, const std::set<GivenServer>& before, const std::set<GivenServer>& now) {
    for (const GivenServer& each : before)
        if (!now.contains(each)) there.erase(each);
    for (const GivenServer& each : now) {
        if (before.contains(each)) continue;
        std::erase_if(there, [&](const GivenServer& other) { return other.IsSame(each); });
        there.insert(each);
    }
    return there;
}

std::vector<GivenServer> GivenIn(const std::set<GivenServer>& servers, std::string_view folder) {
    std::vector<GivenServer> given;
    for (const GivenServer& each : servers)
        if (each.scope == "user" || each.folder == folder) given.push_back(each);
    std::ranges::stable_sort(given, {}, PlaceOf);
    std::vector<GivenServer> nearest;
    for (GivenServer& each : given)
        if (!std::ranges::contains(nearest, each.name, &GivenServer::name)) nearest.push_back(std::move(each));
    return nearest;
}

// ─── What the person said about their tools ─────────────────────────────────

bool ServerUses::TakeYes(const Use& use) {
    if (m_free.contains({use.server, use.tool})) return true;
    const auto found = std::ranges::find_if(m_yeses, [&](const Yes& yes) { return IsSameUse(yes.tool, yes.input, use); });
    if (found == m_yeses.end()) return false;
    m_yeses.erase(found);
    return true;
}

std::string ServerUses::Ask(Use use) {
    std::string question = std::format("server-{}", ++m_number);
    m_asked[question].use = std::move(use);
    return question;
}

const ServerUses::Use* ServerUses::Asked(const std::string& question) const {
    const auto found = m_asked.find(question);
    return found == m_asked.end() ? nullptr : &found->second.use;
}

std::optional<ServerUses::Answer> ServerUses::Take(const std::string& question) {
    const auto found = m_asked.find(question);
    if (found == m_asked.end() || !found->second.answer) return std::nullopt;
    std::optional<Answer> answer = std::move(found->second.answer);
    m_asked.erase(found);
    return answer;
}

void ServerUses::AnswerLater(const std::string& question) {
    if (const auto found = m_asked.find(question); found != m_asked.end()) found->second.isLate = true;
}

void ServerUses::Say(const std::string& question, Answer answer, bool isForSession) {
    const auto found = m_asked.find(question);
    if (found == m_asked.end()) return;
    Open& open = found->second;
    if (answer.isYes && isForSession) m_free.insert({open.use.server, open.use.tool});
    if (!open.isLate) return void(open.answer = std::move(answer));
    const std::string what = open.use.tool + " of the server " + open.use.server.name;
    if (answer.isYes) {
        if (!isForSession) m_yeses.push_back({open.use.Name(), open.use.input, true});
        m_news.push_back("The person allowed " + what + " now. It did not run yet: call it again with the same input.");
    } else if (!answer.words.empty()) { // a no without words was told already, and a message costs a request
        m_news.push_back("The person refused " + what + " and said: " + answer.words);
    }
    m_asked.erase(found);
}

std::vector<std::string> ServerUses::TakeNews() { return std::exchange(m_news, {}); }

void ServerUses::EndTurn() {
    std::erase_if(m_yeses, [](const Yes& yes) { return !yes.isLate; });
}

} // namespace next
