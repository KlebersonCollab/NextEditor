#pragma once
#include "platform/json_text.h"
#include <array>
#include <memory>
#include <string>

namespace next {

class App;
struct Wiped;

/// The boxes of the page Team with something that nobody else sees: the password of the server and the code of a team, which the
/// person types, and the code for a new member, which they give to somebody. What is typed is sealed here for this user, and only then
/// goes to the host. What is shown comes sealed. None of it goes to a log, a file, an agent or the state for a check.
class TeamSecrets {
public:
    TeamSecrets();
    ~TeamSecrets();
    TeamSecrets(const TeamSecrets&) = delete;
    TeamSecrets& operator=(const TeamSecrets&) = delete;

    void AskPassword(App& app, std::string server, std::string name);
    void AskCode(App& app, std::string name);
    /// The code that counts now, or a new one when there is none.
    void ShowCode(App& app);

    bool IsOpen() const { return m_box != Box::None; }
    /// The title of the box, empty when there is none.
    std::string Title() const;
    void Draw(App& app);

private:
    enum class Box { None, Password, Code, Show };
    using Typed = std::array<char, 1024>;

    void Open(App& app, Box box);
    void Close(App& app);
    /// Clears what was typed, also what the field keeps.
    void Wipe();
    /// Clears the code on the screen.
    void Hide();
    void Send(App& app);
    void TakeCode(App& app);
    void MakeCode(App& app);
    /// They return true when the box has done its work.
    bool DrawTyped(App& app);
    bool DrawShown(App& app);

    Box m_box = Box::None;
    std::string m_server, m_name;
    std::unique_ptr<Typed> m_typed;
    /// The code on the screen. The box may be closed when it comes.
    std::shared_ptr<Wiped> m_shown;
    /// The board has said that this code counts, so when it says so no more, the code is over.
    bool m_counts = false;
    bool m_isCopied = false;
    /// The host did what was pressed, so the box has no more to do.
    bool m_isDone = false;
    /// What the board said when the text was sent.
    std::string m_stateBefore;
    /// The field, whose text ImGui keeps.
    unsigned m_field = 0;
    bool m_takesFocus = false;
};

} // namespace next
