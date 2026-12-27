#include "code/script_run.h"
#include "app/app.h"
#include "platform/files.h"
#include "platform/process.h"
#include "terminal/terminal.h"
#include "ui/icons.h"
#include "ui/widgets.h"
#include <cstdlib>
#include <format>

namespace next {
namespace {

struct OutputLine {
    std::string text;
    ImU32 tint = color::kText;
    /// Place in a file that a click opens.
    std::string path;
    int line = 0;
};

struct Script {
    ChildProcess process;
    std::string path;
    bool isRunning = false;
    double started = 0;
    /// The last place that Python wrote about an error, for the message under it.
    std::string errorPath;
    int errorLine = 0;
    std::vector<OutputLine> lines;
    size_t drawn = 0;
};

Script& TheScript() {
    static Script script;
    return script;
}

} // namespace

void RunInTerminal(App& app, const std::string& path) {
    app.ShowBottom(BottomTab::Terminal);
    ShowScriptOutput();
    Script& script = TheScript();
    script.process.Kill();
    script.path = path;
    script.lines.clear();
    script.errorPath.clear();
    script.started = ImGui::GetTime();
    const std::filesystem::path python = FindPython(), file = app.Resolve(path);
    script.isRunning = !python.empty() && script.process.Start(python, {"-X", "utf8", "-u", PathText(file)}, app.HasFolder() ? app.folder : file.parent_path());
    if (!script.isRunning) return script.lines.push_back({python.empty() ? "Python was not found on this computer" : "Python could not be started", color::kRed, "", 0});
    script.process.SendAllAndClose(""); // nobody types here
    script.lines.push_back({std::format("Running {} in process {}", ScriptName(), script.process.Id()), color::kMuted, "", 0});
}

bool HasScriptOutput() { return !TheScript().lines.empty(); }
std::string ScriptName() { return TheScript().path.substr(TheScript().path.find_last_of('/') + 1); }

void ReadScriptOutput(const App& app) {
    Script& script = TheScript();
    if (!script.isRunning) return;
    const bool isAlive = script.process.IsRunning(); // asked before reading, so that the last lines are not lost
    for (const std::string& line : script.process.ReadLines()) {
        // '  File "C:\\folder\\file.py", line 3, in <module>'
        constexpr std::string_view kFile = "  File \"", kLine = "\", line ";
        const size_t place = line.starts_with(kFile) ? line.find(kLine) : std::string::npos;
        if (place != std::string::npos) {
            script.errorPath = app.Relative(PathFrom(line.substr(kFile.size(), place - kFile.size())));
            script.errorLine = std::atoi(line.c_str() + place + kLine.size());
        }
        const bool isError = place != std::string::npos || line.starts_with("Traceback") || (!script.errorPath.empty() && !line.starts_with(' ') && line.contains("Error"));
        script.lines.push_back({line, isError ? color::kRed : color::kText, isError ? script.errorPath : "", script.errorLine});
    }
    if (isAlive) return;
    script.isRunning = false;
    const unsigned long code = script.process.ExitCode();
    const double seconds = ImGui::GetTime() - script.started;
    script.lines.push_back({code ? std::format("Ended with code {} after {:.2f} s", code, seconds) : std::format("Done in {:.2f} s", seconds), code ? color::kRed : color::kGreen, "", 0});
}

void DrawScriptOutput(App& app, float width) {
    Script& script = TheScript();
    ImGui::BeginChild("##output", {width, 0});
    if (script.isRunning && TextButton(icon::kCircleStop, "Stop")) {
        script.process.Kill();
        script.isRunning = false;
        script.lines.push_back({"Stopped", color::kGold, "", 0});
    }
    ImGui::BeginChild("##lines", {0, 0}, 0, ImGuiWindowFlags_HorizontalScrollbar);
    PushText(GetFonts().mono, metric::kCodeText);
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(script.lines.size()));
    std::string path;
    int place = 0;
    while (clipper.Step())
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const OutputLine& line = script.lines[static_cast<size_t>(i)];
            Tinted(line.text.c_str(), line.tint);
            if (line.path.empty()) continue;
            if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsItemClicked()) path = line.path, place = line.line;
        }
    ImGui::PopFont();
    if (script.drawn != script.lines.size()) ImGui::SetScrollHereY(1);
    script.drawn = script.lines.size();
    ImGui::EndChild();
    ImGui::EndChild();
    if (!path.empty()) app.OpenText(path, place);
}

std::string ScriptState() {
    const Script& script = TheScript();
    return std::format("\"running\":{},\"terminal\":{},\"terminalLines\":{}", script.isRunning, Quoted(script.lines.empty() ? "" : script.lines.back().text), script.lines.size());
}

} // namespace next
