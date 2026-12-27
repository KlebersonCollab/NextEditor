#pragma once
#include "code/syntax.h"
#include "code/text_buffer.h"
#include <imgui.h>
#include <string>
#include <vector>

namespace next {

/// A line with something wrong in it.
struct CodeProblem {
    int line = 0;
    std::string text;
    /// Who found it: "Lua", "Python", "Game".
    std::string source;
};

/// Draws a TextBuffer and turns keys and mouse into changes of it: colors, line numbers, completion, find and minimap.
class CodeView {
public:
    CodeView(TextBuffer& buffer, const Language& language) : m_buffer(buffer), m_language(language) {}

    /// Fills the rest of the window.
    void Draw(const std::vector<CodeProblem>& problems);
    /// Moves the cursor to a line, counted from 1, and brings it to the middle.
    void GoTo(int line);
    void OpenFind(bool replace);
    void Focus() { m_wantsFocus = true; }
    size_t Suggestions() const { return m_suggestions.size(); }

private:
    struct Layout {
        ImVec2 origin;
        ImVec2 cell;
        float gutter = 0;
        int firstLine = 0;
        int lastLine = 0;
    };

    void Refresh();
    static float LineHeight();
    // ─── Input ───────────────────────────────────────────────────────────
    void HandleInput(int page);
    void HandleKeys(int page);
    void HandleEditingKeys();
    void HandleClipboard();
    void HandleText();
    void HandleMouse(const Layout& layout);
    Position At(const Layout& layout, ImVec2 mouse) const;
    // ─── Completion ──────────────────────────────────────────────────────
    void Suggest();
    void Accept(const std::string& word);
    bool HandleSuggestionKeys();
    void DrawSuggestions(ImVec2 below);
    // ─── Find ────────────────────────────────────────────────────────────
    void DrawFind();
    void Step(int direction);
    void ReplaceAllMatches();
    // ─── Drawing ─────────────────────────────────────────────────────────
    void Scroll(const Layout& layout, ImVec2 cursor);
    float ColumnX(int line, int column) const;
    void DrawText(const Layout& layout, const std::vector<CodeProblem>& problems);
    void DrawSelection(const Layout& layout, Position from, Position to, ImU32 tint) const;
    void DrawLine(const Layout& layout, int line) const;
    void DrawProblem(const Layout& layout, const CodeProblem& problem) const;
    void DrawMinimap(ImVec2 from, ImVec2 size, const std::vector<CodeProblem>& problems);

    TextBuffer& m_buffer;
    const Language& m_language;
    int m_drawnRevision = -1;
    std::vector<std::vector<Token>> m_tokens;
    std::vector<std::string> m_words;

    std::vector<std::string> m_suggestions;
    int m_suggestion = 0;
    /// Only what the person types opens the list, not undo or a paste.
    bool m_typed = false;

    bool m_finding = false;
    bool m_replacing = false;
    bool m_focusFind = false;
    std::string m_find;
    std::string m_replace;
    std::vector<Position> m_matches;

    bool m_wantsFocus = false;
    bool m_dragging = false;
    int m_centerLine = -1;
    bool m_followCursor = false;
    Position m_lastCursor;
    double m_blinkStart = 0;
    float m_scrollY = 0;
    float m_viewHeight = 1;
    float m_wantedScroll = -1;
};

} // namespace next
