#pragma once
#include "platform/json_text.h"
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace next {

/// Why an asset of a shared project waits for the person, in the order of the view.
enum class AssetGroup : uint8_t { Behind, NotHere, Both, Deleted, Renamed, OnlyHere };
inline constexpr size_t kAssetGroups = 6;

struct AssetVersion {
    /// Empty for a deletion.
    std::string id;
    int64_t size = 0, time = 0;
    std::string by, pc;
};

/// One asset as the host told it, which is what a button of its line gives back.
struct AssetLine {
    std::string path;
    AssetGroup group = AssetGroup::Behind;
    /// The id of the file that is here, empty for none.
    std::string here;
    /// The path that it has here, when somebody renamed it.
    std::string from;
    /// Why it cannot be here.
    std::string refused;
    std::vector<AssetVersion> versions;
    /// Connected PCs that have it. Without any: the one that was seen last, and when.
    int pcs = 0;
    std::string onlyPc;
    int64_t since = 0;
    /// Of its download: waits, comes, open or puts. Empty when nobody asked for it.
    std::string now, why;
    int64_t have = 0, of = 0;

    /// The version here is one of those that are in question.
    bool IsMineOne() const;
    /// It comes with a download: nothing that is here has to be given up for it.
    bool CanGet() const { return (group == AssetGroup::Behind || group == AssetGroup::NotHere) && refused.empty() && now.empty(); }
    /// The person has to say what becomes of it.
    bool IsUndecided() const { return (group == AssetGroup::Both || group == AssetGroup::Deleted || group == AssetGroup::Renamed) && refused.empty() && now.empty(); }
    /// The host deletes it for all. What cannot be here can only go when nothing is here.
    bool CanDelete() const { return (group == AssetGroup::Behind || group == AssetGroup::NotHere || group == AssetGroup::Both) && (refused.empty() || here.empty()) && now.empty(); }
    /// Another number when something else is there to decide.
    size_t Number() const;
};

struct AssetSum {
    size_t count = 0;
    int64_t size = 0;
    /// Of these: what a download can bring and nobody asked for yet, and what comes or waits.
    size_t toGet = 0, getting = 0;
    int64_t sizeToGet = 0;
};

/// A row of the view. A line has no text of its own here: there can be 100 thousand.
struct AssetRow {
    enum class Kind : uint8_t { Group, Folder, Line } kind = Kind::Line;
    AssetGroup group = AssetGroup::Behind;
    bool isOpen = false;
    int depth = 0;
    uint32_t line = 0;
    /// Of a folder, with a / at its end, and the part of it that the row shows.
    std::string path, name;
    AssetSum sum;
};

/// What of a shared project waits for the person. It is made on another thread and does not change after that.
struct AssetList {
    /// By their paths. Those that are the same everywhere are only in `all`.
    std::vector<AssetLine> lines;
    size_t all = 0;
    std::array<std::vector<uint32_t>, kAssetGroups> groups;
    /// For each folder with something inside: the groups, as bits.
    std::unordered_map<std::string, uint8_t> folders;
    /// The renamed ones, by the path that they have here.
    std::unordered_map<std::string, uint32_t> renamed;
    /// Those that came and wait for a program that has the old file open.
    std::vector<uint32_t> open;

    /// Puts the lines in order and makes the rest.
    void Arrange();
    /// The line of a file that is at `path` here, or null.
    const AssetLine* Find(const std::string& path) const;
    /// How many of a group are in `folder`, which ends with / or is empty for all.
    AssetSum Sum(AssetGroup group, std::string_view folder) const;
    /// The shortest list of files and folders that has all of the group in `folder` and nothing of the other group that can be downloaded.
    std::vector<std::string> Cover(AssetGroup group, std::string_view folder) const;
    /// The rows that are open. `isOpen` has what the person opened and closed; the rest is open when the group is short.
    std::vector<AssetRow> Rows(const std::map<std::string, bool>& isOpen) const;
};

/// Reads one of `team.assets`. False when nothing of it waits for the person.
bool ReadAssetLine(const Json& json, AssetLine& line);
/// The name of a group or folder in `isOpen`.
std::string AssetFoldKey(AssetGroup group, std::string_view folder);

} // namespace next
