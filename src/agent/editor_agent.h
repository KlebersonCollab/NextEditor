#pragma once
#include "app/editor.h"
#include <string>
#include <utility>

namespace next {

/// One conversation of the assistant as a tab of the workbench, with a panel of its own.
class AgentEditor : public Editor {
public:
    /// `tab` is the name of the tab, such as "agent:3".
    explicit AgentEditor(std::string tab) : m_tab(std::move(tab)) {}

    const char* Kind() const override { return "Agent"; }
    void Draw(App& app) override;
    bool CanSave() const override { return false; }

private:
    std::string m_tab;
};

} // namespace next
