#include "ui/file_list.h"
#include "app/app.h"
#include "platform/files.h"
#include "platform/process.h"
#include <algorithm>
#include <imgui.h>

namespace next {
namespace {

namespace fs = std::filesystem;

constexpr double kReadAgain = 10;
constexpr size_t kMostFiles = 200'000;
constexpr std::string_view kSkipped[] = {".git", ".svn", ".hg", "node_modules", "__pycache__", ".zig-cache", "zig-out", "target", ".venv", ".vs"};

std::vector<std::string> FromGit(const fs::path& folder) {
    std::vector<std::string> files;
    const fs::path git = FindGit();
    if (git.empty()) return files;
    const ProgramResult answer = RunProgram(git, {"-c", "core.quotepath=off", "ls-files", "-z", "--cached", "--others", "--exclude-standard", "--deduplicate"}, folder);
    if (answer.code != 0) return files;
    for (size_t from = 0; from < answer.output.size() && files.size() < kMostFiles;) {
        const size_t to = std::min(answer.output.find('\0', from), answer.output.size());
        files.push_back(answer.output.substr(from, to - from));
        from = to + 1;
    }
    std::error_code problem;
    std::erase_if(files, [&](const std::string& file) { return !fs::is_regular_file(folder / PathFrom(file), problem); }); // deleted ones and submodules
    return files;
}

std::vector<std::string> FromFolder(const fs::path& folder) {
    std::vector<std::string> files;
    std::error_code problem;
    for (fs::recursive_directory_iterator item(folder, fs::directory_options::skip_permission_denied, problem), end; !problem && item != end && files.size() < kMostFiles; item.increment(problem)) {
        std::error_code unknown;
        if (item->is_directory(unknown) && std::ranges::contains(kSkipped, PathText(item->path().filename()))) item.disable_recursion_pending();
        else if (item->is_regular_file(unknown)) files.push_back(PathText(item->path().lexically_relative(folder)));
    }
    return files;
}

} // namespace

const std::vector<std::string>& FileList::Files(const App& app) {
    if (std::optional<std::vector<std::string>> read = m_reading.Take()) {
        if (*read != m_files || m_versionListed != m_version) ++m_listed;
        m_files = std::move(*read);
        m_versionListed = m_version;
    }
    const double now = ImGui::GetTime();
    if (app.HasFolder() && !m_reading.IsWorking() && (now >= m_nextRead || m_version != app.FilesVersion())) {
        m_nextRead = now + kReadAgain;
        m_version = app.FilesVersion();
        m_reading.Start([folder = app.folder] {
            std::vector<std::string> files = FromGit(folder);
            if (files.empty()) files = FromFolder(folder);
            std::ranges::sort(files);
            return files;
        });
    }
    return m_files;
}

FileList& GetFileList() {
    static FileList list;
    return list;
}

} // namespace next
