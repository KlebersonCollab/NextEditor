#if !defined(_WIN32)

#include "storage/folders.h"
#include "platform/files.h"
#include <format>

namespace next {

std::vector<StorageRow> FindStorage(const StorageScope& scope, const std::atomic<bool>& isStopped) {
    std::vector<StorageRow> rows;
    if (scope.project.empty()) return rows;
    for (const FolderIn& entry : FoldersIn(scope.project)) {
        if (isStopped) break;
        const std::string name = PathText(entry.name);
        if (name != "build" && name != "zig-out" && name != ".zig-cache" && name != "node_modules" && name != "target") continue;
        StorageRow row;
        row.kind = entry.isLink ? StorageKind::Moved : StorageKind::Folder;
        row.name = name;
        row.place = scope.project / entry.name;
        row.files = entry.isLink ? TargetOf(row.place) : row.place;
        rows.push_back(std::move(row));
    }
    return rows;
}

void LookAtStorage(const StorageScope& scope, StorageRow& row, const std::atomic<bool>& isStopped) {
    row.size = LookInside(row.files, isStopped);
    JudgeStorage(scope, row);
}

void JudgeStorage(const StorageScope& scope, StorageRow& row) {
    if (row.size.hasRepository) row.noClean = "Contains a git repository";
    if (scope.builds.empty() && row.kind == StorageKind::Folder) row.noMove = "No builds folder configured";
}

std::string StorageText(uint64_t bytes) {
    if (bytes < 1024) return std::format("{} B", bytes);
    if (bytes < 1024 * 1024) return std::format("{:.1f} KB", static_cast<double>(bytes) / 1024.0);
    if (bytes < 1024ull * 1024 * 1024) return std::format("{:.1f} MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    return std::format("{:.2f} GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
}

StorageResult MoveStorage(const StorageScope& /*scope*/, StorageRow /*row*/, StorageWork& /*work*/) {
    return {false, "Moving build folders is not implemented on Linux yet"};
}

StorageResult CleanStorage(const StorageScope& scope, StorageRow row, StorageWork& work) {
    JudgeStorage(scope, row);
    if (!row.noClean.empty()) return {false, row.noClean};
    work.step = StorageStep::Delete;
    const std::string err = DeleteInside(row.files, work.copy.isStopped, work.deleted);
    return {err.empty(), err};
}

StorageResult PutStorageBack(const StorageScope& /*scope*/, StorageRow /*row*/) {
    return {false, "Not implemented on Linux yet"};
}

} // namespace next

#endif
