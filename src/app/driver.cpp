#include "app/driver.h"
#include "app/panels.h"
#include "terminal/terminal.h"
#include "studies/agent/agent.h"
#include "app/app.h"
#include "scene/transform_of.h"
#include "studies/build_game.h"
#include "ui/blocks.h"
#include "ui/item_names.h"
#include "app/commands.h"
#include "platform/host.h"
#include "ui/widgets.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <imgui.h>

namespace next {
namespace {

/// Frames between two steps, enough for a popup to open or a panel to settle.
constexpr int kSettleFrames = 4;
constexpr double kLongestWait = 60; // the engine prepares its shaders after it is built
constexpr size_t kLinesOfLog = 12;

/// `wanted` is a text of the state, or "name">=5 for a number that counts fast and may jump over the 5.
bool HasReached(const std::string& state, const std::string& wanted) {
    const size_t sign = wanted.find(">=");
    if (sign == std::string::npos) return state.contains(wanted);
    const std::string name = wanted.substr(0, sign) + ":";
    const size_t at = state.find(name);
    return at != std::string::npos && std::atof(state.c_str() + at + name.size()) >= std::atof(wanted.c_str() + sign + 2);
}

std::string SceneState(const App& app) {
    const Entity* selected = app.Selected();
    float locationX = 0;
    if (selected)
        for (const Component& component : selected->components)
            if (component.name == "Transform") locationX = component.properties[0].number[0];
    return std::format("\"entities\":{},\"selected\":{},\"visible\":{},\"locationX\":{:.2f}", app.scene.entities.size(), Quoted(selected ? app.scene.PathOf(selected->id) : ""),
                       selected && app.scene.IsShown(selected->id), locationX);
}

std::string GameState(const App& app) {
    constexpr const char* kPlay[] = {"editing", "playing", "paused"};
    const Game& game = app.game;
    return std::format("\"play\":\"{}\",\"responding\":{},\"crash\":{},\"crashPlace\":{},\"hud\":{}", kPlay[static_cast<int>(app.playState)],
                       !app.IsPlaying() || (app.info ? app.engineGame.IsAdvancing() : game.IsResponding()), game.report ? Quoted(game.report->what) : "null",
                       game.report ? Quoted(std::format("{}:{}", game.report->file, game.report->line)) : "null", game.hud.size());
}

std::string PluginState(const App& app) {
    std::string text = "\"plugins\":{";
    for (const Plugin& plugin : app.plugins.all) text += std::format("{}{}:\"{}\"", &plugin == &app.plugins.all.front() ? "" : ",", Quoted(app.info ? plugin.id : plugin.file), StateName(plugin));
    text += "}";
    if (app.plugins.official) text += std::format(",\"repositories\":{},\"officialProblem\":{}", app.plugins.official->repositories, Quoted(app.plugins.official->problem));
    return text;
}

/// Blocks that are open around the document.
std::string BlocksState(App& app) {
    constexpr const char* kViews[] = {"own", "files", "changes"};
    const Editor& editor = app.ActiveEditor();
    return std::format("\"side\":\"{}\",\"bottom\":{},\"right\":{},\"cards\":{}", app.ShowsSide() ? kViews[static_cast<int>(app.CurrentSide())] : "none", app.ShowsBottom(),
                       app.ShowsRight() && editor.HasRight(), DescribeBlocks(editor.Kind()));
}

/// The settings that differ from the default, with the value in use.
std::string SettingsState() {
    std::string text;
    for (const SettingSection& section : GetSettings().Sections())
        for (const Setting& setting : section.settings) {
            const SettingValue& value = GetSettings().Value(setting.id);
            if (value == setting.standard) continue;
            const std::string* word = std::get_if<std::string>(&value);
            const bool* isOn = std::get_if<bool>(&value);
            text += (text.empty() ? "" : ",") + Quoted(setting.id) + ":" + (word ? Quoted(*word) : isOn ? (*isOn ? "true" : "false") : std::format("{:.10g}", std::get<double>(value)));
        }
    return "{" + text + "}";
}

/// Everything that a check can look at, as one line of JSON.
std::string StateOf(App& app) {
    const auto label = [](const std::string* text) { return text ? Quoted(*text) : std::string("null"); };
    const Editor& editor = app.ActiveEditor();
    std::string text = std::format("{{\"document\":{},\"dirty\":{},\"undo\":{},\"redo\":{},{},{},{},\"jobs\":{},\"assets\":{},\"changes\":{},\"log\":{},{}", Quoted(app.ActiveDocument().file),
                                   editor.IsDirty(), label(editor.UndoLabel()), label(editor.RedoLabel()), SceneState(app), GameState(app), PluginState(app), app.jobs.size(),
                                   app.assets.size(), app.changes.size(), Quoted(app.log.empty() ? "" : app.log.back().text), app.info ? app.chat.State() : app.agent->State());
    text += "," + BlocksState(app);
    text += std::format(",\"view\":\"{}\",\"quality\":{},\"build\":{}", ViewModes()[app.viewport.mode].id, app.viewport.Quality(), RunningBuild(app) ? Quoted(RunningBuild(app)->name) : app.packager.Current() ? Quoted(app.packager.Current()->doing) : "null");
    text += ",\"settings\":" + SettingsState();
    text += ",\"crashReport\":" + (app.crash ? Quoted(app.crash->where) : "null");
    if (app.info) {
        text += ",\"thumbnails\":" + app.thumbnails.State();
        std::string unsaved;
        for (const std::string& name : app.Unsaved(false)) unsaved += (unsaved.empty() ? "" : ",") + Quoted(name);
        std::string lines;
        for (size_t i = app.log.size() - std::min(app.log.size(), kLinesOfLog); i < app.log.size(); ++i) lines += (lines.empty() ? "" : ",") + Quoted(app.log[i].text);
        text += ",\"lines\":[" + lines + "]";
        const Entity* selected = app.Selected();
        const LiveEngine& engine = app.sceneView.Engine();
        text += std::format(",\"project\":{},\"scene\":{},\"sceneProblem\":{},\"pictures\":{},\"reads\":{},\"drawing\":{},\"viewProblem\":{},\"asks\":{},\"unsaved\":[{}],\"components\":{}", Quoted(app.info->name), Quoted(app.documents.front().path),
                            Quoted(app.SceneProblem()), engine.Output().frames, engine.Output().shownVersion, engine.IsLoading(), Quoted(engine.Problem()), app.leaving.has_value(), unsaved, selected ? selected->components.size() : 0);
        if (const auto place = app.host.Place()) text += std::format(",\"window\":[{},{},{},{}],\"maximized\":{}", place->left, place->top, place->right, place->bottom, place->isMaximized);
        text += std::format(",\"importQuestions\":{},\"imports\":{},\"asset\":{}", app.importer.question.files.size(), app.importer.Count() - app.importer.Finished(),
                            Quoted(static_cast<size_t>(app.selectedAsset) < app.assets.size() ? app.assets[static_cast<size_t>(app.selectedAsset)].path : ""));
        const EngineGame& game = app.engineGame;
        text += std::format(",\"playsIn\":\"{}\",\"gamePictures\":{},\"gameHasInput\":{},\"gameProcess\":{}", game.IsInEditor() ? "editor" : game.IsStandalone() ? "standalone" : "nowhere", game.view.Pictures(), game.view.HasInput(), app.IsPlaying() ? game.ProcessId() : 0);
        const ViewCamera& camera = app.sceneView.camera;
        text += std::format(",\"camera\":[{:g},{:g},{:g},{:g},{:g}],\"viewProcess\":{},\"engineBuilds\":{},\"engineProblem\":{},\"viewMilliseconds\":{:g},\"viewChange\":{:g},\"viewRate\":{},\"dragging\":{}", camera.position.x, camera.position.y, camera.position.z, camera.yaw, camera.pitch, engine.Process(), app.engineUpdate.IsWorking(), Quoted(app.engineUpdate.Problem()),
                            engine.Output().milliseconds, engine.Output().change, engine.input.frameRate, app.sceneView.IsDragging());
        if (const Component* place = selected ? FindComponent(*selected, "Transform") : nullptr) text += std::format(",\"place\":[{:g},{:g},{:g}]", place->properties[0].number[0], place->properties[0].number[1], place->properties[0].number[2]);
    }
    if (IsInFront(app, BottomTab::Terminal)) text += "," + ShellState();
    if (const std::string own = editor.State(); !own.empty()) text += "," + own;
    return text + "}";
}

} // namespace

Driver::Driver(std::vector<std::string> steps) : m_steps(std::move(steps)) { NoteItems(); }

void Driver::Start(Host& host, App* app, const std::string& step, const std::string& state) {
    const size_t end = std::min(step.find(' '), step.size());
    const std::string verb = step.substr(0, end), rest = step.substr(std::min(step.find_first_not_of(' ', end), step.size()));
    if (Hands::Knows(verb)) {
        if (const std::string problem = m_hands.Begin(step); !problem.empty()) std::printf("{\"error\":%s}\n", Quoted(problem).c_str());
    } else if (verb == "run" && !(app && RunCommand(*app, rest))) std::printf("{\"error\":\"command not available: %s\"}\n", rest.c_str());
    else if (verb == "break") CrashOnPurpose(rest);
    else if (verb == "shot") host.CaptureTo(rest);
    else if (verb == "lose-card") host.LoseCard();
    else if (verb == "wait") m_wait = std::atoi(rest.c_str());
    else if (verb == "until") m_until = rest, m_giveUp = ImGui::GetTime() + kLongestWait;
    else if (verb == "state") std::printf("%s\n", state.c_str()), std::fflush(stdout);
    else if (verb == "names") std::printf("{\"names\":%s}\n", ItemNames().c_str()), std::fflush(stdout);
}

void Driver::Advance(Host& host, App* app, const std::string& state) {
    if (m_hands.Advance()) return void(m_wait = kSettleFrames);
    if (m_wait-- > 0) return;
    if (!m_until.empty()) {
        if (!HasReached(app ? StateOf(*app) : state, m_until)) {
            if (ImGui::GetTime() < m_giveUp) return;
            std::printf("{\"error\":%s}\n", Quoted("never saw " + m_until).c_str());
        }
        m_until.clear();
    }
    if (m_next == m_steps.size()) {
        host.CloseNow();
        return;
    }
    m_wait = kSettleFrames;
    const std::string& step = m_steps[m_next++];
    Start(host, app, step, app && step == "state" ? StateOf(*app) : state);
}

} // namespace next
