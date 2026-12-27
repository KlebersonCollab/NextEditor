#include "remote/python_tools.h"
#include "app/app.h"
#include "platform/files.h"
#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <imgui.h>

namespace next {
namespace {

constexpr const char* kFolder = "tools";
constexpr const char* kSource = "Tools";
constexpr double kLookEvery = 1;
/// The text at the start of a script is near its top.
constexpr int kLinesToTheText = 10;

/// "tools/ring_of_crates.py" as "Ring of crates".
std::string TitleOf(const std::filesystem::path& file) {
    std::string title = PathText(file.stem());
    std::ranges::replace(title, '_', ' ');
    if (!title.empty()) title[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(title[0])));
    return title;
}

/// First line between the quotes at the start of a script.
std::string DetailOf(const std::filesystem::path& file) {
    constexpr std::string_view kQuotes = "\"\"\"";
    std::ifstream input(file);
    std::string line;
    bool isInside = false;
    for (int i = 0; i < kLinesToTheText && std::getline(input, line); ++i) {
        if (line.ends_with('\r')) line.pop_back();
        std::string_view text = line;
        if (!isInside && !text.starts_with(kQuotes)) continue;
        if (!isInside) text.remove_prefix(kQuotes.size()), isInside = true;
        text = text.substr(0, text.find(kQuotes));
        if (!text.empty()) return std::string(text);
    }
    return {};
}

} // namespace

const std::vector<PythonTool>& PythonTools::All(const App& app) {
    if (!app.info || ImGui::GetTime() < m_nextLook) return m_all;
    m_nextLook = ImGui::GetTime() + kLookEvery;
    m_all.clear();
    std::error_code problem;
    for (const auto& entry : std::filesystem::directory_iterator(app.Resolve(kFolder), problem)) {
        const std::string name = PathText(entry.path().filename());
        if (!name.ends_with(".py") || name.starts_with("_")) continue; // the others are for the tools to import
        m_all.push_back({std::string(kFolder) + "/" + name, TitleOf(entry.path()), DetailOf(entry.path())});
    }
    std::ranges::sort(m_all, {}, &PythonTool::path);
    return m_all;
}

const PythonTool* PythonTools::Find(const App& app, std::string_view path) {
    m_nextLook = 0;
    const std::vector<PythonTool>& all = All(app);
    const auto found = std::ranges::find(all, path, &PythonTool::path);
    return found == all.end() ? nullptr : &*found;
}

bool PythonTools::IsRunning(const std::string& path) const { return std::ranges::find(m_running, path, &Running::path) != m_running.end(); }

bool PythonTools::Run(App& app, std::string_view path) {
    if (const auto running = std::ranges::find(m_running, path, &Running::path); running != m_running.end()) {
        running->process.Kill();
        app.Log(LogLevel::Warning, kSource, running->title + " was stopped");
        m_running.erase(running);
        return true;
    }
    const PythonTool* tool = Find(app, path);
    if (!tool) return false;
    const std::filesystem::path python = FindPython();
    if (python.empty()) return app.Notify(LogLevel::Error, kSource, "Python was not found on this computer"), true;
    Running run;
    run.path = tool->path, run.title = tool->title, run.started = ImGui::GetTime();
    // -B leaves no folders with compiled files in the project.
    if (!run.process.Start(python, {"-X", "utf8", "-u", "-B", PathText(app.Resolve(tool->path))}, app.info->folder)) return app.Notify(LogLevel::Error, kSource, run.title + " could not be started"), true;
    run.process.SendAllAndClose({});
    app.Log(LogLevel::Info, kSource, std::format("{} started in process {}", run.title, run.process.Id()));
    m_running.push_back(std::move(run));
    return true;
}

void PythonTools::Take(App& app, Running& tool, const std::string& line) {
    constexpr std::string_view kFile = "  File \"", kLine = "\", line ";
    if (line.starts_with("Traceback ") || line.starts_with(kFile)) tool.isFailing = true; // an error of syntax has no first line
    if (!tool.isFailing) return app.Log(LogLevel::Info, kSource, line);
    if (const size_t end = line.find(kLine); line.starts_with(kFile) && end != std::string::npos) {
        // The person wants the line of the project, not the one inside a module that it called.
        const std::string file = PathText(PathFrom(line.substr(kFile.size(), end - kFile.size())).lexically_relative(app.info->folder));
        if (!file.empty() && !file.starts_with("..")) tool.file = file, tool.line = std::atoi(line.c_str() + end + kLine.size());
    }
    if (line.empty() || line.starts_with(' ') || line.starts_with("Traceback ")) return app.Log(LogLevel::Info, kSource, line);
    tool.isFailing = false;
    app.Log(LogLevel::Error, kSource, tool.file.empty() ? line : std::format("{}, in {}:{}", line, tool.file, tool.line), tool.file, tool.line);
}

void PythonTools::Update(App& app) {
    for (Running& tool : m_running) {
        const bool isAlive = tool.process.IsRunning(); // asked before reading, so that the last lines are not lost
        for (const std::string& line : tool.process.ReadLines()) Take(app, tool, line);
        if (isAlive) continue;
        const double seconds = ImGui::GetTime() - tool.started;
        if (const unsigned long code = tool.process.ExitCode()) app.Notify(LogLevel::Error, kSource, std::format("{} ended with code {} after {:.1f} s", tool.title, code, seconds));
        else app.Notify(LogLevel::Info, kSource, std::format("{} is done, in {:.1f} s", tool.title, seconds));
        tool.path.clear();
    }
    std::erase_if(m_running, [](const Running& tool) { return tool.path.empty(); });
}

} // namespace next
