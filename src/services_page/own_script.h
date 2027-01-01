#pragma once
#include "platform/json_text.h"
#include "platform/later.h"
#include <filesystem>
#include <memory>
#include <string>

namespace next {

class App;

/// The part of the page AI Services where the person names the script of theirs that makes 3D models on this computer. The host keeps
/// what they wrote, and takes it only after a press of this box. See docs/specs/remote-machines.md.
class OwnScript {
public:
    /// `known` is what the host has: the script, or null.
    void Draw(App& app, const Json& known);
    /// If this is the number of the last press. It is used up then.
    bool TakePress(const std::string& number);
    /// What is on the screen, for a check.
    Json State() const;

    /// A program drives this window with steps, and the settings or the accounts are of the person. Then it only shows what is there.
    bool isDriven = false;

private:
    /// What the host said to the last press. The page may be closed by then.
    struct Said {
        /// Of the button, while the host did not ask for it.
        std::string press;
        bool isWaiting = false;
        /// The host took what the form has, so the form can go.
        bool isKept = false;
        std::string problem;
    };
    /// What the person types, as text until they keep it.
    struct Form {
        std::string name = {}, program = {}, folder = {}, arguments = {}, gives = {};
        int from = 0, to = 99, minutes = 60;
    };

    void Open(const Json& known);
    /// Without an entry it is turned off.
    void Tell(App& app, Json entry);
    void DrawForm(App& app);
    void DrawNamed(App& app, const Json& known, bool canAsk);
    Json Written() const;

    std::shared_ptr<Said> m_said = std::make_shared<Said>();
    bool m_isOpen = false;
    Form m_form;
    Later<std::filesystem::path> m_program, m_folder;
};

} // namespace next
