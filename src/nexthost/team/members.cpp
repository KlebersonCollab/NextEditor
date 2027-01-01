#include "nexthost/team/members.h"
#include "platform/files.h"
#include <algorithm>
#include <tuple>

namespace next::team {
namespace {

constexpr size_t kLettersOfName = 60, kLongestWord = 40;

constexpr std::pair<std::string_view, const char*> kSentences[] = {
    {"wrong-password", "The password of the server is not right"},
    {"door-is-off", "The server does not answer. Look at its address, and try again in a moment"},
    {"door-is-full", "The server has no room for more"},
    {"too-many-networks", "The server has no room for another network"},
    {"too-often", "The server was asked too often. Wait some minutes"},
    {"not-kept", "The server could not write it down. Its disk can be full"},
    {"no-such-code", "This code does not count any more. Ask for a new one"},
    {"bad-invitation", "The code does not belong to this server. Ask for a new one"},
    {"bad-text", "The server does not take this name. Try a shorter one"},
    {"look-again", "Another owner changed the team at the same moment. Look at it, and press again if it is still to be done"},
    {"no-right", "Your role in the team does not allow that"},
    {"not-a-member", "The server does not know this PC in the team"},
    {"taken-out", "This PC was taken out of the team"},
    {"no-such-network", "The server does not know this network"},
    {"bad-sign", "The server did not accept the signature. Look if the clock of this PC is right"},
};

/// The letter at `at`, and how many bytes it has. The text is UTF-8 that JSON already looked at.
std::pair<char32_t, size_t> LetterAt(std::string_view text, size_t at) {
    const auto first = static_cast<unsigned char>(text[at]);
    const size_t size = std::min<size_t>(first < 0x80 ? 1 : first < 0xE0 ? 2 : first < 0xF0 ? 3 : 4, text.size() - at);
    char32_t letter = size == 1 ? first : first & (0xFF >> (size + 1));
    for (size_t each = 1; each < size; ++each) letter = letter << 6 | (static_cast<unsigned char>(text[at + each]) & 0x3F);
    return {letter, size};
}

/// It shows nothing by itself: it breaks the line, or turns the text after it around, so that a name reads as another.
bool OnlySteers(char32_t letter) { return letter < 0x20 || (letter >= 0x7F && letter < 0xA0) || (letter >= 0x200B && letter <= 0x200F) || (letter >= 0x2028 && letter <= 0x202E) || (letter >= 0x2060 && letter <= 0x206F) || letter == 0xFEFF; }

int PlaceOf(const Members::Person& person, bool isMe) { return isMe ? 0 : person.role == "owner" ? 1 : person.role == "second" ? 2 : 3; }

} // namespace

std::string ShownName(std::string_view name) {
    std::string shown;
    for (size_t at = 0, letters = 0; at < name.size() && letters < kLettersOfName;) {
        const auto [letter, size] = LetterAt(name, at);
        if (!OnlySteers(letter)) shown += name.substr(at, size), ++letters;
        at += size;
    }
    return shown;
}

std::string Sentence(std::string_view why) {
    for (const auto& [word, sentence] : kSentences)
        if (word == why) return sentence;
    // The word can come from the server, so it is only shown when it is one.
    const bool isWord = !why.empty() && why.size() <= kLongestWord && std::ranges::all_of(why, [](char letter) { return (letter >= 'a' && letter <= 'z') || letter == '-'; });
    return isWord ? "It was not done: " + std::string(why) : "It was not done";
}

// ─── The list ───────────────────────────────────────────────────────────────

void Members::Take(const Json& line) {
    std::vector<Person> people;
    std::map<std::string, Way> ways;
    for (const Json& each : line.at("persons")) {
        Person person{each.at("person"), ShownName(each.at("name").get_ref<const std::string&>()), each.at("role"), {}};
        for (const Json& pc : each.at("pcs")) {
            person.pcs.push_back({pc.at("id"), ShownName(pc.at("pc").get_ref<const std::string&>()), pc.value("number", 0u)});
            const auto known = m_ways.find(person.pcs.back().id);
            ways[person.pcs.back().id] = known == m_ways.end() ? Way() : known->second;
        }
        people.push_back(std::move(person));
    }
    const Json& me = line.at("me");
    m_me = me.is_string() ? me.get<std::string>() : "";
    m_people = std::move(people), m_ways = std::move(ways);
}

const Members::Person* Members::Find(std::string_view person) const {
    const auto found = std::ranges::find(m_people, person, &Person::id);
    return person.empty() || found == m_people.end() ? nullptr : &*found;
}

const Members::Person* Members::PersonOf(std::string_view pc) const {
    for (const Person& person : m_people)
        if (std::ranges::find(person.pcs, pc, &Pc::id) != person.pcs.end()) return &person;
    return nullptr;
}

std::pair<const Members::Person*, const Members::Pc*> Members::WithNumber(uint32_t number) const {
    if (number == 0) return {};
    for (const Person& person : m_people)
        if (const auto found = std::ranges::find(person.pcs, number, &Pc::number); found != person.pcs.end()) return {&person, &*found};
    return {};
}

Members::Way* Members::WayOf(const std::string& pc) {
    const auto found = m_ways.find(pc);
    return found == m_ways.end() ? nullptr : &found->second;
}

void Members::AllOff() {
    for (auto& [pc, way] : m_ways) way = {.way = "off"};
}

size_t Members::CountOn() const {
    return static_cast<size_t>(std::ranges::count_if(m_ways, [](const auto& each) { return each.second.IsOn(); }));
}

bool Members::WantsSecond() const {
    return m_people.size() > 1 && std::ranges::none_of(m_people, [](const Person& each) { return each.role == "second"; });
}

Json Members::Board(const std::string& myPc, const std::map<std::string, int64_t>& seen) const {
    std::vector<const Person*> order;
    for (const Person& person : m_people) order.push_back(&person);
    std::ranges::sort(order, {}, [&](const Person* each) { return std::tuple(PlaceOf(*each, each->id == m_me), SortKey(each->name), each->id); });
    Json people = Json::array();
    for (const Person* person : order) {
        Json pcs = Json::array();
        for (const Pc& pc : person->pcs) {
            const bool isMe = pc.id == myPc;
            const Way& way = m_ways.at(pc.id);
            const auto last = seen.find(pc.id);
            pcs.push_back({{"id", pc.id}, {"pc", pc.name}, {"isMe", isMe}, {"way", isMe ? "here" : way.way}, {"since", !isMe && way.way == "off" && last != seen.end() ? last->second : 0}, {"why", isMe ? "" : way.why}});
        }
        people.push_back({{"person", person->id}, {"name", person->name}, {"role", person->role}, {"isMe", person->id == m_me}, {"pcs", std::move(pcs)}});
    }
    return people;
}

} // namespace next::team
