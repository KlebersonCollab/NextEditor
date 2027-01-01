#include "nexthost/team/catalogue.h"
#include "nexthost/team/members.h"
#include "platform/files.h"
#include <tuple>

namespace next::team {
namespace {

constexpr size_t kMostText = 100'000, kMostProjects = 200;
constexpr uint64_t kMostChanges = 1'000'000'000;

} // namespace

std::string SaidBytes(const Said& said) { return "NextEditor project 1\n" + std::to_string(said.by) + "\n" + said.text; }

Json SaidJson(const Said& said) { return {{"text", said.text}, {"by", said.by}, {"sign", said.sign}}; }

std::optional<Said> ReadSaid(const Json& json) {
    if (!json.is_object() || !json.value("text", Json()).is_string() || !json.value("sign", Json()).is_string() || !json.value("by", Json()).is_number_unsigned()) return {};
    Said said{.text = json["text"], .by = json["by"], .sign = json["sign"], .maker = {}};
    if (said.text.size() > kMostText) return {};
    const Json text = Json::parse(said.text, nullptr, false);
    if (!text.is_object() || !text.value("maker", Json()).is_string() || !text.value("count", Json()).is_number_unsigned()) return {};
    std::string problem;
    auto shared = ReadShared(text.value("project", Json()), problem);
    if (!shared) return {};
    said.shared = std::move(*shared), said.maker = text["maker"], said.count = text["count"];
    if (said.maker.empty() || !said.count || said.count > kMostChanges) return {};
    return said;
}

std::string Catalogue::Open(std::filesystem::path file) {
    Close();
    m_file = std::move(file);
    std::error_code problem;
    const bool isThere = std::filesystem::exists(m_file, problem);
    const Json list = isThere ? Json::parse(ReadFile(m_file), nullptr, false) : Json::array();
    if (problem || !list.is_array()) return "the list of what the team shares is broken, or another program holds it: " + PathText(m_file);
    for (const Json& each : list)
        if (std::optional<Said> said = ReadSaid(each)) m_all[said->shared.id] = std::move(*said);
    m_isOpen = true;
    return "";
}

const Said* Catalogue::Find(const std::string& id) const {
    const auto found = m_all.find(id);
    return found == m_all.end() ? nullptr : &found->second;
}

bool Catalogue::MayChange(const std::string& id) const {
    const Members::Person* const me = m_members.Me();
    const Said* const said = Find(id);
    return me && (!said || me->IsAnyOwner() || said->maker == me->id);
}

bool Catalogue::IsOrphan(const Said& said) const {
    const Members::Person* const by = m_members.WithNumber(said.by).first;
    return !by || (!by->IsAnyOwner() && by->id != said.maker);
}

bool Catalogue::IsNewer(const Said& said) const {
    if (IsOrphan(said)) return false;
    const Members::Person* const by = m_members.WithNumber(said.by).first;
    const Said* const known = Find(said.shared.id);
    if (!known) return m_all.size() < kMostProjects;
    // Two shared it without knowing of each other. What an owner says counts, or each PC stays with the one that it has
    if (known->maker != said.maker) {
        const Members::Person* const before = m_members.WithNumber(known->by).first;
        if (!before || !before->IsAnyOwner() || !by->IsAnyOwner()) return by->IsAnyOwner();
    }
    return std::tie(said.count, said.text) > std::tie(known->count, known->text);
}

std::string Catalogue::Say(Shared shared, uint32_t pc) {
    const Members::Person* const me = m_members.Me();
    if (!me) return "This PC is in no network";
    const Said* const known = Find(shared.id);
    if (!known && m_all.size() >= kMostProjects) return "the team has too many projects";
    Said said{.text = {}, .by = pc, .maker = known ? known->maker : me->id, .count = known ? known->count + 1 : 1};
    // Who loses the right is told so, or the project would stay in the list there
    if (known)
        for (const Members::Person& person : m_members.People())
            if (shared.Of(person.id) == Right::kNone && MayHear(*known, person.id)) shared.people[person.id] = Right::kNone;
    said.text = Json{{"project", SharedJson(shared)}, {"maker", said.maker}, {"count", said.count}}.dump();
    said.shared = std::move(shared);
    return Put(std::move(said));
}

bool Catalogue::SetSign(const Said& said, const std::string& sign) {
    const auto found = m_all.find(said.shared.id);
    if (found == m_all.end() || found->second.text != said.text || found->second.by != said.by) return false; // another one came meanwhile
    Said whole = found->second;
    whole.sign = sign;
    return Put(std::move(whole)).empty();
}

std::string Catalogue::Put(Said said) {
    if (!m_isOpen) return "the list of what the team shares is not read yet";
    const std::string id = said.shared.id;
    std::optional<Said> before;
    if (const Said* const known = Find(id)) before = *known;
    m_all[id] = std::move(said);
    Json list = Json::array();
    for (const auto& [project, each] : m_all) list.push_back(SaidJson(each));
    std::string problem = WriteWhole(m_file, list.dump(1, ' ', false, Json::error_handler_t::replace) + "\n");
    if (problem.empty()) return "";
    if (before) m_all[id] = std::move(*before);
    else m_all.erase(id);
    return problem;
}

} // namespace next::team
