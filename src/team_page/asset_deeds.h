#pragma once
#include "team_page/asset_list.h"

namespace next {

class App;

/// The buttons of a line on which the person has to decide, in one row at the cursor. Those without place are in its menu.
void DrawDeeds(App& app, const AssetLine& line, float width, bool isOn);
/// A right click or the button "..." opens the menu of a line.
void OpenDeedMenu(App& app, const AssetLine& line);
/// That menu, once in each frame. It closes when its line is not any more what it was.
void DrawDeedMenu(App& app);

} // namespace next
