#pragma once
#include "platform/process.h"
#include <string>
#include <vector>

namespace next {

class App;

/// A script of the folder ".nexteditor/tools" of the open folder. The menu Tools lists it, and it controls the editor with the module nexteditor.
struct PythonTool {
    /// From the open folder, such as .nexteditor/tools/count_lines.py. It is also the id of its command.
    std::string path;
    std::string title;
    /// First line of the text at its start.
    std::string detail;
};

/// The tools of the open folder. Each run has a process of its own, and what it prints goes to the log.
class PythonTools {
public:
    /// What is in the folder. Looks again about once per second.
    const std::vector<PythonTool>& All(const App& app);
    /// Looks at the folder now, because the file may be new.
    const PythonTool* Find(const App& app, std::string_view path);
    bool IsRunning(const std::string& path) const;
    /// Runs a tool, or stops it when it is running. Returns false when there is no such tool.
    bool Run(App& app, std::string_view path);
    /// Passes on what the tools said.
    void Update(App& app);

private:
    struct Running {
        std::string path;
        std::string title;
        ChildProcess process;
        double started = 0;
        /// A report of Python is arriving, which ends with what went wrong.
        bool isFailing = false;
        std::string file;
        int line = 0;
    };
    static void Take(App& app, Running& tool, const std::string& line);

    std::vector<PythonTool> m_all;
    std::vector<Running> m_running;
    double m_nextLook = 0;
};

} // namespace next
