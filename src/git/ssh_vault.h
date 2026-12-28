#pragma once
#include "platform/later.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace next {

class App;

/// The passphrases of SSH keys, typed once and kept for some hours, so that git push, pull and fetch work without asking
/// again: in the Source Control, in the terminal and in the Bash of the agents. Every program that the editor starts gets
/// nextaskpass.exe as SSH_ASKPASS, which asks the editor through a pipe. What is kept serves all the windows and stays after a
/// restart, in one file that Windows encrypts for this user and that is deleted when the time is over. A passphrase goes from
/// the editor only to ssh: never to a log, an agent or a file that is not encrypted.
class SshVault {
public:
    SshVault();
    ~SshVault();
    SshVault(const SshVault&) = delete;
    SshVault& operator=(const SshVault&) = delete;

    /// Opens the pipe and gives its address to the programs that the editor starts from now on.
    void Open(App& app);
    /// Writes to the log what happened on the pipe and in the other windows. Call once per frame.
    void Update(App& app);
    /// The question to the person: a passphrase, or another question of ssh.
    void DrawQuestion(App& app);

    /// Asks the person for the passphrase of a key, before ssh needs it.
    void AskToUnlock();
    /// Forgets every passphrase now, in all the windows.
    void Lock(App& app);
    bool IsOpen() const;
    bool IsUnlocked() const;
    /// Seconds since 1970 when the last passphrase is forgotten, 0 when none is kept.
    int64_t Expires() const;
    /// The person has a question of ssh to answer.
    bool IsAsking() const;
    /// For the checks: what is kept and asked, as JSON fields.
    std::string State() const;

    /// What the thread of the pipe and the window share, and one question of ssh. Only ssh_vault.cpp knows them.
    struct Shared;
    struct Question;

private:
    /// What the person types, in memory that is cleared after.
    using Typed = std::array<char, 1024>;

    /// Takes what the person typed. Returns true when the question is answered now, false when ssh-keygen checks it first.
    bool Send();
    void Answer(bool isSent);
    /// Clears what was typed and lets the next question come.
    void Finish();

    std::shared_ptr<Shared> m_shared;
    /// The question on the screen, with what the person types.
    std::shared_ptr<Question> m_question;
    std::unique_ptr<Typed> m_typed;
    /// Keys that the person can unlock before ssh asks, and the one chosen.
    std::vector<std::filesystem::path> m_keys;
    size_t m_chosen = 0;
    /// The check of a typed passphrase with ssh-keygen: true when it opens the key.
    Later<bool> m_checking;
    std::string m_problem;
    /// The field of the passphrase, whose text ImGui keeps.
    unsigned m_field = 0;
    bool m_takesFocus = false;
};

} // namespace next
