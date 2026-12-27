#pragma once
#include "code/code_view.h"
#include "app/editor.h"
#include "platform/process.h"
#include "platform/disk_text.h"
#include <string>
#include <vector>

namespace next {

/// Editor of a file of text. Save writes the file of a project, and only keeps the new version in memory in the studies.
class CodeEditor : public Editor {
public:
    CodeEditor(App& app, std::string path);

    const char* Kind() const override { return "Code"; }
    bool HasRight() const override { return false; }
    void BuildLayout(ImGuiID space, ImVec2 size) override;
    void BeginFrame(App& app, float seconds) override;
    void Draw(App& app) override;

    const std::string* UndoLabel() const override { return m_buffer.UndoLabel(); }
    const std::string* RedoLabel() const override { return m_buffer.RedoLabel(); }
    void Undo(App&) override { m_buffer.Undo(); }
    void Redo(App&) override { m_buffer.Redo(); }
    bool IsDirty() const override { return m_buffer.IsDirty(); }
    void Save(App& app) override;
    /// Saving loses nothing that another program wrote.
    bool CanSaveAlone() const { return m_disk.IsAsRead(); }
    bool CanDuplicate() const override { return true; }
    void Duplicate(App&) override { m_buffer.DuplicateLines(); }
    std::string State() const override;

    /// Lines count from 1.
    void GoToLine(int line) { m_view.GoTo(line); }
    TextBuffer& Buffer() { return m_buffer; }
    const std::vector<CodeProblem>& Problems() const { return m_problems; }
    const std::vector<Symbol>& Symbols() const { return m_symbols; }
    const std::string& Path() const { return m_path; }
    std::string File() const { return m_path.substr(m_path.find_last_of('/') + 1); }
    const Language& Speech() const { return m_language; }

private:
    /// Reads the file again when another program changed it and nothing here would be lost.
    void FollowFile(App& app);
    void Check(App& app);
    void ReadPythonCheck();
    void DrawCode(App& app);
    void DrawBar(App& app);
    void DrawStatus();
    void DrawGoToLine();

    std::string m_path;
    const Language& m_language;
    DiskText m_disk;
    TextBuffer m_buffer;
    CodeView m_view;
    std::vector<CodeProblem> m_problems;
    std::vector<CodeProblem> m_checked;
    std::vector<Symbol> m_symbols;
    int m_checkedRevision = -1;
    int m_seenRevision = 0;
    /// Last frame in which this document was the active one.
    int m_lastFrame = -10;
    float m_quietSeconds = 0;
    ChildProcess m_python;
    std::string m_pythonAnswer;
    bool m_openGoTo = false;
    int m_goTo = 1;
};

// ─── Panels around the code, shared by all the files ────────────────────────

void DrawExplorer(App& app, const std::string& current, const char* title);
void DrawOutline(CodeEditor& editor);
void DrawProblems(App& app, CodeEditor& editor);
/// Runs a script in a process of its own and shows what it prints in the terminal.
void RunInTerminal(App& app, const std::string& path, const std::string& text);
/// What that script printed, in the panel Terminal. There is none before the first one runs.
bool HasScriptOutput();
std::string ScriptName();
void ReadScriptOutput();
void DrawScriptOutput(App& app, float width);
/// The same for the checks.
std::string TerminalState();

} // namespace next
