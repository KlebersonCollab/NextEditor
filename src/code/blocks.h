#pragma once
#include "code/syntax.h"
#include "code/text_buffer.h"
#include <string>
#include <vector>

namespace next {

/// How many guides stand at the left of a line, one for each step of `indent`. An empty line has the ones of the lines around it.
int GuidesOf(const std::vector<std::string>& lines, int line, int indent);

/// One guide, and the lines that it goes along. `step` counts from 0 at the left, -1 for none.
struct Guide {
    int step = -1;
    int first = 0;
    int last = -1;
};

/// The guide of the block that a line is in, opens or closes.
Guide GuideAround(const std::vector<std::string>& lines, int line, int indent);

/// Lines that can be hidden. `first` stays on the screen, and the ones after it up to `last` go away when it is closed.
struct Fold {
    int first = 0;
    int last = 0;
    bool isClosed = false;
};

/// What can be closed in a text, all open, in the order of the first lines and with one for each of them.
std::vector<Fold> FindFolds(const Language& language, const std::vector<std::string>& lines);

/// The folds of a text, and which row of the screen each line has while some are closed.
class Folds {
public:
    /// Moves them with a change of the text, which has `count` lines now.
    void Follow(ChangedLines changed, int count);
    /// Takes what was found in the text of now. What was closed stays closed.
    void Take(std::vector<Fold> found);

    /// The one that begins at a line, null for none.
    const Fold* At(int line) const;
    /// The smallest one, open or closed, that a line is in. Its first line counts too.
    const Fold* Around(int line, bool isClosed) const;
    /// Closes or opens the one that begins at a line.
    void Set(int line, bool isClosed);
    void SetAll(bool isClosed);
    /// Opens all that hide a line.
    void Show(int line);

    bool Hides(int line) const;
    /// How many lines are left to see.
    int Rows() const { return m_count - HiddenLines(); }
    int HiddenLines() const { return m_hidden.empty() ? 0 : m_hidden.back().before + m_hidden.back().Size(); }
    /// The row of a line, counted from 0. One that is hidden has the row of the line that it is folded into.
    int RowOf(int line) const;
    int LineAt(int row) const;

    /// A first line that stays at the top while its block goes on below.
    struct Lead {
        int line = 0;
        /// Rows from the top. The end of the block pushes the last one out.
        float row = 0;
    };
    /// The ones of the blocks at the top of the screen, from the outside in, when `top` rows are above it.
    std::vector<Lead> Leads(float top, int most) const;

private:
    struct Hidden {
        int first = 0;
        int last = 0;
        /// Lines that are hidden above these.
        int before = 0;
        int Size() const { return last - first + 1; }
    };
    /// The hidden lines that begin at a line or above it, null for none.
    const Hidden* Above(int line) const;
    void Count();

    std::vector<Fold> m_folds;
    std::vector<Hidden> m_hidden;
    int m_count = 1;
};

} // namespace next
