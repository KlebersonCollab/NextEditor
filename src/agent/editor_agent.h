#pragma once
#include "app/editor.h"

namespace next {

/// The assistant in the middle of the window, as a document. While it is open there, the panel at the side is not drawn.
class AgentEditor : public Editor {
public:
    explicit AgentEditor(App&) {}

    const char* Kind() const override { return "Agent"; }
    bool HasRight() const override { return false; }
    void BuildLayout(ImGuiID space, ImVec2 size) override;
    void Draw(App& app) override;
    bool CanSave() const override { return false; }
};

/// Name of its document.
inline constexpr const char* kAgentDocument = "Agent";

} // namespace next
