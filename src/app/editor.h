#pragma once
#include <string>

namespace next {

class App;

/// The editor of one document. The workbench reaches every document through this, so undo, save and the unsaved mark
/// work the same way in all of them.
class Editor {
public:
    virtual ~Editor() = default;

    /// Kind of editor, such as "Code" or "Settings".
    virtual const char* Kind() const = 0;
    /// Called for the active document, before it is drawn and before its shortcuts run.
    virtual void BeginFrame(App&, float /*seconds*/) {}
    /// Draws inside of the window that is open now, and fills what is free in it. It begins no window of its own.
    virtual void Draw(App& app) = 0;

    virtual const std::string* UndoLabel() const { return nullptr; }
    virtual const std::string* RedoLabel() const { return nullptr; }
    virtual void Undo(App&) {}
    virtual void Redo(App&) {}
    virtual bool CanSave() const { return true; }
    virtual bool IsDirty() const { return false; }
    virtual void Save(App&) {}

    /// What the status bar shows at its right for this document, such as "Ln 3, Col 9    Spaces: 4    UTF-8    C++".
    virtual std::string Status() const { return ""; }
    /// Members of a JSON object for the "state" step of the checks, without the braces.
    virtual std::string State() const { return ""; }
};

} // namespace next
