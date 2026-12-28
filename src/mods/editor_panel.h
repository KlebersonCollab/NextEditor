#pragma once
#include "app/editor.h"
#include <string>
#include <utility>

namespace next {

/// One panel of a mod as a tab of the workbench.
class PanelEditor : public Editor {
public:
    /// `tab` is the name of the tab, such as "mod:tools/My panel".
    explicit PanelEditor(std::string tab) : m_tab(std::move(tab)) {}

    const char* Kind() const override { return "Panel"; }
    void Draw(App& app) override;
    bool CanSave() const override { return false; }

private:
    std::string m_tab;
};

} // namespace next
