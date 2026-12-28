#pragma once
#include "platform/later.h"
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace next {

/// One file in the state of the repository.
struct GitChange {
    bool operator==(const GitChange&) const = default;

    /// From the root of the repository, with "/".
    std::string path;
    /// Name before, for one that was renamed.
    std::string from;
    /// Letter of git: M, A, D, R, C, U for a conflict and ? for one that git does not know yet.
    char status = 'M';
    bool isStaged = false;
};

struct GitCommit {
    std::string hash;
    std::vector<std::string> parents;
    std::vector<std::string> refs;
    bool isHead = false;
    std::string subject;
    std::string author;
    std::string when;
};

struct GitState {
    bool operator==(const GitState&) const = default;

    /// Empty when the folder is in no repository.
    std::filesystem::path root;
    /// Name of the branch, or the start of the commit when there is none.
    std::string branch;
    /// Commits that only this side or only the other one has.
    int ahead = 0;
    int behind = 0;
    bool hasUpstream = false;
    std::vector<GitChange> changes;
    /// For each folder with changes inside, from the root with "/": the letter that it shows, U before M before ? and A.
    std::map<std::string, char, std::less<>> folders;
    /// What git ignores, from the root with "/": files, and folders that it ignores whole. Sorted.
    std::vector<std::string> ignored;
};

/// The repository of the open folder, through the program git. Nothing here waits: the work runs on other threads and
/// its result is taken by Update.
class Git {
public:
    void Open(const std::filesystem::path& folder);
    /// Looks at the repository again now and then. Call once per frame.
    void Update(double now);
    /// Looks again as soon as it can.
    void Refresh() { m_nextLook = 0; }

    bool IsRepository() const { return !m_state.root.empty(); }
    const GitState& State() const { return m_state; }
    /// Relative path from repository root using "/", or empty if outside.
    std::string RelativePath(const std::filesystem::path& file) const;
    /// Reads a blob at `spec` (e.g. "HEAD:src/main.cpp" or ":src/main.cpp"), nullopt if absent.
    static std::optional<std::string> ShowFile(const std::filesystem::path& root, const std::string& spec);
    /// The letter of a file by its whole path, 0 when it has no change.
    char StatusOf(const std::filesystem::path& file) const;
    /// What the explorer shows of a file or a folder by its whole path: the letter of its change, the strongest one
    /// inside a folder, ! for what git ignores, and 0 for nothing.
    char MarkOf(const std::filesystem::path& path) const;

    // Each one runs git and then looks again. Problem() says what went wrong with the last one.
    void Stage(const std::vector<std::string>& paths);
    void Unstage(const std::vector<std::string>& paths);
    /// Takes back the changes of these files. One that git does not know goes to the Recycle Bin by who calls this.
    void Discard(const std::vector<std::string>& paths);
    void Commit(const std::string& message);
    void SwitchBranch(const std::string& name);
    void CreateBranch(const std::string& name);
    void Pull();
    static std::vector<std::string> Branches(const std::filesystem::path& root);
    static std::vector<GitCommit> History(const std::filesystem::path& root, const std::string& path = "", int limit = 40);
    static std::vector<GitChange> CommitFiles(const std::filesystem::path& root, const std::string& hash);
    bool IsWorking() const { return m_action.IsWorking(); }
    const std::string& Problem() const { return m_problem; }

private:
    void Run(std::vector<std::string> arguments, std::string input = {});

    std::filesystem::path m_folder;
    GitState m_state;
    Later<GitState> m_looking;
    Later<std::string> m_action;
    std::string m_problem;
    double m_nextLook = 0;
};

} // namespace next
