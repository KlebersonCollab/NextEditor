#pragma once
#include "nexthost/team/rules.h"
#include "nexthost/team/state.h"
#include <memory>

namespace next::team {

enum class Right { kNone, kGets, kChanges };

/// A project as the team shares it. Who shares it says this, and it is the same on every PC.
struct Shared {
    /// The hash of its first commit, or as many letters of hex by chance for a folder without git.
    std::string id;
    std::string name;
    /// Where git has it, https:// or ssh, and empty for a folder without git.
    std::string git = {};
    /// What everybody of the team may do, and who may do more.
    Right all = Right::kNone;
    std::map<std::string, Right> people = {};
    /// The parts of its folder that are shared, as AssetRules::Of reads them: `*` for a folder without git. Empty when .gitignore says it.
    std::vector<std::string> parts = {};

    /// `person` is empty for who is not in the team.
    Right Of(const std::string& person) const;
};

Json SharedJson(const Shared& shared);
/// What another PC or the file says, or null with the reason. Who may say it is not looked at here.
std::optional<Shared> ReadShared(const Json& json, std::string& problem);

/// The shared projects that this PC knows, in the folder of the network: `projects.json`, and `<id>/state.lines` for each. It is logic and
/// these files only: it reads no asset and sends nothing. What a function returns as text is what went wrong, empty when nothing did, and then
/// all is as before it.
class Projects {
public:
    struct Means {
        /// The person of the PC with this number in the list, empty when it is not there (any more).
        std::function<std::string(uint32_t pc)> personOf;
        std::function<std::string(const std::string& bytes)> sign;
        /// If that PC signed the bytes. The right to change the project is looked at here.
        std::function<bool(uint32_t pc, const std::string& bytes, const std::string& sign)> isSigned;
        std::function<uint32_t()> random;
    };
    struct Project {
        Shared shared;
        /// Those of its parts, and null when it has none.
        std::shared_ptr<const AssetRules> rules = nullptr;
        /// Where the files are on this PC, empty when the person has no copy.
        std::filesystem::path folder;
        /// The kinds that run by themselves and that the person allowed here, such as ".py".
        std::set<std::string> kinds;
        /// False when its state was broken on the disk. A meeting brings the records, and what is in the folder is told again.
        bool isWhole = true;
        State state;

        /// `isAsset` counts only when .gitignore says what is an asset.
        PathRules Rules(std::function<bool(const std::string& path)> isAsset) const;
    };

    explicit Projects(Means means) : m_means(std::move(means)) {}
    Projects(const Projects&) = delete;
    Projects& operator=(const Projects&) = delete;

    /// Reads all. `pc` is the number of this one. After a problem there are no projects and nothing is written, so that a file that another
    /// program holds is not lost: call it again later.
    std::string Open(std::filesystem::path place, uint32_t pc);
    void Close();

    /// A project that is shared from now on, or its new name, address and rights.
    std::string Share(const Shared& shared);
    /// It is not shared any more. Its files in the folder of the person stay.
    std::string Remove(const std::string& id);
    /// Empty when the person has no copy any more.
    std::string SetFolder(const std::string& id, const std::filesystem::path& folder);
    std::string AllowKind(const std::string& id, const std::string& kind, bool isAllowed);
    /// Writes the state. To be called before anything of it is told.
    std::string Save(const std::string& id) const { return Saver(id)(); }
    /// The same for another thread. Until it is done the state may be read, but not changed, and the project stays.
    std::function<std::string()> Saver(const std::string& id) const;

    /// After each change of the list of people.
    void LookAtRights();
    /// Each PC that may change the project signs the current versions of all that were taken out, or a new PC would refuse them. The caller
    /// saves, and then tells them to all.
    std::vector<Record> SignAgain(const std::string& id, const std::set<uint32_t>& removed);

    Project* Find(const std::string& id);
    const Project* Find(const std::string& id) const;
    Right RightOf(const std::string& id, const std::string& person) const;
    /// Where the look at the folder of this project keeps what it saw.
    std::filesystem::path LookOf(const std::string& id) const { return m_place / id / "look.lines"; }
    const std::map<std::string, std::unique_ptr<Project>>& All() const { return m_projects; }

private:
    std::unique_ptr<Project> Make(Shared shared);
    static void SetShared(Project& project, Shared shared);
    std::filesystem::path FileOf(const std::string& id) const { return m_place / id / "state.lines"; }
    std::string Write() const;
    std::string Read();

    Means m_means;
    bool m_isOpen = false;
    std::filesystem::path m_place;
    uint32_t m_pc = 0;
    /// By their ids.
    std::map<std::string, std::unique_ptr<Project>> m_projects;
};

} // namespace next::team
