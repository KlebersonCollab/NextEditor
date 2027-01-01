#pragma once
#include <imgui.h>
#include <string>

namespace next {

class App;

/// What a shared project says of a file or folder in the explorer. No names of people: agents see the explorer.
struct AssetMark {
    const char* icon = "";
    /// Of the theme, which can change.
    const ImU32* tint = nullptr;
    const char* hint = "";
};

/// Once in each frame of the explorer, before its rows. It also says when a download that began there did nothing.
void BeginAssetMarks(App& app);
/// The mark of a path of this folder, null when nothing of it waits for the person. A folder has the gravest of what is inside.
const AssetMark* AssetMarkOf(App& app, const std::string& path, bool isFolder);
/// The entry Download at the end of the menu of a row, when there is something to download.
void DrawAssetEntry(App& app, const std::string& path, bool isFolder);

} // namespace next
