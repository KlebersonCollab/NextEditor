#pragma once
#include "app/editor.h"
#include "app/history.h"
#include "settings/settings.h"
#include <optional>
#include <string>

namespace next {

/// Screen of settings, with the sections at the left. It is built from the list of declared settings, so a new one shows up
/// without a change here.
class SettingsEditor : public Editor {
public:
    explicit SettingsEditor(App&);

    const char* Kind() const override { return "Settings"; }
    void BeginFrame(App& app, float seconds) override;
    void Draw(App& app) override;

    const std::string* UndoLabel() const override { return m_history->UndoLabel(); }
    const std::string* RedoLabel() const override { return m_history->RedoLabel(); }
    void Undo(App&) override { m_history->Undo(); }
    void Redo(App&) override { m_history->Redo(); }
    /// Every change is written at once.
    bool CanSave() const override { return false; }
    std::string State() const override;

private:
    void DrawSections();
    void DrawList(App& app);
    void DrawHeader(App& app);
    void DrawSetting(App& app, const Setting& setting);
    void DrawControl(App& app, const Setting& setting);
    void DrawNumber(const Setting& setting);
    void DrawText(const Setting& setting);
    void DrawKeys(App& app, const Setting& setting);
    void DrawOrigin(const Setting& setting);
    bool IsShown(const Setting& setting) const;
    bool IsChanged(const Setting& setting) const { return GetSettings().Of(m_layer).contains(setting.id); }
    void Change(const Setting& setting, SettingValue value);
    void Reset(const Setting& setting);

    SettingLayer m_layer = SettingLayer::Editor;
    size_t m_section = 0;
    std::string m_filter;
    bool m_onlyChanged = false;
    /// Setting whose keys are being pressed now, empty when none is.
    std::string m_recording;
    /// Setting whose number is being typed, with what is typed until it ends.
    std::string m_typing;
    double m_typed = 0;
    std::string m_typedText;
    int m_shown = 0;
    int m_reloads = 0;
    std::optional<History<SettingLayers>> m_history;
};

} // namespace next
