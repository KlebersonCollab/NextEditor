// Works on the folders of invented projects without the editor: storage/folders.cpp. Built by tests/test_storage_folders.py.
//   probe <project> <temporary> <builds> <more, with commas> list
//   probe <project> <temporary> <builds> <more, with commas> move|clean|back <kind>:<name> [<step> <what happens there>]
#include "platform/files.h"
#include "platform/move_files.h"
#include "platform/process.h"
#include "storage/folders.h"
#include <array>
#include <cstdio>
#include <json.hpp>
#include <ranges>
#include <windows.h>

using namespace next;

namespace {

constexpr std::array kKinds = {"folder", "moved", "interrupted", "old", "rest", "cache", "shared"};
constexpr std::array kSteps = {"look", "copy", "compare", "aside", "link", "check", "delete"};

/// "stop", "end", "lock <file>", "write <file>", "make <folder>", "swap <folder>;<target>".
void Happen(const std::string& what, StorageWork& work) {
    const size_t space = what.find(' ');
    const std::string deed = what.substr(0, space), name = space == std::string::npos ? "" : what.substr(space + 1);
    if (deed == "stop") work.copy.isStopped = true;
    if (deed == "end") ExitProcess(7);
    if (deed == "lock") CreateFileW(PathFrom(name).c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr); // until this program ends
    if (deed == "write") WriteWhole(PathFrom(name), "written meanwhile");
    if (deed == "make") std::filesystem::create_directories(PathFrom(name) / "inside");
    if (deed == "swap") {
        const std::filesystem::path folder = PathFrom(name.substr(0, name.find(';')));
        std::filesystem::rename(folder, folder.wstring() + L"-away");
        MakeJunction(folder, PathFrom(name.substr(name.find(';') + 1)));
    }
}

} // namespace

int wmain(int count, wchar_t** words) {
    const auto text = [&](int i) { return i < count ? PathText(words[i]) : std::string(); };
    StorageScope scope{words[1], words[2], words[3], {}};
    for (const auto part : text(4) | std::views::split(',')) scope.more.emplace_back(part.begin(), part.end());
    if (text(5) == "delete") return DeleteOnDisk(words[6]) ? 0 : 1;
    StorageWork work;
    std::vector<StorageRow> rows = FindStorage(scope, work.copy.isStopped);
    nlohmann::json said = nlohmann::json::array();
    if (text(5) == "list") {
        for (StorageRow& row : rows) {
            LookAtStorage(scope, row, work.copy.isStopped);
            said.push_back({{"kind", kKinds[static_cast<size_t>(row.kind)]}, {"name", row.name}, {"place", PathText(row.place)}, {"files", PathText(row.files)}, {"bytes", row.size.bytes},
                            {"count", row.size.files}, {"newest", row.size.newest}, {"noMove", row.noMove}, {"noClean", row.noClean}, {"noBack", row.noBack}});
        }
    } else {
        const auto row = std::ranges::find_if(rows, [&](const StorageRow& each) { return kKinds[static_cast<size_t>(each.kind)] + (":" + each.name) == text(6); });
        if (row == rows.end()) return 3;
        nlohmann::json steps = nlohmann::json::array();
        work.onStep = [&](StorageStep step) {
            const std::string name = kSteps[static_cast<size_t>(step)];
            steps.push_back(name);
            for (int i = 7; i + 1 < count; i += 2)
                if (name == text(i)) Happen(text(i + 1), work);
        };
        const StorageResult result = text(5) == "move" ? MoveStorage(scope, *row, work) : text(5) == "clean" ? CleanStorage(scope, *row, work) : PutStorageBack(scope, *row);
        said = {{"done", result.isDone}, {"problem", result.problem}, {"steps", steps}, {"copied", work.copy.bytes.load()}, {"deleted", work.deleted.load()}};
    }
    std::puts(said.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace).c_str());
}
