#pragma once
#include "platform/json_text.h"
#include <memory>
#include <string>

namespace next {

class App;

/// The part of the page AI Services that lets the programs of a project ask at the address of the host. The token is made here after
/// a press of the person, goes to the host sealed and to the clipboard, and is never on the screen.
class ProgramAccess {
public:
    /// `known` is what the host says of the address: {"address", "problem", "projects"}.
    void Draw(App& app, const Json& known);
    /// If this is the number of the last press. It is used up then.
    bool TakePress(const std::string& number);
    /// What is on the screen, for a check. Never the token.
    Json State() const;
    /// Steps stand for the person and their accounts are at stake, so nothing is pressed.
    bool isDriven = false;

private:
    /// What the host said to the last press. The page may be closed by then.
    struct Said {
        /// Of the button, while the host did not ask for it.
        std::string press;
        bool isWaiting = false;
        bool isCopied = false;
        std::string problem;
    };

    void GiveToken(App& app, const std::string& folder);
    void TakeBack(App& app, const std::string& folder);
    void DrawUse(const std::string& address) const;

    std::shared_ptr<Said> m_said = std::make_shared<Said>();
};

} // namespace next
