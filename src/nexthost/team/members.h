#pragma once
#include "remote/operations.h"
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace next::team {

/// The people of the team as the list last said, and how each of their PCs is connected with this one.
class Members {
public:
    struct Pc {
        std::string id, name;
        /// Of the change that let it in: the records of assets name it by this. Never given twice, and 0 when the program did not say it.
        uint32_t number = 0;
    };
    struct Person {
        std::string id, name;
        /// "owner", "second" or "member".
        std::string role;
        std::vector<Pc> pcs;
        /// The owner or a second owner: who lets people in.
        bool IsAnyOwner() const { return role == "owner" || role == "second"; }
    };
    /// A PC of somebody else.
    struct Way {
        /// "direct", "relay", "calling" or "off".
        std::string way = "calling";
        /// Only "other-version".
        std::string why = {};
        /// How many changes of the list it has, when it said so on this connection.
        std::optional<size_t> number = {};
        bool IsOn() const { return way == "direct" || way == "relay"; }
    };

    /// The line `members`, whole or not at all.
    void Take(const Json& line);
    void Clear() { *this = {}; }

    const std::vector<Person>& People() const { return m_people; }
    /// The person of this computer, and null when it is not in the list.
    const Person* Me() const { return Find(m_me); }
    /// Empty when this computer is not in the list.
    std::string Role() const { return Me() ? Me()->role : ""; }
    bool IsAnyOwner() const { return Me() && Me()->IsAnyOwner(); }
    const Person* Find(std::string_view person) const;
    /// Whose PC it is, and null when the list does not have it.
    const Person* PersonOf(std::string_view pc) const;
    /// The PC with this number and its person, both null when the list does not have it (any more).
    std::pair<const Person*, const Pc*> WithNumber(uint32_t number) const;

    /// Only of a PC that is in the list, and null for another.
    Way* WayOf(const std::string& pc);
    const std::map<std::string, Way>& Ways() const { return m_ways; }
    /// The connection program fell or ended.
    void AllOff();
    size_t CountOn() const;

    /// `people` of the board. `seen` has when each PC was last connected.
    Json Board(const std::string& myPc, const std::map<std::string, int64_t>& seen) const;
    /// It is time for a second owner: there are others, and none of them is one.
    bool WantsSecond() const;

private:
    std::vector<Person> m_people;
    std::string m_me;
    std::map<std::string, Way> m_ways;
};

inline constexpr size_t kLettersOfName = 60;
/// A name, or another text from another computer, as the screen may have it: so many letters, none of them one that only steers the text.
std::string ShownName(std::string_view name, size_t most = kLettersOfName);
/// What a word of `why` means, as a sentence with what to do.
std::string Sentence(std::string_view why);

} // namespace next::team
