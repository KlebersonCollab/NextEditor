#include "agent/editor_agent.h"
#include "app/app.h"

namespace next {

void AgentEditor::Draw(App& app) { app.chat.Draw(app, m_tab); }

} // namespace next
