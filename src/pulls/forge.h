#pragma once
#include "platform/json_text.h"
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace next {

/// The official programs of GitHub and GitLab, with the logins of the person. The editor asks through them and never sees a token.
struct ForgePrograms {
    /// No server is asked.
    bool isOff = false;
    /// A script in Python that stands for both, for the checks.
    std::filesystem::path script;
};

/// A repository of GitHub or a project of GitLab.
struct ForgeRepository {
    ForgeRepository() = default;
    ForgeRepository(bool isOnGitLab, std::string server, std::string name) : isGitLab(isOnGitLab), host(std::move(server)), path(std::move(name)) {}
    bool operator==(const ForgeRepository&) const = default;

    bool isGitLab = false;
    std::string host;
    /// "owner/name", in GitLab with all its groups.
    std::string path;

    std::string Key() const { return host + "/" + path; }
};

enum class PullChecks { None, Running, Green, Red };

/// A pull request, or a merge request of GitLab, as its server told it.
struct PullRequest {
    ForgeRepository repository;
    int number = 0;
    std::string title;
    std::string url;
    std::string author;
    std::string branch;
    std::string target;
    /// The last commit of its branch.
    std::string commit;
    std::string updated;
    PullChecks checks = PullChecks::None;
    /// If it can be merged, in the word of the server and in lower case, such as "clean" or "not_approved".
    std::string merge;

    /// What tells it apart from all the others, such as "github.com/owner/name#12".
    std::string Key() const { return repository.Key() + "#" + std::to_string(number); }
};

/// What the servers said about the chosen repositories.
struct ForgeNews {
    /// Those that were asked about.
    std::vector<ForgeRepository> repositories;
    /// Open and not a draft, those that changed last first.
    std::vector<PullRequest> pulls;
    /// Why a repository could not be read, by its key.
    std::map<std::string, std::string> problems;
    /// When GitHub may be asked again, in seconds since 1970. 0 when there is enough left of its limit.
    int64_t restsUntil = 0;
};

/// What the person can choose from, and what is missing, for people.
struct ForgeRepositories {
    std::vector<ForgeRepository> all;
    std::vector<std::string> problems;
};

/// The text and the changes of one, read when its page opens.
struct PullContent {
    PullRequest pull;
    std::string body;
    std::string diff;
    /// Where the changes begin, in GitLab. A comment on a line needs both.
    std::string base;
    std::string start;
    /// Empty when it was read.
    std::string problem;
    /// Why the diff is not all of what changed, empty when it is.
    std::string missing;
};

/// A comment about a line, as a server takes it.
struct PullComment {
    std::string file;
    /// The path that the file had before.
    std::string from;
    /// In the new file, and in the old one when the line did not change. Without a line it is about the whole.
    int line = 0;
    int before = 0;
    std::string text;
};
/// How many of them are there, the first ones, and why the others are not. `isUnsure` is when the next one may be there too.
struct SentComments {
    size_t count = 0;
    std::string problem;
    bool isUnsure = false;
};

// These ask the servers and wait for them, so they are never called on the thread of the window.
ForgeNews ReadPulls(const ForgePrograms& programs, const std::vector<ForgeRepository>& repositories);
ForgeRepositories ReadRepositories(const ForgePrograms& programs);
/// The content of one commit: the commit is read again after the changes, and all of it again when it is another one then.
PullContent ReadPull(const ForgePrograms& programs, const PullRequest& pull);
/// All the files of a commit as a .zip, empty when they are too many or do not come.
std::string ReadArchive(const ForgePrograms& programs, const ForgeRepository& repository, const std::string& commit);
/// Writes them in the name of the person, on the commit of `content`. GitHub takes all of them at once, and GitLab one by one.
SentComments SendComments(const ForgePrograms& programs, const PullContent& content, const std::vector<PullComment>& comments);

Json ToJson(const ForgeRepository& repository);
ForgeRepository RepositoryFrom(const Json& json);
Json ToJson(const PullRequest& pull);
PullRequest PullFrom(const Json& json);

} // namespace next
