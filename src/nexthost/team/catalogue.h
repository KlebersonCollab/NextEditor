#pragma once
#include "nexthost/team/projects.h"

namespace next::team {

class Members;

/// What somebody says of a project that the team shares: its name, its parts and who gets it. Signed, so anybody may give it on.
struct Said {
    /// The JSON of the rest, as it was signed.
    std::string text;
    /// The number of the PC that said it.
    uint32_t by = 0;
    /// Empty until the program signed it.
    std::string sign = {};
    Shared shared = {};
    /// The person who shared it first.
    std::string maker;
    /// How often it was changed. The higher one counts.
    uint64_t count = 0;
};

/// What the signature is of.
std::string SaidBytes(const Said& said);
Json SaidJson(const Said& said);
std::optional<Said> ReadSaid(const Json& json);

/// The projects that the team shares, as far as this person may know of them, in `catalogue.json` of the network. It has also those that are
/// not on this PC, and it decides who may say what of a project. It sends nothing.
class Catalogue {
public:
    explicit Catalogue(const Members& members) : m_members(members) {}

    // What a function gives as text is what went wrong, empty when nothing did.
    std::string Open(std::filesystem::path file);
    void Close() { m_all.clear(), m_isOpen = false; }

    const Said* Find(const std::string& id) const;
    const std::map<std::string, Said>& All() const { return m_all; }
    /// If this person may change what is said of the project. Also of one that nobody shares yet.
    bool MayChange(const std::string& id) const;
    /// A person who has no right, and had one, still hears that.
    static bool MayHear(const Said& said, const std::string& person) { return !person.empty() && (said.shared.Of(person) != Right::kNone || said.shared.people.contains(person)); }

    /// What this person says from now on. It is written at once and waits for its signature.
    std::string Say(Shared shared, uint32_t pc);
    bool SetSign(const Said& said, const std::string& sign);
    /// If this one counts more than what is known, and is of somebody who may say it. Its signature is not looked at here.
    bool IsNewer(const Said& said) const;
    std::string Take(Said said) { return IsNewer(said) ? Put(std::move(said)) : ""; }
    /// Who said it may not say it any more, or is out of the team: a new member would refuse it, so an owner has to say it again.
    bool IsOrphan(const Said& said) const;

private:
    std::string Put(Said said);

    const Members& m_members;
    std::filesystem::path m_file;
    bool m_isOpen = false;
    /// By the ids of the projects.
    std::map<std::string, Said> m_all;
};

} // namespace next::team
