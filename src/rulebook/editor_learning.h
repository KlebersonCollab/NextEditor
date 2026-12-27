#pragma once
#include "agent/markdown.h"
#include "agent/text_page.h"
#include "app/editor.h"
#include "platform/later.h"
#include "rulebook/lessons.h"
#include <string>
#include <vector>

namespace next {

class Rulebook;

/// Tab with what the project learned: its lessons, the kinds of work they belong to, and its memory. It only reads. The
/// agents write, through the rulebook.
class LearningEditor : public Editor {
public:
    explicit LearningEditor(Rulebook& rulebook) : m_rulebook(rulebook) {}

    const char* Kind() const override { return "Learning"; }
    void Draw(App& app) override;
    bool CanSave() const override { return false; }
    std::string State() const override;

private:
    /// A kind of work, with what the program says to read before it.
    struct Technique {
        std::string name;
        int lessons = 0;
    };
    enum class List { Lessons, Techniques, Memory };

    void Read(const App& app);
    void TakeAnswers();
    void DrawState(App& app);
    void DrawList(App& app);
    void DrawLessons(App& app);
    void DrawTechniques(App& app);
    void DrawText(App& app);
    void DrawLesson(App& app);
    void DrawBrief();
    bool Shows(const Lesson& lesson) const;

    Rulebook& m_rulebook;
    Later<std::vector<Lesson>> m_reading;
    Later<std::vector<Technique>> m_asking;
    Later<std::string> m_briefing;
    std::vector<Lesson> m_lessons;
    std::vector<Technique> m_techniques;
    std::string m_brief;

    List m_list = List::Lessons;
    std::string m_search;
    /// Path of the lesson and name of the technique that are chosen.
    std::string m_chosen;
    std::string m_technique;
    /// Text of the chosen lesson, and the path that it was read from.
    std::vector<MarkBlock> m_text;
    std::string m_textOf;
    TextPage m_page;
    /// Version of the files that was read, -1 for none.
    int m_version = -1;
    bool m_wasInstalled = false;
};

} // namespace next
