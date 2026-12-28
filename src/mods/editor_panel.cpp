#include "mods/editor_panel.h"
#include "app/app.h"

namespace next {

void PanelEditor::Draw(App& app) { app.mods.DrawTab(app, m_tab); }

} // namespace next
