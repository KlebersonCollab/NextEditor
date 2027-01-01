#pragma once
#include "platform/later.h"
#include "team_page/assets_desk.h"
#include "team_page/team_question.h"
#include <atomic>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace next {

class App;

/// The question before this PC stops sharing a project.
TeamQuestion UnshareQuestion(const std::string& name, const std::string& id, std::function<void(const Json&)> then = {});
/// The question before a folder that is not empty gets a project of somebody else.
TeamQuestion HaveQuestion(const App& app, const Json& project, const std::filesystem::path& folder, std::function<void(const Json&)> then = {});

/// The shared projects on the page Team: those that wait for a folder, those that have one, and the form that shares one. All that it
/// does begins with a press of the person. See docs/specs/team-network.md.
class TeamProjects {
public:
    /// Once in each frame: what was picked, looked at or cloned goes on here, also while another page is open.
    void Update(App& app);
    /// The list, or the form in its place.
    void Draw(App& app);
    /// Opens the page with the form for this folder.
    void Share(App& app, const std::filesystem::path& folder);
    const char* Title() const { return !m_form ? "Projects" : m_form->isNew ? "Share a folder" : "Change what is shared"; }
    /// Another one when the buttons are at other places or do other things.
    std::string Sign() const;
    /// For a check.
    Json State() const;
    /// The texts that were drawn last.
    std::vector<std::string> shown;

private:
    struct Known {
        Json projects = Json::array(), offered = Json::array();
        bool isAsking = false, isKnown = false;
        double at = 0;
        /// The presses that changed the list, and how many of them were done when the list here was asked for.
        int changes = 0, listed = -1;
        std::string problem;
    };
    struct Form {
        bool isNew = true;
        std::string id, name, git, parts;
        std::filesystem::path folder;
        bool isLooked = false, isShallow = false;
        /// Which choice: all or persons, gets or changes, and .gitignore, parts or all of the folder.
        int who = 0, right = 1, what = 1;
        /// By the number of the person: nothing, gets or changes.
        std::map<std::string, int> people;
    };
    /// What the folder that the person picks is for.
    enum class Purpose { kShare, kPart, kHave, kClone };
    /// A folder that was looked at for a project of somebody else.
    struct Candidate {
        Json project;
        std::filesystem::path folder;
        bool isEmpty = false, isCloned = false;
        std::string problem;
    };

    void Ask(App& app);
    /// A press changed what the host has: the list is asked for at once.
    void AskAnew() { m_known->at = 0, ++m_known->changes; }
    void Pick(App& app, Purpose purpose, Json project = nullptr);
    void TakePicked(App& app, const std::filesystem::path& folder);
    void Clone(App& app, const std::filesystem::path& parent);
    void LookAtForm(App& app);
    void AddPart(const std::string& part);
    void Change(const App& app, const Json& project);
    void Send(App& app);
    void DrawForm(App& app);
    void DrawPeople(App& app);
    void DrawParts(App& app);
    void DrawOffered(App& app, const Json& project);
    void DrawHere(App& app, const Json& project);
    void DrawWork(App& app);
    void Line(const std::string& text, ImU32 tint);
    bool IsWorking() const { return m_picking.IsWorking() || m_looking.IsWorking() || m_candidate; }
    std::function<void(const Json&)> AfterPress();

    std::shared_ptr<Known> m_known = std::make_shared<Known>();
    std::optional<Form> m_form;
    Later<std::filesystem::path> m_picking;
    Purpose m_purpose = Purpose::kShare;
    Json m_picked;
    Later<std::shared_ptr<ProjectOrigin>> m_origin;
    Later<std::shared_ptr<Candidate>> m_looking;
    std::shared_ptr<Candidate> m_candidate;
    std::shared_ptr<std::atomic<bool>> m_stops;
    std::string m_cloning, m_problem, m_said;
    int m_drawnIn = -2;
};

} // namespace next
