#include "team_page/asset_list.h"
#include <algorithm>

namespace next {
namespace {

/// A group with more than this begins with its folders closed.
constexpr size_t kBeginsOpen = 30;
constexpr std::string_view kNames[kAssetGroups] = {"behind", "not-here", "both", "deleted", "renamed", "only-here"};

using Places = std::vector<uint32_t>;

struct Range {
    size_t from = 0, to = 0;
};

/// The lines of `places` in this folder. They are by their paths, so they are beside each other.
Range RangeOf(const std::vector<AssetLine>& lines, const Places& places, std::string_view folder, Range in) {
    if (folder.empty()) return in;
    const auto from = places.begin() + static_cast<ptrdiff_t>(in.from), to = places.begin() + static_cast<ptrdiff_t>(in.to);
    std::string after(folder);
    ++after.back(); // the / at its end is the last letter that they have in common
    const auto isBefore = [&](uint32_t line, std::string_view path) { return lines[line].path < path; };
    const auto first = std::lower_bound(from, to, folder, isBefore);
    const auto last = std::lower_bound(first, to, std::string_view(after), isBefore);
    return {static_cast<size_t>(first - places.begin()), static_cast<size_t>(last - places.begin())};
}

/// The folder that has both, with a / at its end.
std::string_view CommonFolder(std::string_view a, std::string_view b) {
    const size_t same = static_cast<size_t>(std::ranges::mismatch(a, b).in1 - a.begin());
    return a.substr(0, a.substr(0, same).rfind('/') + 1); // npos + 1 is 0
}

int64_t SizeOf(const AssetLine& line) { return line.versions.empty() ? 0 : line.versions.front().size; }

AssetSum SumOf(const std::vector<AssetLine>& lines, const Places& places, Range range) {
    AssetSum sum{.count = range.to - range.from};
    for (size_t i = range.from; i < range.to; ++i) {
        const AssetLine& line = lines[places[i]];
        sum.size += SizeOf(line);
        if (!line.now.empty()) ++sum.getting;
        else if (line.CanGet()) ++sum.toGet, sum.sizeToGet += SizeOf(line);
    }
    return sum;
}

} // namespace

bool AssetLine::IsMineOne() const { return !here.empty() && std::ranges::contains(versions, here, &AssetVersion::id); }

size_t AssetLine::Number() const {
    std::string all = path + "\n" + here + "\n" + from + "\n" + std::string(kNames[static_cast<size_t>(group)]) + (now.empty() ? "" : " comes") + (refused.empty() ? "" : " refused");
    for (const AssetVersion& version : versions) all += "\n" + version.id;
    return std::hash<std::string>{}(all);
}

bool ReadAssetLine(const Json& json, AssetLine& line) {
    const auto group = std::ranges::find(kNames, json.value("what", ""));
    if (group == std::end(kNames)) return false;
    line.path = json.value("path", "");
    line.group = static_cast<AssetGroup>(group - std::begin(kNames));
    line.here = json.value("here", ""), line.from = json.value("from", ""), line.refused = json.value("refused", "");
    for (const Json& version : json.value("versions", Json::array()))
        line.versions.push_back({version.value("id", ""), version.value("size", int64_t{0}), version.value("time", int64_t{0}), version.value("by", ""), version.value("pc", "")});
    line.pcs = json.value("pcs", 0);
    if (const auto only = json.find("only"); only != json.end() && only->is_object()) line.onlyPc = only->value("pc", ""), line.since = only->value("since", int64_t{0});
    if (const auto get = json.find("get"); get != json.end() && get->is_object())
        line.now = get->value("now", ""), line.why = get->value("why", ""), line.have = get->value("have", int64_t{0}), line.of = get->value("of", int64_t{0});
    return !line.path.empty();
}

std::string AssetFoldKey(AssetGroup group, std::string_view folder) { return std::string(kNames[static_cast<size_t>(group)]) + ":" + std::string(folder); }

void AssetList::Arrange() {
    std::ranges::sort(lines, {}, &AssetLine::path);
    for (uint32_t i = 0; i < lines.size(); ++i) {
        const AssetLine& line = lines[i];
        groups[static_cast<size_t>(line.group)].push_back(i);
        if (line.now == "open") open.push_back(i);
        const std::string& path = line.from.empty() ? line.path : line.from;
        if (!line.from.empty()) renamed[line.from] = i;
        for (size_t slash = path.find('/'); slash != std::string::npos; slash = path.find('/', slash + 1)) folders[path.substr(0, slash)] |= static_cast<uint8_t>(1 << static_cast<int>(line.group));
    }
}

const AssetLine* AssetList::Find(const std::string& path) const {
    if (const auto other = renamed.find(path); other != renamed.end()) return &lines[other->second];
    const auto found = std::ranges::lower_bound(lines, path, {}, &AssetLine::path);
    return found != lines.end() && found->path == path && found->from.empty() ? &*found : nullptr;
}

AssetSum AssetList::Sum(AssetGroup group, std::string_view folder) const {
    const Places& places = groups[static_cast<size_t>(group)];
    return SumOf(lines, places, RangeOf(lines, places, folder, {0, places.size()}));
}

std::vector<std::string> AssetList::Cover(AssetGroup group, std::string_view folder) const {
    const Places &mine = groups[static_cast<size_t>(group)], &others = groups[static_cast<size_t>(group == AssetGroup::Behind ? AssetGroup::NotHere : AssetGroup::Behind)];
    std::vector<std::string> paths;
    const auto add = [&](const auto& self, std::string_view in, Range range, Range other) -> void {
        if (range.from == range.to) return;
        if (other.from == other.to) return void(paths.emplace_back(in));
        while (range.from < range.to) {
            const std::string_view path = lines[mine[range.from]].path;
            const size_t slash = path.find('/', in.size());
            if (slash == std::string_view::npos) {
                paths.emplace_back(path), ++range.from;
                continue;
            }
            const std::string_view inside = path.substr(0, slash + 1);
            const size_t end = RangeOf(lines, mine, inside, range).to;
            self(self, inside, {range.from, end}, RangeOf(lines, others, inside, other));
            range.from = end;
        }
    };
    add(add, folder, RangeOf(lines, mine, folder, {0, mine.size()}), RangeOf(lines, others, folder, {0, others.size()}));
    return paths;
}

std::vector<AssetRow> AssetList::Rows(const std::map<std::string, bool>& isOpen) const {
    std::vector<AssetRow> rows;
    for (size_t g = 0; g < kAssetGroups; ++g) {
        const Places& places = groups[g];
        if (places.empty()) continue;
        const AssetGroup group = static_cast<AssetGroup>(g);
        const auto opens = [&](std::string_view folder, bool otherwise) {
            const auto said = isOpen.find(AssetFoldKey(group, folder));
            return said == isOpen.end() ? otherwise : said->second;
        };
        const auto add = [&](const auto& self, std::string_view in, Range range, int depth) -> void {
            std::vector<uint32_t> files;
            while (range.from < range.to) {
                const std::string_view path = lines[places[range.from]].path;
                const size_t slash = path.find('/', in.size());
                if (slash == std::string_view::npos) {
                    files.push_back(places[range.from++]);
                    continue;
                }
                const Range inside{range.from, RangeOf(lines, places, path.substr(0, slash + 1), range).to};
                // A folder that has only one other folder is in the same row with it
                const std::string_view folder = CommonFolder(path, lines[places[inside.to - 1]].path), name = folder.substr(in.size(), folder.size() - in.size() - 1);
                const bool isFolderOpen = opens(folder, places.size() <= kBeginsOpen);
                rows.push_back({AssetRow::Kind::Folder, group, isFolderOpen, depth, 0, std::string(folder), std::string(name), SumOf(lines, places, inside)});
                if (isFolderOpen) self(self, folder, inside, depth + 1);
                range.from = inside.to;
            }
            for (const uint32_t file : files) rows.push_back({AssetRow::Kind::Line, group, false, depth, file, "", "", {}});
        };
        const Range all{0, places.size()};
        rows.push_back({AssetRow::Kind::Group, group, opens("", true), 0, 0, "", "", SumOf(lines, places, all)});
        if (rows.back().isOpen) add(add, "", all, 0);
    }
    return rows;
}

} // namespace next
