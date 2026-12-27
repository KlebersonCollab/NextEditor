#pragma once

namespace next {

class App;
class Host;

/// The file of the layout, where ImGui keeps the places of the panels, also gets the place of the window on the screens
/// and which blocks are open. The editor then opens as the person left it.

/// Reads the file. With `putsWindow` the window goes to where it was, before anybody sees it. Call once, before the first
/// frame and after ImGui knows the file.
void OpenLayout(Host& host, bool putsWindow);
/// Opens the blocks that were open the last time. Call when the editor of a project begins.
void OpenSavedBlocks(App& app);
/// Notices what the person changed, for the file. Call once per frame. `app` is null in the first screen.
void FollowLayout(const Host& host, const App* app);

} // namespace next
