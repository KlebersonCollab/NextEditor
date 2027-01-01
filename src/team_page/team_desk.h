#pragma once
#include "team_page/team_secrets.h"
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace next {

/// The name of the window with the question, which no agent touches.
inline constexpr const char* kTeamQuestion = "##teamQuestion";
inline constexpr std::string_view kTeamDocument = "Team";
/// Why no button counts while `remote.enabled` is off.
inline constexpr const char* kTeamNeedsRemote = "This needs the setting \"Let other programs control the editor\". With it off, NextEditor cannot make sure that it was you who pressed the button.";

/// Something that is asked once more before it is done.
struct TeamQuestion {
    std::string text, detail;
    const char* icon = "";
    const char* yes = "";
    const char* operation = "";
    Json parameters = Json::object();
    /// Gets the answer of the host when it is no error.
    std::function<void(const Json& answer)> then = {};
};

/// The network of the team in this window: what the host says of it, for the page and the bar, and what the person presses. Each press
/// has a number that counts once, by which the host knows that the person pressed and no program did. See docs/specs/team-network.md.
class TeamDesk {
public:
    /// News, the question and the boxes, once in each frame.
    void Draw(App& app);
    /// What the host said last: an object, empty before the first answer.
    const Json& Board() const { return m_known->board; }
    /// If this is the number of the last press. It is used up then.
    bool TakePress(const std::string& number);
    /// A password or a code is on the screen.
    bool HasSecretOpen() const { return secrets.IsOpen(); }
    /// The page was drawn in the last frame, or its question is there: the names of other people can be read.
    bool IsOnScreen() const;
    /// What is on the screen, for a check. No password and no code.
    Json State() const;
    /// Steps stand for the person and their accounts are at stake, so nothing is pressed.
    bool isDriven = false;

    // ─── For the page, the boxes and the bar ─────────────────────────────
    void NoteDrawn();
    /// A button counts: a person presses it, and the host can make sure of that.
    bool MayPress() const;
    bool IsWaiting() const { return m_said->isWaiting; }
    const std::string& Problem() const { return m_said->problem; }
    /// Why there is no board, empty while nobody knows.
    const std::string& BoardProblem() const { return m_known->problem; }
    void Say(const std::string& problem);
    using Reply = std::function<void(const Json& answer)>;
    /// Gives the host what the person pressed. `then` gets the answer when it is no error. False when it did not go.
    bool Press(App& app, const char* operation, Json parameters = Json::object(), Reply then = {});
    /// The same, for what changes nothing at the network.
    void Tell(App& app, const char* operation);
    void Ask(TeamQuestion question);
    /// What the bar at the bottom says, without a name. Empty when nothing matters.
    std::string BarText() const;

    TeamSecrets secrets;

private:
    struct Known {
        Json board = Json::object();
        bool isAsking = false;
        double nextTry = 0;
        std::string problem;
    };
    struct Said {
        /// Of the button, while the host did not ask for it.
        std::string press;
        bool isWaiting = false;
        std::string problem;
    };

    void Refresh(App& app);
    void DrawQuestion(App& app);

    /// An answer may come after the next press, and then it counts for nothing.
    std::shared_ptr<Known> m_known = std::make_shared<Known>();
    std::shared_ptr<Said> m_said = std::make_shared<Said>();
    std::optional<TeamQuestion> m_question;
    double m_askedAt = 0;
    int m_drawnIn = -2;
};

} // namespace next
