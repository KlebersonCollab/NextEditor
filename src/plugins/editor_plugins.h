#pragma once
#include "app/editor.h"
#include "plugins/add_plugin.h"
#include "plugins/new_plugin.h"
#include <string>

namespace next {

struct Plugin;

/// Tab with the official plugins, read from the repositories of UzmiGames, and with those that the person added.
class PluginsEditor : public Editor {
public:
    explicit PluginsEditor(App&) {}

    const char* Kind() const override { return "Plugins"; }
    void BuildLayout(ImGuiID space, ImVec2 size) override;
    void Draw(App& app) override;
    bool CanSave() const override { return false; }
    std::string State() const override;

private:
    void DrawList(App& app);
    void DrawGroup(App& app, bool official);
    void DrawRow(App& app, Plugin& plugin);
    void DrawDetails(App& app);

    /// Asks before the folder of a plugin leaves the project.
    void DrawRemoval(App& app);

    AddPlugin m_add;
    NewPlugin m_new;
    /// Id of the one that the person wants to remove.
    std::string m_removing;
    std::string m_filter;
    std::string m_selected;
};

} // namespace next
