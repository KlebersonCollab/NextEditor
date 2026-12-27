#pragma once

namespace next {

class App;

/// The bars at the top and at the bottom of the window. Each one takes its height from the work area of the window.
void DrawTitleBar(App& app);
void DrawStatusBar(App& app);
/// The page of a window without open tabs: recent folders and the keys to begin with.
void DrawStartPage(App& app);

} // namespace next
