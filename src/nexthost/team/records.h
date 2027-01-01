#pragma once
#include "platform/json_text.h"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace next::team {

/// Who counts changes: the number of a PC in the list of members, and the life of its state. A PC whose state was lost would count from 1
/// again and its changes would look old, so it begins another life and is somebody new for the counting. As text "3.51234".
struct Writer {
    uint32_t pc = 0, life = 0;
    auto operator<=>(const Writer&) const = default;
};

/// The last bits of a count are a mark of what that change was. A PC that was put back from a backup gives the same number to something else,
/// and who knows the one does not know the other. Only the mark tells them apart: no file here can, as the backup may have put all of them back.
constexpr int kMarkBits = 24;
/// The count after this one, for a change to the content of this id.
uint64_t NextCount(uint64_t count, const std::string& id);
/// If who knows the changes up to the one count knows those up to the other.
constexpr bool Knows(uint64_t one, uint64_t other) { return one == other || one >> kMarkBits > other >> kMarkBits; }

/// How often each one changed the path, sorted by the writer.
class Versions {
public:
    uint64_t Of(Writer writer) const;
    void Set(Writer writer, uint64_t count);
    /// For each writer a count that knows those of both.
    void Join(const Versions& other);
    /// It knows each count of the other one. Both ways at once: the same. Neither way: both were changed without knowing of each other.
    bool Covers(const Versions& other) const;
    const std::vector<std::pair<Writer, uint64_t>>& All() const { return m_all; }
    bool operator==(const Versions&) const = default;

private:
    std::vector<std::pair<Writer, uint64_t>> m_all;
};

/// One version of an asset as the team knows it.
struct Record {
    std::string path;
    /// 64 letters of hex, and empty when this version is that the asset was deleted.
    std::string id;
    uint64_t size = 0;
    Versions versions = {};
    Writer by = {};
    /// Seconds since 1970 on the clock of who made it. Only to be shown: no decision looks at it.
    int64_t time = 0;
    /// The path that the file had before, when it was renamed.
    std::string from = {};
    std::string sign = {};

    bool IsDeleted() const { return id.empty(); }
};

constexpr size_t kMostRecords = 200'000, kMostWriters = 256, kMostLetters = 240;
constexpr uint64_t kMostCount = (1ull << 53) - 1, kMostSize = 1ull << 42;

/// What is signed: each field has its length before it, so that no two records give the same bytes. The project is in it, or a record could be
/// shown again in another one.
std::string SignedBytes(const std::string& project, const Record& record);

Json RecordJson(const Record& record);
/// A record that another PC sent, or null with the reason. The signature is not looked at here.
std::optional<Record> ReadRecord(const Json& json, std::string& problem);
Json VersionsJson(const Versions& versions);
std::optional<Versions> ReadVersions(const Json& json);

/// Why no PC takes a record of this path, and empty when it is good. It looks at nothing but the path, so that all PCs say the same: states
/// that refuse different things would never be equal.
std::string WrongPath(const std::string& path);

/// What only this PC knows. A record that it refuses stays in the state and goes on to others, but its file is neither offered nor fetched.
struct PathRules {
    /// The folder of the project.
    std::filesystem::path project;
    /// If the lines for assets in .gitignore name it, or it is in the parts that the project shares.
    std::function<bool(const std::string& path)> isAsset;
    /// The kinds that the person allowed here, such as ".py".
    std::set<std::string> allowedKinds;
};
/// It does not look at the disk, so that the page can ask it for every asset.
std::string RefusedHere(const std::string& path, const PathRules& rules);
/// The ending, in small letters, when Windows or an engine runs such a file by itself, otherwise empty.
std::string KindThatRuns(const std::string& path);
/// If a folder of the path, or the file, is a link or a junction. Only to say it early: who writes the file has to open each folder by itself.
bool GoesThroughLink(const std::filesystem::path& project, const std::string& path);
/// Equal for two paths that Windows takes for the same file.
std::string FoldedPath(const std::string& path);
/// "art/door (Bia 4f2a).fbx": where the version of somebody goes when the person wants both.
std::string PathBeside(const std::string& path, const std::string& person, const std::string& id);

} // namespace next::team
