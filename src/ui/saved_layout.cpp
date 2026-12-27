#include "ui/saved_layout.h"
#include "app/app.h"
#include "platform/host.h"
#include <cstdio>
#include <imgui.h>
#include <imgui_internal.h>
#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace next {
namespace {

constexpr const char* kKind = "Editor";
constexpr const char* kWindow = "Window";
constexpr const char* kBlocks = "Blocks";
constexpr const char* kFolders = "Folders";
constexpr std::string_view kOpen = "Open=";

struct SavedLayout {
    std::optional<WindowPlace> window;
    std::optional<Panels> blocks;
    /// Of the content browser.
    std::set<std::string> openFolders;
    bool operator==(const SavedLayout&) const = default;
};
SavedLayout g_read;
SavedLayout g_now;

void* OpenSection(ImGuiContext*, ImGuiSettingsHandler*, const char* name) {
    if (std::string_view(name) == kWindow) return &g_read.window.emplace();
    if (std::string_view(name) == kBlocks) return &g_read.blocks.emplace();
    if (std::string_view(name) == kFolders) return &g_read.openFolders;
    return nullptr;
}

void ReadLine(ImGuiContext*, ImGuiSettingsHandler*, void* section, const char* line) {
    if (g_read.window && section == &*g_read.window) {
        WindowPlace& place = *g_read.window;
        int isMaximized = 0;
        if (std::sscanf(line, "Place=%d,%d,%d,%d", &place.left, &place.top, &place.right, &place.bottom) != 4 && std::sscanf(line, "Maximized=%d", &isMaximized) == 1) place.isMaximized = isMaximized != 0;
    } else if (section == &g_read.openFolders) {
        if (const std::string_view text = line; text.starts_with(kOpen)) g_read.openFolders.emplace(text.substr(kOpen.size()));
    } else if (g_read.blocks) {
        int side = 1, bottom = 1, right = 1, agent = 0, view = 0, place = 0;
        if (std::sscanf(line, "Side=%d Bottom=%d Right=%d Agent=%d View=%d AgentPlace=%d", &side, &bottom, &right, &agent, &view, &place) < 5) return; // an older file has no place
        const bool isKnown = view >= 0 && view <= static_cast<int>(SideView::Changes), hasPlace = place >= 0 && place <= static_cast<int>(AgentPlace::Beside);
        g_read.blocks = Panels{side != 0, bottom != 0, right != 0, isKnown ? static_cast<SideView>(view) : SideView::Own, agent != 0, hasPlace ? static_cast<AgentPlace>(place) : AgentPlace::Unchosen};
    }
}

void Write(ImGuiContext*, ImGuiSettingsHandler*, ImGuiTextBuffer* text) {
    if (const auto& place = g_now.window) text->appendf("[%s][%s]\nPlace=%d,%d,%d,%d\nMaximized=%d\n\n", kKind, kWindow, place->left, place->top, place->right, place->bottom, place->isMaximized);
    if (const auto& blocks = g_now.blocks)
        text->appendf("[%s][%s]\nSide=%d Bottom=%d Right=%d Agent=%d View=%d AgentPlace=%d\n\n", kKind, kBlocks, blocks->side, blocks->bottom, blocks->right, blocks->agent, static_cast<int>(blocks->view),
                      static_cast<int>(blocks->agentPlace));
    if (g_now.openFolders.empty()) return;
    text->appendf("[%s][%s]\n", kKind, kFolders);
    for (const std::string& folder : g_now.openFolders) text->appendf("%s%s\n", kOpen.data(), folder.c_str());
    text->append("\n");
}

} // namespace

void OpenLayout(Host& host, bool putsWindow) {
    ImGuiSettingsHandler handler;
    handler.TypeName = kKind;
    handler.TypeHash = ImHashStr(kKind);
    handler.ReadOpenFn = OpenSection;
    handler.ReadLineFn = ReadLine;
    handler.WriteAllFn = Write;
    ImGui::AddSettingsHandler(&handler);
    if (const char* file = ImGui::GetIO().IniFilename) ImGui::LoadIniSettingsFromDisk(file);
    g_now = g_read;
    if (putsWindow && g_read.window) host.PutAt(*g_read.window);
}

void OpenSavedBlocks(App& app) {
    if (g_now.blocks) app.panels = *g_now.blocks;
    app.openFolders = g_now.openFolders;
}

void FollowLayout(const Host& host, const App* app) {
    const SavedLayout before = g_now;
    if (const std::optional<WindowPlace> place = host.Place()) g_now.window = place;
    if (app) g_now.blocks = app->panels, g_now.openFolders = app->openFolders;
    if (g_now != before) ImGui::MarkIniSettingsDirty();
}

} // namespace next
