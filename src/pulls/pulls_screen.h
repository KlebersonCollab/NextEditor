#pragma once
#include "agent/diff.h"
#include "agent/markdown.h"
#include "agent/text_page.h"
#include "app/editor.h"
#include "platform/later.h"
#include "pulls/forge.h"
#include <string>
#include <string_view>
#include <vector>

namespace next {

/// The list of the pull requests, in the side bar.
void DrawPulls(App& app);

/// A file in the changes of a pull request.
struct ChangedFile {
    std::string path;
    /// Another path that it had before, empty when it is the same.
    std::string from;
    std::vector<DiffLine> lines;
};
/// The files of a diff in the form of git.
std::vector<ChangedFile> FilesOf(std::string_view diff);

/// The page of one pull request.
class PullPage : public Editor {
public:
    explicit PullPage(std::string key) : m_key(std::move(key)) {}
    const char* Kind() const override { return "Pull request"; }
    void Draw(App& app) override;
    bool CanSave() const override { return false; }
    std::string State() const override;

private:
    void DrawHead(App& app, const PullRequest& pull);

    std::string m_key;
    /// The commit whose content is here or is being read.
    std::string m_commit;
    Later<PullContent> m_reading;
    PullContent m_content;
    std::vector<MarkBlock> m_body;
    std::vector<ChangedFile> m_files;
    TextPage m_page;
};

/// The page where the person chooses the repositories.
class RepositoriesPage : public Editor {
public:
    const char* Kind() const override { return "Page"; }
    void Draw(App& app) override;
    bool CanSave() const override { return false; }

private:
    Later<ForgeRepositories> m_reading;
    ForgeRepositories m_known;
    std::string m_search;
    bool m_hasAsked = false;
};

} // namespace next
