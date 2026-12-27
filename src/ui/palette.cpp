#include "app/app.h"
#include "app/commands.h"
#include "ui/icons.h"
#include "app/panels.h"
#include "ui/widgets.h"
#include <algorithm>
#include <imgui_stdlib.h>

namespace next {
namespace {

constexpr size_t kMaxResults = 60;

struct Result {
    const char* icon;
    std::string title;
    std::string detail;
    std::string keys;
    std::function<void(App&)> run;
};

/// Files first, then entities, then commands: names are what people look for most.
std::vector<Result> Search(App& app, const std::string& query) {
    std::vector<Result> results;
    for (const Document& document : app.documents)
        if (Matches(document.file, query))
            results.push_back({document.icon, document.file, document.path.empty() ? std::string(document.kind) : document.path, "", [file = document.path.empty() ? document.file : document.path](App& target) { target.OpenDocument(file); }});
    if (!query.empty() && app.info)
        for (const Asset& asset : app.assets)
            if (Matches(asset.path, query) && !asset.document.empty() && std::ranges::find(app.documents, asset.document, &Document::path) == app.documents.end())
                results.push_back({asset.icon, asset.name, asset.path, "", [path = asset.document](App& target) { target.OpenDocument(path); }});
    if (!query.empty() && !app.info)
        for (const std::string& path : app.project.Scripts()) {
            const std::string file = path.substr(path.rfind('/') + 1);
            if (Matches(file, query) && std::ranges::find(app.documents, path, &Document::path) == app.documents.end())
                results.push_back({icon::kFileCode, file, path, "", [path](App& target) { target.OpenDocument(path); }});
        }
    if (!query.empty())
        for (const Entity& entity : app.scene.entities)
            if (Matches(entity.name, query))
                results.push_back({entity.icon, entity.name, app.scene.PathOf(entity.parent), "", [id = entity.id](App& target) {
                                       target.OpenDocument(std::string(target.documents.front().file));
                                       target.Select(id, true);
                                   }});
    for (const Command& command : Commands())
        if (IsAvailable(app, command) && (Matches(command.title, query) || Matches(command.id, query)))
            results.push_back({command.icon, command.title, command.id, KeysText(command), [id = command.id](App& target) { RunCommand(target, id); }});
    for (const PythonTool& tool : app.pythonTools.All(app))
        if (Matches(tool.title, query) || Matches(tool.path, query)) results.push_back({icon::kSquareTerminal, tool.title, tool.path, "", [id = tool.path](App& target) { RunCommand(target, id); }});
    for (const Plugin& plugin : app.plugins.all)
        for (const PluginCommand& command : plugin.commands)
            if (Matches(command.title, query) || Matches(command.id, query))
                results.push_back({icon::kPuzzle, command.title, plugin.name, "", [id = command.id](App& target) { target.plugins.RunCommand(target, id); }});
    if (results.size() > kMaxResults) results.resize(kMaxResults);
    return results;
}

bool DrawResult(const Result& result, bool isCurrent, bool scrollTo) {
    const float width = ImGui::GetContentRegionAvail().x;
    const ImVec2 from = ImGui::GetCursorScreenPos();
    const float height = ImGui::GetFontSize(); // with the space between two rows it is a row of a list
    const bool pressed = ImGui::Selectable("##result", isCurrent, 0, {0, height});
    if (scrollTo && isCurrent) ImGui::SetScrollHereY(0.5f);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float y = from.y + (height - ImGui::GetFontSize()) * 0.5f;
    draw->AddText({from.x + Px(8), y}, color::kMuted, result.icon);
    draw->AddText({from.x + Px(8 + metric::kTwistie), y}, color::kText, result.title.c_str());
    draw->AddText({from.x + Px(16 + metric::kTwistie) + ImGui::CalcTextSize(result.title.c_str()).x, y}, color::kFaint, result.detail.c_str());
    draw->AddText({from.x + width - ImGui::CalcTextSize(result.keys.c_str()).x - Px(8), y}, color::kMuted, result.keys.c_str());
    return pressed;
}

} // namespace

void DrawPalette(App& app) {
    static std::string query;
    static int current = 0;
    if (app.openPalette) {
        query.clear();
        current = 0;
        ImGui::OpenPopup("##palette");
        app.openPalette = false;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + Px(6)}, ImGuiCond_Always, {0.5f, 0});
    ImGui::SetNextWindowSize({Px(600), Px(440)});
    if (!ImGui::BeginPopup("##palette", ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoMove)) return;

    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    if (SearchField("query", "Type the name of a file, an entity or a command", query, -1)) current = 0;
    const std::vector<Result> results = Search(app, query);
    const int last = static_cast<int>(results.size()) - 1;
    const int before = current;
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) ++current;
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) --current;
    current = std::clamp(current, 0, std::max(last, 0));

    const Result* chosen = nullptr;
    ImGui::BeginChild("##results");
    for (int i = 0; i <= last; ++i) {
        ImGui::PushID(i);
        if (DrawResult(results[static_cast<size_t>(i)], i == current, current != before)) chosen = &results[static_cast<size_t>(i)];
        ImGui::PopID();
    }
    if (results.empty()) EmptyState(icon::kSearch, "Nothing found", "Try part of a name, such as 'column' or 'layout'");
    ImGui::EndChild();
    if (!results.empty() && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)))
        chosen = &results[static_cast<size_t>(current)];
    if (chosen || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    if (chosen) chosen->run(app);
}

} // namespace next
