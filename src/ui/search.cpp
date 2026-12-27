#include "app/app.h"
#include "app/panels.h"
#include "platform/files.h"
#include "ui/file_icons.h"
#include "ui/file_list.h"
#include "ui/icons.h"
#include "ui/item_names.h"
#include "ui/widgets.h"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <format>
#include <imgui_stdlib.h>
#include <regex>

namespace next {
namespace {

constexpr size_t kMostMatches = 5000;
constexpr uintmax_t kLargestFile = 5 * 1024 * 1024;
constexpr size_t kLongestLine = 400;
/// Letters of a long line that stay before the match, so that a narrow side bar shows it.
constexpr size_t kBefore = 26;
constexpr std::string_view kCut = "\u2026";
/// Seconds without typing before the search begins.
constexpr double kQuiet = 0.25;

struct Query {
    bool operator==(const Query&) const = default;

    std::string text;
    bool matchesCase = false;
    bool wholeWord = false;
    bool isRegex = false;
};

struct Match {
    int line = 0;
    /// The line without its spaces at the start, or from near the match when it is long, and where the text is in it.
    std::string text;
    size_t from = 0;
    size_t size = 0;
};

struct FileMatches {
    std::string path;
    std::vector<Match> matches;
};

struct Results {
    std::vector<FileMatches> files;
    size_t count = 0;
    bool isCut = false;
    std::string problem;
};

char Lower(char letter) { return static_cast<char>(std::tolower(static_cast<unsigned char>(letter))); }
bool IsWord(char letter) { return std::isalnum(static_cast<unsigned char>(letter)) || letter == '_' || static_cast<unsigned char>(letter) >= 0x80; }

/// Finds the first match of a line, as its start and size. No size when there is none.
class Finder {
public:
    explicit Finder(const Query& query) : m_query(query), m_text(query.text) {
        if (query.isRegex) m_regex = std::regex(query.text, std::regex::ECMAScript | std::regex::optimize | (query.matchesCase ? std::regex::flag_type() : std::regex::icase));
        if (!query.matchesCase) std::ranges::transform(m_text, m_text.begin(), Lower);
    }
    std::pair<size_t, size_t> Find(std::string_view line) const {
        if (m_query.isRegex) {
            std::match_results<std::string_view::const_iterator> found;
            if (!std::regex_search(line.begin(), line.end(), found, m_regex) || found[0].first == found[0].second) return {0, 0};
            return {static_cast<size_t>(found.position()), static_cast<size_t>(found.length())};
        }
        for (size_t from = 0;; ++from) {
            const auto at = m_query.matchesCase ? std::search(line.begin() + static_cast<std::ptrdiff_t>(from), line.end(), m_text.begin(), m_text.end())
                                                : std::search(line.begin() + static_cast<std::ptrdiff_t>(from), line.end(), m_text.begin(), m_text.end(), [](char a, char b) { return Lower(a) == b; });
            if (at == line.end()) return {0, 0};
            from = static_cast<size_t>(at - line.begin());
            const size_t end = from + m_text.size();
            if (!m_query.wholeWord || ((from == 0 || !IsWord(line[from - 1])) && (end == line.size() || !IsWord(line[end])))) return {from, m_text.size()};
        }
    }

private:
    Query m_query;
    std::string m_text;
    std::regex m_regex;
};

/// The part of a line that is shown for the text found at `at`.
Match ShownPart(int number, std::string_view line, size_t at, size_t size) {
    const size_t first = std::min(line.find_first_not_of(" \t"), at);
    if (at - first <= kBefore) return {number, std::string(line.substr(first, kLongestLine)), at - first, size};
    size_t start = at - kBefore;
    while (start < at && IsWord(line[start - 1]) && IsWord(line[start])) ++start; // begins with a whole word
    if (start == at) start = at - kBefore;                                         // the match is far inside of one
    while ((static_cast<unsigned char>(line[start]) & 0xC0) == 0x80) --start;      // and never inside of a letter
    return {number, std::string(kCut).append(line.substr(start, kLongestLine)), kCut.size() + at - start, size};
}

void SearchFile(const Finder& finder, const std::string& text, FileMatches& found, size_t room) {
    int number = 0;
    for (size_t from = 0; from < text.size() && found.matches.size() < room;) {
        const size_t end = std::min(text.find('\n', from), text.size());
        std::string_view line(text.data() + from, end - from);
        from = end + 1;
        ++number;
        if (line.size() > kLongestLine * 25) continue; // a file that a program made, and not a person
        const auto [at, size] = finder.Find(line);
        if (!size) continue;
        found.matches.push_back(ShownPart(number, line, at, size));
    }
}

Results Search(const std::filesystem::path& folder, const std::vector<std::string>& files, const Query& query, const std::atomic<int>& newest, int number) {
    Results results;
    try {
        const Finder finder(query);
        for (const std::string& path : files) {
            if (newest != number) return results; // the person typed something else
            std::error_code problem;
            const std::filesystem::path file = folder / PathFrom(path);
            if (std::filesystem::file_size(file, problem) > kLargestFile || problem) continue;
            const std::string text = ReadFile(file);
            if (std::string_view(text).substr(0, 8000).contains('\0')) continue; // not text
            FileMatches found{path, {}};
            SearchFile(finder, text, found, kMostMatches - results.count);
            if (found.matches.empty()) continue;
            results.count += found.matches.size();
            results.files.push_back(std::move(found));
            if ((results.isCut = results.count >= kMostMatches)) break;
        }
    } catch (const std::regex_error&) {
        results.problem = "This is not a valid regular expression";
    }
    return results;
}

struct SearchState {
    Query query;
    Query searched;
    Results results;
    Later<Results> searching;
    double quietSince = 0;
    int version = -1;
    std::set<std::string> closed;
};

/// Counts the searches, so that one that is old stops by itself.
std::atomic<int> g_newest = 0;

void Follow(App& app, SearchState& state, const std::vector<std::string>& files) {
    if (std::optional<Results> found = state.searching.Take()) state.results = std::move(*found);
    const bool isOther = state.query != state.searched, isStale = state.version != GetFileList().Version() && !state.query.text.empty();
    if ((!isOther && !isStale) || ImGui::GetTime() - state.quietSince < kQuiet || !GetFileList().Version()) return;
    if (isOther) state.closed.clear();
    state.searched = state.query;
    state.version = GetFileList().Version();
    const int number = ++g_newest;
    state.searching.Drop();
    if (state.query.text.empty()) return void(state.results = {});
    state.searching.Start([folder = app.folder, files, query = state.query, number] { return Search(folder, files, query, g_newest, number); });
}

bool Toggle(const char* id, const char* image, const char* tooltip, bool& value) {
    const bool pressed = IconButton(id, image, tooltip, value);
    if (pressed) value = !value;
    return pressed;
}

/// One line of the list: a file, or a match in the file before it.
struct Line {
    const FileMatches* file;
    const Match* match;
};

void DrawLine(App& app, SearchState& state, const Line& line) {
    const float height = Px(metric::kRow);
    const ImVec2 from = ImGui::GetCursorScreenPos();
    const bool isPressed = ImGui::Selectable("##line", false, 0, {0, height});
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float y = from.y + (height - ImGui::GetFontSize()) * 0.5f, right = from.x + ImGui::GetContentRegionAvail().x;
    if (!line.match) {
        const FileMatches& file = *line.file;
        const bool isOpen = !state.closed.contains(file.path);
        const std::string name = file.path.substr(file.path.rfind('/') + 1), count = std::to_string(file.matches.size());
        const FileIcon image = IconOf(name);
        draw->AddText({from.x, y}, color::kMuted, isOpen ? icon::kChevronDown : icon::kChevronRight);
        draw->AddText({from.x + Px(metric::kTwistie), y}, image.tint, image.image);
        const float x = from.x + 2 * Px(metric::kTwistie), end = right - ImGui::CalcTextSize(count.c_str()).x - Px(metric::kMargin);
        draw->AddText({x, y}, color::kText, name.c_str());
        draw->PushClipRect(from, {end - Px(metric::kMargin), from.y + height}, true);
        if (file.path.size() > name.size()) draw->AddText({x + ImGui::CalcTextSize(name.c_str()).x + Px(metric::kMargin), y}, color::kFaint, file.path.substr(0, file.path.size() - name.size() - 1).c_str());
        draw->PopClipRect();
        draw->AddText({end, y}, color::kMuted, count.c_str());
        Tooltip(file.path.c_str());
        if (isPressed && !state.closed.erase(file.path)) state.closed.insert(file.path);
        return;
    }
    const Match& match = *line.match;
    NameItem(match.text);
    const float x = from.x + 2 * Px(metric::kTwistie);
    const std::string before = match.text.substr(0, match.from), found = match.text.substr(match.from, match.size), after = match.text.substr(std::min(match.text.size(), match.from + match.size));
    const float start = x + ImGui::CalcTextSize(before.c_str()).x, end = start + ImGui::CalcTextSize(found.c_str()).x;
    draw->AddRectFilled({start, y - 1}, {end, y + ImGui::GetFontSize() + 1}, IM_COL32(234, 92, 0, 85));
    draw->AddText({x, y}, color::kMuted, before.c_str());
    draw->AddText({start, y}, color::kText, found.c_str());
    draw->AddText({end, y}, color::kMuted, after.c_str());
    if (isPressed) app.OpenText(line.file->path, match.line);
}

} // namespace

void DrawSearch(App& app) {
    static SearchState state;
    if (!app.HasFolder()) return EmptyState(icon::kFolder, "No folder is open", "Open one to search in its files");
    const float buttons = 3 * Px(metric::kAction) + 3 * Px(metric::kGap);
    if (std::exchange(app.focusSearch, false)) ImGui::SetKeyboardFocusHere();
    if (SearchField("query", "Search", state.query.text, ImGui::GetContentRegionAvail().x - buttons)) state.quietSince = ImGui::GetTime();
    ImGui::SameLine();
    Toggle("case", "Aa", "Match Case", state.query.matchesCase);
    ImGui::SameLine();
    Toggle("word", icon::kWholeWord, "Match Whole Word", state.query.wholeWord);
    ImGui::SameLine();
    Toggle("regex", ".*", "Use Regular Expression", state.query.isRegex);

    Follow(app, state, GetFileList().Files(app));
    const Results& results = state.results;
    if (state.query.text.empty()) return;
    const std::string found = !results.problem.empty() ? results.problem
                            : results.count            ? std::format("{}{} results in {} files", results.count, results.isCut ? "+" : "", results.files.size())
                                                       : state.searching.IsWorking() || state.query != state.searched ? "Searching..." : "No results found";
    Tinted(found.c_str(), results.problem.empty() ? color::kMuted : color::kRed);
    NameItem(found);

    std::vector<Line> lines;
    for (const FileMatches& file : results.files) {
        lines.push_back({&file, nullptr});
        if (state.closed.contains(file.path)) continue;
        for (const Match& match : file.matches) lines.push_back({&file, &match});
    }
    ImGui::BeginChild("##results");
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(lines.size()), Px(metric::kRow));
    while (clipper.Step())
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            ImGui::PushID(i);
            DrawLine(app, state, lines[static_cast<size_t>(i)]);
            ImGui::PopID();
        }
    ImGui::PopStyleVar();
    ImGui::EndChild();
}

} // namespace next
