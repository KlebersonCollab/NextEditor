#pragma once
#include "agent/diff.h"
#include "app/editor.h"
#include "git/git.h"
#include "platform/later.h"
#include <string>
#include <string_view>
#include <vector>

namespace next {

inline constexpr std::string_view kDiffDocument = "diff:";
inline constexpr std::string_view kDiffStagedPrefix = "staged:";
inline constexpr std::string_view kDiffCommitPrefix = "commit:";

/// Side-by-side and inline git diff viewer for a modified file.
class DiffEditor : public Editor {
public:
    DiffEditor(App& app, std::string path, bool isStaged, std::string commitHash = {});

    const char* Kind() const override { return "Diff"; }
    void BeginFrame(App& app, float seconds) override;
    void Draw(App& app) override;
    bool CanSave() const override { return false; }
    std::string Status() const override;
    std::string State() const override;

private:
    struct LoadedDiff {
        std::string leftLabel;
        std::string rightLabel;
        std::vector<DiffLine> lines;
        std::vector<GitCommit> history;
        int added = 0;
        int removed = 0;
    };

    void Reload(App& app);
    void DrawHeader(App& app);
    void DrawSideBySide();
    void DrawInline();
    void DrawFileHistory();

    std::string m_path;
    bool m_isStaged = false;
    std::string m_commitHash;
    bool m_isSideBySide = true;
    bool m_showHistory = false;
    Later<LoadedDiff> m_loading;
    LoadedDiff m_loaded;
    bool m_hasLoaded = false;
    int m_seenChangesRevision = -1;
};

} // namespace next
