#pragma once
#include "lsp/client.h"
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace next {

class App;
class CodeEditor;
struct CodeQuestion;
struct ServerPlace;

/// The language servers of the open folder: which of them run, the files that they get, and what they find. The rules are in
/// docs/specs/language-servers.md.
class LanguageServers {
public:
    /// Why a server does not run, for the Problems tab.
    struct Notice {
        std::string text;
        /// The person can change it with the question of trust.
        bool isTrust = false;
    };

    LanguageServers();
    ~LanguageServers();

    /// In every frame. Costs one look at a setting while they are off.
    void Update(App& app);
    /// Ends all of them and starts again, also the ones that fell too often.
    void Restart();
    void FileSaved(const std::string& path);
    std::vector<Notice> Notices() const;
    /// Of the servers that somebody needed, for the tests: name, stage, process, files.
    std::string State() const;

private:
    struct Kind;
    struct File;
    struct Server;

    void Follow(App& app, Server& server, double now);
    void Begin(App& app, Server& server, double now);
    void Send(App& app, Server& server, double now);
    static void SendText(LanguageClient& client, File& file, const CodeEditor& code);
    /// Takes what the views want to know to the server, with the text of now.
    void Ask(App& app, Server& server);
    static void Ask(App& app, Server& server, File& file, const CodeQuestion& question);
    void Take(App& app, Server& server);
    void Ended(App& app, Server& server, double now);
    void StopAll();

    std::vector<std::unique_ptr<Server>> m_servers;
};

} // namespace next
