#pragma once
#include "settings/settings.h"
#include <functional>
#include <imgui.h>
#include <string>
#include <vector>

namespace next {

/// Undo and redo for one document, by whole copies: the documents are small.
/// The value lives in its owner. Everything that changes it goes through Edit or TrackItem.
template <typename T>
class History {
public:
    explicit History(T& value) : m_value(value), m_frameStart(value) {}
    History(const History&) = delete;
    History& operator=(const History&) = delete;

    /// Call once per frame, before the controls: keeps the value as it was before this frame's input.
    void BeginFrame() { m_frameStart = m_value; }

    /// Applies a change as one step of undo.
    void Edit(std::string label, const std::function<void(T&)>& change) {
        T before = m_value;
        change(m_value);
        Push(std::move(label), std::move(before));
    }
    /// The same, as part of the step before when that one is of the same group and nothing came between them.
    void EditTogether(const std::string& group, std::string label, const std::function<void(T&)>& change) {
        if (!group.empty() && group == m_group && m_revision == m_groupRevision && !m_undo.empty() && m_recording) {
            change(m_value);
            m_redo.clear();
            m_revision = ++m_lastRevision;
        } else {
            Edit(std::move(label), change);
        }
        m_group = group;
        m_groupRevision = m_revision;
    }
    /// Call right after a control bound to the value: a whole drag or typing becomes one step of undo.
    void TrackItem(const std::string& label) {
        if (ImGui::IsItemActivated()) m_beforeChange = m_frameStart;
        if (ImGui::IsItemDeactivatedAfterEdit()) Push(label, m_beforeChange);
    }
    /// The same for a drag drawn by hand, such as a node or a key.
    void BeginDrag() { m_beforeChange = m_value; }
    void EndDrag(std::string label) {
        if (!(m_beforeChange == m_value)) Push(std::move(label), m_beforeChange);
    }

    const std::string* UndoLabel() const { return m_undo.empty() ? nullptr : &m_undo.back().label; }
    const std::string* RedoLabel() const { return m_redo.empty() ? nullptr : &m_redo.back().label; }
    void Undo() { Restore(m_undo, m_redo); }
    void Redo() { Restore(m_redo, m_undo); }

    /// Turned off while the game runs: those changes are temporary and leave no step.
    void Record(bool on) { m_recording = on; }
    /// Forgets the input of this frame after the value was replaced from outside.
    void Rebase() { m_frameStart = m_value; }

    /// The same, and forgets the steps too: the value is another document now.
    void Restart() {
        Rebase();
        m_undo.clear();
        m_redo.clear();
        m_savedRevision = m_revision = ++m_lastRevision;
    }

    bool IsDirty() const { return m_revision != m_savedRevision; }
    void MarkSaved() { m_savedRevision = m_revision; }
    /// Changes whenever the value goes to another step, so that results made from it know when they are old.
    int Revision() const { return m_revision; }

private:
    struct Step {
        std::string label;
        T value;
        int revision = 0;
    };

    void Push(std::string label, T before) {
        if (!m_recording) return;
        m_undo.push_back({std::move(label), std::move(before), m_revision});
        while (m_undo.size() > static_cast<size_t>(GetSettings().Number("history.steps"))) m_undo.erase(m_undo.begin());
        m_redo.clear();
        m_revision = ++m_lastRevision;
    }
    void Restore(std::vector<Step>& from, std::vector<Step>& to) {
        if (from.empty() || !m_recording) return;
        Step step = std::move(from.back());
        from.pop_back();
        to.push_back({step.label, std::move(m_value), m_revision});
        m_value = std::move(step.value);
        m_revision = step.revision;
    }

    T& m_value;
    T m_frameStart;
    T m_beforeChange;
    std::vector<Step> m_undo;
    std::vector<Step> m_redo;
    bool m_recording = true;
    int m_revision = 0;
    int m_savedRevision = 0;
    int m_lastRevision = 0;
    std::string m_group;
    int m_groupRevision = 0;
};

} // namespace next
