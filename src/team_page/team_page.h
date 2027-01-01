#pragma once
#include "app/editor.h"
#include "platform/json_text.h"
#include <imgui.h>
#include <string>
#include <vector>

namespace next {

/// The page of the network of a team: make one or enter one, let somebody in, and take somebody out. All of it comes from the host by
/// `app.team`. See docs/specs/team-network.md.
class TeamPage : public Editor {
public:
    const char* Kind() const override { return "Page"; }
    void Draw(App& app) override;
    bool CanSave() const override { return false; }
    std::string State() const override;

private:
    /// A text on the page, which the state for a check has too.
    void Line(const std::string& text, ImU32 tint);
    void Title(const char* text);
    void DrawState(App& app, const Json& board);
    void DrawNote(App& app, const Json& note);
    void DrawNone(App& app);
    void DrawMaking(App& app, const Json& board);
    void DrawKnocking(App& app, const Json& board);
    void DrawMember(App& app, const Json& board);
    void DrawKnocks(App& app, const Json& board);
    void DrawPerson(App& app, const Json& board, const Json& person);
    void DrawPc(App& app, const Json& person, const Json& pc, bool canTakeOut);
    /// Ends the network for this PC without a question: there is nothing yet that could be lost.
    void DrawStop(App& app, const char* label);

    std::string m_name, m_server;
    /// Who knocks and who is there, and since when: a button that moved under the mouse is no answer.
    std::string m_rows;
    double m_movedAt = 0;
    std::vector<std::string> m_lines;
    Json m_desk;
};

} // namespace next
