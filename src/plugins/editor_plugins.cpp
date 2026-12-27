#include "plugins/editor_plugins.h"
#include "app/app.h"
#include "platform/host.h"
#include "ui/blocks.h"
#include "ui/icons.h"
#include "ui/widgets.h"
#include <algorithm>
#include <format>
#include <imgui_internal.h>

namespace next {
namespace {

struct Look {
    const char* text;
    const char* icon;
    ImU32 tint;
};

Look LookOf(const Plugin& plugin) {
    if (plugin.download.IsWorking()) return {"Downloading", icon::kLoaderCircle, color::kBlue};
    if (!plugin.downloadProblem.empty()) return {"Not installed: download failed", icon::kCircleAlert, color::kRed};
    if (!plugin.installed) return {"Not installed", icon::kPackage, color::kFaint};
    if (!plugin.isAllowed && plugin.state != PluginState::Failed) return {"Waits for you to allow it", icon::kShieldCheck, color::kGold};
    switch (plugin.state) {
    case PluginState::Running: return {"Running", icon::kCircleCheck, color::kGreen};
    case PluginState::Starting: return {"Starting", icon::kLoaderCircle, color::kBlue};
    case PluginState::Failed: return {"Stopped by an error", icon::kCircleAlert, color::kRed};
    default: return {"Off", icon::kPower, color::kFaint};
    }
}

/// What reading the repositories gave, and the button that reads them again.
void DrawOfficialStatus(App& app) {
    const std::string account = std::string("github.com/") + kOfficialAccount;
    const std::optional<OfficialList>& list = app.plugins.official;
    const bool isReading = app.plugins.IsReadingOfficial();
    ImGui::Spacing();
    ImGui::AlignTextToFramePadding();
    if (isReading) Tinted(Labeled(icon::kLoaderCircle, "Reading the repositories of " + account).c_str(), color::kBlue);
    else if (list && !list->problem.empty()) Tinted(Labeled(icon::kCircleAlert, list->problem).c_str(), color::kGold);
    else if (list) Muted(std::format("{} repositories of {} read, {} with {}", list->repositories, account, list->plugins.size(), kPluginManifest).c_str());
    ImGui::SameLine();
    AlignRight(Px(30));
    if (IconButton("again", icon::kRefreshCw, "Read the repositories again", false, !isReading)) app.plugins.ReadOfficial();
}

/// Buttons of the chosen plugin. Returns true when it has to be removed, which the caller does after drawing it.
bool DrawActions(App& app, Plugin& plugin) {
    if (!plugin.installed) {
        ImGui::BeginDisabled(plugin.download.IsWorking());
        if (TextButton(icon::kDownload, "Install", true)) app.plugins.Install(app, plugin);
        ImGui::EndDisabled();
        return false;
    }
    if (!plugin.isAllowed) {
        ImGui::PushStyleColor(ImGuiCol_Text, color::kGold);
        ImGui::TextWrapped("It came with the project. It would run on this computer with the same access as you, so look at its code first.");
        ImGui::PopStyleColor();
        if (TextButton(icon::kShieldCheck, "Allow and start", true)) app.plugins.SetEnabled(app, plugin, true);
        ImGui::SameLine();
    }
    if (TextButton(icon::kFileCode, "Open code")) app.OpenText(plugin.errorPath.empty() ? plugin.path : plugin.errorPath, plugin.errorLine);
    ImGui::SameLine();
    if (plugin.isAllowed) {
        ImGui::BeginDisabled(!plugin.enabled);
        if (TextButton(icon::kRefreshCw, "Restart")) app.plugins.Restart(app, plugin);
        ImGui::EndDisabled();
        ImGui::SameLine();
    }
    if (!plugin.newer.empty()) {
        ImGui::BeginDisabled(plugin.download.IsWorking());
        if (TextButton(icon::kDownload, ("Update to " + plugin.newer).c_str(), true)) app.plugins.Install(app, plugin);
        Tooltip("Replaces its folder. The one of now goes to the Recycle Bin");
        ImGui::EndDisabled();
        ImGui::SameLine();
    }
    return TextButton(icon::kTrash2, "Remove");
}

/// Where the plugin comes from, with the link when it is on GitHub.
void DrawOrigin(const App& app, const Plugin& plugin) {
    ReadOnlyField("Type", plugin.origin == PluginOrigin::Official ? "Official, by UzmiGames" : app.info ? "Of this project" : "Yours");
    ReadOnlyField("Version", plugin.version.c_str());
    FieldLabel("From");
    if (plugin.isExample) ImGui::TextUnformatted("Example");
    else if (plugin.origin == PluginOrigin::Zip) ImGui::TextUnformatted(plugin.source.empty() ? "This project" : plugin.source.c_str());
    else ImGui::TextLinkOpenURL(("github.com/" + plugin.source).c_str(), ("https://github.com/" + plugin.source).c_str());
    if (!plugin.installed || plugin.isExample) return;
    FieldLabel("Folder");
    if (ImGui::TextLink(plugin.folder.c_str())) app.host.OpenFolder(app.Resolve(plugin.folder));
}

} // namespace

void PluginsEditor::BuildLayout(ImGuiID space, ImVec2 size) {
    const Blocks blocks = SplitBlocks(space, size, Kind(), {.left = 270, .right = 520});
    ImGui::DockBuilderDockWindow("Plugins###PluginList", blocks.center);
    ImGui::DockBuilderDockWindow("Plugin###PluginDetails", blocks.right);
}

std::string PluginsEditor::State() const { return std::format("\"add\":\"{}\",\"addProblem\":{},\"new\":{}", m_add.Step(), Quoted(m_add.Problem()), m_new.IsOpen()); }

void PluginsEditor::Draw(App& app) {
    if (!app.plugins.official) app.plugins.ReadOfficial();
    if (!app.plugins.Find(m_selected) && !app.plugins.all.empty()) m_selected = app.plugins.all.front().id;
    DrawList(app);
    if (app.ShowsRight()) DrawDetails(app);
}

void PluginsEditor::DrawList(App& app) {
    if (BeginPanel("Plugins###PluginList", nullptr)) {
        SearchField("filter", "Search plugins", m_filter, Px(320));
        ImGui::SameLine();
        AlignRight(Px(app.info ? 124 + metric::kGap + 144 : 144));
        if (app.info) {
            if (TextButton(icon::kFilePlus, "New plugin", false, Px(124))) m_new.Open();
            ImGui::SameLine();
        }
        if (TextButton(icon::kPlus, "Add your plugin", true, Px(144))) m_add.Open();
        ImGui::Spacing();
        if (Section("Official")) {
            DrawOfficialStatus(app);
            DrawGroup(app, true);
        }
        if (Section(app.info ? "In this project" : "Yours")) DrawGroup(app, false);
        m_add.Draw(app);
        m_new.Draw(app);
        DrawRemoval(app);
    }
    ImGui::End();
}

void PluginsEditor::DrawGroup(App& app, bool official) {
    bool isEmpty = true;
    for (Plugin& plugin : app.plugins.all) {
        if ((plugin.origin == PluginOrigin::Official) != official) continue;
        if (!Matches(plugin.name, m_filter) && !Matches(plugin.description, m_filter) && !Matches(plugin.language, m_filter)) continue;
        DrawRow(app, plugin);
        isEmpty = false;
    }
    if (!isEmpty) return;
    ImGui::Spacing();
    Muted(!m_filter.empty() ? "No plugin found" : official ? "No official plugin yet" : app.info ? "None yet. Make one, or add one from GitHub or from a .zip" : "None yet. Add one from GitHub or from a .zip");
    ImGui::Spacing();
}

void PluginsEditor::DrawRemoval(App& app) {
    constexpr const char* kTitle = "Remove the plugin";
    const Plugin* plugin = app.plugins.Find(m_removing);
    if (!plugin) return m_removing.clear();
    if (!ImGui::IsPopupOpen(kTitle)) ImGui::OpenPopup(kTitle);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({Px(500), 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(metric::kDialogMargin), Px(metric::kDialogMargin)));
    if (ImGui::BeginPopupModal(kTitle, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::TextWrapped("%s leaves the project, and its folder %s goes to the Recycle Bin.", plugin->name.c_str(), plugin->folder.c_str());
        ImGui::Spacing();
        bool isDone = ImGui::Shortcut(ImGuiKey_Escape);
        if (TextButton(icon::kTrash2, "Remove", true)) app.plugins.Remove(app, std::string(m_removing)), isDone = true;
        ImGui::SameLine();
        if (TextButton(icon::kX, "Keep it")) isDone = true;
        if (isDone) m_removing.clear(), ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

void PluginsEditor::DrawRow(App& app, Plugin& plugin) {
    const float height = Px(64);
    ImGui::PushID(plugin.id.c_str());
    const ImVec2 from = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImGui::SetNextItemAllowOverlap();
    if (ImGui::Selectable("##row", plugin.id == m_selected, 0, {0, height})) m_selected = plugin.id;
    const Look look = LookOf(plugin);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const std::string title = Labeled(plugin.origin == PluginOrigin::Official ? icon::kShieldCheck : icon::kPuzzle, plugin.name);
    draw->AddText(GetFonts().bold, TextPx(metric::kText), {from.x + Px(12), from.y + Px(12)}, color::kText, title.c_str());
    if (plugin.isExample) draw->AddText({from.x + Px(24) + GetFonts().bold->CalcTextSizeA(TextPx(metric::kText), FLT_MAX, 0, title.c_str()).x, from.y + Px(12)}, color::kFaint, "Example");
    draw->AddText({from.x + Px(12), from.y + Px(34)}, color::kMuted, plugin.description.c_str());
    draw->AddText({from.x + width - Px(320), from.y + Px(12)}, look.tint, Labeled(look.icon, look.text).c_str());
    draw->AddText({from.x + width - Px(320), from.y + Px(34)}, color::kFaint, std::format("{}  /  {}", plugin.language, plugin.version).c_str());
    const float control = plugin.installed ? Px(48) : Px(104);
    ImGui::SetCursorScreenPos({from.x + width - control, from.y + (height - ImGui::GetFrameHeight()) * 0.5f});
    if (plugin.installed) {
        bool isOn = plugin.enabled;
        // Whoever has not allowed it yet reads first what that means, in the details.
        if (Checkbox("##enabled", &isOn)) plugin.isAllowed ? app.plugins.SetEnabled(app, plugin, isOn) : void(m_selected = plugin.id);
        Tooltip(!plugin.isAllowed ? "Look at it" : plugin.enabled ? "Turn off" : "Turn on");
    } else {
        ImGui::BeginDisabled(plugin.download.IsWorking());
        if (TextButton(icon::kDownload, "Install", false, Px(92))) app.plugins.Install(app, plugin);
        ImGui::EndDisabled();
    }
    ImGui::SetCursorScreenPos({from.x, from.y + height + Px(4)});
    ImGui::Dummy({1, 0});
    ImGui::PopID();
}

void PluginsEditor::DrawDetails(App& app) {
    if (BeginPanel("Plugin###PluginDetails", nullptr)) {
        Plugin* found = app.plugins.Find(m_selected);
        if (!found) {
            EmptyState(icon::kPuzzle, "No plugin selected", "Choose one in the list");
            return ImGui::End();
        }
        Plugin& plugin = *found;
        const Look look = LookOf(plugin);
        PushText(GetFonts().bold, metric::kHeading);
        ImGui::TextUnformatted(plugin.name.c_str());
        ImGui::PopFont();
        ImGui::TextWrapped("%s", plugin.description.c_str());
        ImGui::Spacing();
        const bool remove = DrawActions(app, plugin);
        if (!plugin.downloadProblem.empty()) Tinted(plugin.downloadProblem.c_str(), color::kRed);
        if (Section("Origin")) DrawOrigin(app, plugin);
        if (plugin.installed && Section("State")) {
            FieldLabel("Now");
            Tinted(Labeled(look.icon, look.text).c_str(), look.tint);
            ReadOnlyField("Language", plugin.language.c_str());
            ReadOnlyField("Process", plugin.state == PluginState::Running ? std::to_string(plugin.process.Id()).c_str() : "None");
            if (!plugin.error.empty()) {
                ImGui::PushStyleColor(ImGuiCol_Text, color::kRed);
                ImGui::TextWrapped("%s", plugin.errorLine ? std::format("{}, line {}: {}", plugin.errorPath, plugin.errorLine, plugin.error).c_str() : plugin.error.c_str());
                ImGui::PopStyleColor();
                Muted("The editor went on without it. Correct the code and save, or restart it.");
            }
        }
        if (plugin.installed && Section("What it adds")) {
            std::string chosen;
            for (const PluginCommand& command : plugin.commands) {
                if (TextButton(icon::kZap, command.title.c_str())) chosen = command.id;
                ImGui::SameLine();
                ClippedText(command.detail.c_str(), ImGui::GetContentRegionAvail().x, color::kMuted);
            }
            for (PluginPanel& panel : plugin.panels) Checkbox(("Panel: " + panel.title).c_str(), &panel.open);
            if (plugin.commands.empty() && plugin.panels.empty()) Muted(plugin.state == PluginState::Running ? "No commands and no panels" : "Nothing while it is not running");
            if (!chosen.empty()) app.plugins.RunCommand(app, chosen);
        }
        if (Section("How it works")) {
            ImGui::PushStyleColor(ImGuiCol_Text, color::kMuted);
            ImGui::TextWrapped("The plugin asks and the editor does. Everything it asks for in one command is one step of undo. "
                               "When an idea works in Lua or Python, the same commands can be written in C++.");
            ImGui::PopStyleColor();
        }
        if (remove && app.info) m_removing = plugin.id;
        else if (remove) app.plugins.Remove(app, plugin.id);
    }
    ImGui::End();
}

} // namespace next
