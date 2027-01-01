#include "team_page/projects.h"
#include "app/app.h"
#include "app/commands.h"
#include "git/git.h"
#include "platform/files.h"
#include "platform/host.h"
#include "team_page/page_parts.h"
#include "ui/icons.h"
#include "ui/item_names.h"
#include "ui/widgets.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <format>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

namespace next {
namespace {

namespace fs = std::filesystem;

/// Seconds between two questions for the list while somebody looks.
constexpr double kSeen = 1;
/// A large project by a slow line takes long, and the person can stop it.
constexpr std::chrono::hours kMostOfClone{6};
constexpr int kPartLines = 5;
constexpr const char* kRights[] = {"none", "gets", "changes"};
constexpr const char* kWorkFiles[] = {"!*.blend", "!*.spp", "!*.uzp", "!Temp/", "!_tmp/"};
constexpr const char* kAllGoes = "All of this folder goes to the team, private files too: passwords, notes and all that is put there later.";
enum What { kIgnoreFile, kParts, kAll };

int RightOf(const Json& project, const std::string& person) {
    const Json people = project.value("people", Json::object());
    const std::string right = people.contains(person) ? people[person].get<std::string>() : project.value("all", "none");
    return static_cast<int>(std::ranges::find(kRights, right) - std::begin(kRights)) % 3;
}

/// Everybody of the network but who sits here.
std::vector<Json> OthersOf(const App& app) {
    std::vector<Json> others;
    for (const Json& person : app.team.Board().value("people", Json::array()))
        if (!person.value("isMe", false)) others.push_back(person);
    return others;
}

int MyRight(const App& app, const Json& project) {
    for (const Json& person : app.team.Board().value("people", Json::array()))
        if (person.value("isMe", false)) return RightOf(project, person["person"]);
    return 0;
}

std::string Joined(const std::vector<std::string>& texts) {
    std::string all;
    for (const std::string& text : texts) all += (all.empty() ? "" : ", ") + text;
    return all;
}

std::vector<std::string> LinesOf(const std::string& text) {
    std::vector<std::string> lines;
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find('\n', at), text.size());
        std::string line = text.substr(at, end - at);
        const size_t first = line.find_first_not_of(" \t\r"), last = line.find_last_not_of(" \t\r");
        if (first != std::string::npos) lines.push_back(line.substr(first, last - first + 1));
        at = end + 1;
    }
    return lines;
}

/// What of the folder is shared, in words.
std::string PartsText(const Json& parts) {
    std::vector<std::string> in, out;
    for (const std::string part : parts) part.starts_with('!') ? out.push_back(part.substr(1)) : in.push_back(part);
    if (in.empty() && out.empty()) return "the assets that .gitignore names";
    const bool isAll = std::ranges::contains(in, "*");
    return (isAll ? "all of the folder" : Joined(in)) + (out.empty() ? "" : ", without " + Joined(out));
}

bool IsAllOfIt(const Json& parts) { return std::ranges::contains(parts, Json("*")); }

/// A name for a folder out of a text of somebody else.
std::string FolderName(const std::string& text) {
    std::string name;
    for (const char letter : text)
        if (const auto byte = static_cast<unsigned char>(letter); byte >= ' ' && byte != 0x7F && !std::string_view("<>:\"/\\|?*").contains(letter)) name += letter;
    name.erase(0, name.find_first_not_of(". "));
    name.erase(name.find_last_not_of(". ") + 1);
    std::string start = name.substr(0, name.find('.'));
    std::ranges::transform(start, start.begin(), [](unsigned char letter) { return static_cast<char>(std::toupper(letter)); });
    const bool isPort = start.size() == 4 && (start.starts_with("COM") || start.starts_with("LPT"));
    return name.empty() || isPort || start == "CON" || start == "PRN" || start == "AUX" || start == "NUL" ? "project " + name : name;
}

/// A folder inside of a repository is none itself.
ProjectOrigin OwnOrigin(const fs::path& folder) {
    std::error_code problem;
    return fs::exists(folder / ".git", problem) ? OriginOf(folder) : ProjectOrigin{};
}

/// Why this folder cannot be the one of the project, empty when it can.
std::string WhyNot(const Json& project, const fs::path& folder) {
    std::error_code problem;
    const bool isClone = fs::exists(folder / ".git", problem), needsClone = project.value("parts", Json::array()).empty();
    if (!isClone) return needsClone ? "This project comes by git, so pick a clone of it." : "";
    if (!needsClone && project.value("git", "").empty()) return "";
    const ProjectOrigin origin = OriginOf(folder);
    if (origin.isShallow) return "Only the last commits are in " + PathText(folder) + ", so nobody can know if it is this project.";
    return origin.id == project.value("id", "") ? "" : PathText(folder) + " is another project: its first commit is not the one of " + project.value("name", "") + ". Nothing of it is shared.";
}

} // namespace

TeamQuestion UnshareQuestion(const std::string& name, const std::string& id, std::function<void(const Json&)> then) {
    return {"Stop sharing " + name + " from this PC?", "This is for this PC only. Its files stay where they are, and the others keep sharing.", icon::kUsers, "Stop sharing", "team.unshare", {{"id", id}}, std::move(then)};
}

TeamQuestion HaveQuestion(const App& app, const Json& project, const fs::path& folder, std::function<void(const Json&)> then) {
    const Json parts = project.value("parts", Json::array());
    const std::string goes = MyRight(app, project) < 2 ? "Nothing in it goes to the team, as you only get this project." : IsAllOfIt(parts) ? kAllGoes : "What is in it goes to the team too: " + PartsText(parts) + ".";
    return {"Use " + PathText(folder) + " for " + project.value("name", "") + "?", "This folder is not empty. " + goes, icon::kFolderOpen, "Use it", "team.have", {{"id", project["id"]}, {"folder", PathText(folder)}, {"parts", parts}, {"withFiles", true}}, std::move(then)};
}

void TeamProjects::Line(const std::string& text, ImU32 tint) {
    shown.push_back(text);
    ImGui::PushStyleColor(ImGuiCol_Text, tint);
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}

std::string TeamProjects::Sign() const {
    std::string sign = !m_form ? "list" : m_form->isLooked ? "form" : "form that looks";
    for (const Json* list : {&m_known->offered, &m_known->projects})
        for (const Json& each : *list)
            for (const char* field : {"id", "name", "git", "all", "people", "parts", "newParts", "changedBy", "folder", "mayChange"}) sign += each.contains(field) ? each[field].dump(-1, ' ', false, Json::error_handler_t::replace) : "-";
    return sign + m_cloning + m_problem + m_said;
}

Json TeamProjects::State() const { return {{"isKnown", m_known->isKnown}, {"isBusy", IsWorking() || m_origin.IsWorking()}, {"form", m_form ? Json(PathText(m_form->folder)) : Json()}}; }

std::function<void(const Json&)> TeamProjects::AfterPress() {
    return [this](const Json&) { AskAnew(); };
}

void TeamProjects::Ask(App& app) {
    m_known->isAsking = true;
    app.link.Ask("team.projects", Json::object(), [known = std::weak_ptr(m_known), &host = app.host, changes = m_known->changes](const Json& answer, const std::string& problem) {
        const auto now = known.lock();
        if (!now) return;
        now->isAsking = false, now->at = ImGui::GetTime(), now->problem = problem;
        host.Wake();
        if (!problem.empty() || !answer.is_object()) return;
        now->isKnown = true, now->listed = changes, now->problem = answer.value("problem", "");
        now->projects = answer.value("projects", Json::array()), now->offered = answer.value("offered", Json::array());
    });
}

// ─── What the person picks ──────────────────────────────────────────────────

void TeamProjects::Pick(App& app, Purpose purpose, Json project) {
    if (!app.team.MayPress() || IsWorking()) return;
    m_purpose = purpose, m_picked = std::move(project), m_problem.clear(), m_said.clear();
    app.host.PickFolder(m_picking);
}

void TeamProjects::TakePicked(App& app, const fs::path& folder) {
    if (folder.empty()) return;
    if (m_purpose == Purpose::kShare && m_form) {
        m_form->folder = folder, m_form->name = PathText(folder.filename());
        LookAtForm(app);
    } else if (m_purpose == Purpose::kPart && m_form) {
        const fs::path part = folder.lexically_relative(m_form->folder);
        if (part.empty() || part == "." || *part.begin() == "..") m_problem = "Pick a folder inside of " + PathText(m_form->folder) + ".";
        else AddPart("/" + PathText(part) + "/");
    } else if (m_purpose == Purpose::kClone) {
        Clone(app, folder);
    } else if (m_purpose == Purpose::kHave) {
        m_looking.Start([project = m_picked, folder, &host = app.host] {
            std::error_code problem;
            auto candidate = std::make_shared<Candidate>(Candidate{.project = project, .folder = folder, .isEmpty = fs::is_empty(folder, problem), .problem = WhyNot(project, folder)});
            host.Wake();
            return candidate;
        });
    }
}

void TeamProjects::Clone(App& app, const fs::path& parent) {
    const fs::path folder = parent / PathFrom(FolderName(m_picked.value("name", "")));
    std::error_code problem;
    if (fs::exists(folder, problem)) return void(m_problem = PathText(folder) + " is there already. Pick another place, or use it with \"Pick a folder...\".");
    m_cloning = "Cloning into " + PathText(folder), m_stops = std::make_shared<std::atomic<bool>>(false);
    m_looking.Start([project = m_picked, folder, stops = m_stops, &host = app.host] {
        auto candidate = std::make_shared<Candidate>(Candidate{.project = project, .folder = folder, .isCloned = true, .problem = Git::Clone(project.value("git", ""), folder, kMostOfClone, *stops)});
        // The address is a word of somebody else: only the first commit says which project it is
        if (candidate->problem.empty()) candidate->problem = WhyNot(project, folder);
        host.Wake();
        return candidate;
    });
}

void TeamProjects::LookAtForm(App& app) {
    m_form->isLooked = false;
    m_origin.Start([folder = m_form->folder, &host = app.host] {
        auto said = std::make_shared<ProjectOrigin>(OwnOrigin(folder));
        host.Wake();
        return said;
    });
}

void TeamProjects::Update(App& app) {
    if (app.team.Board().value("state", "") != "member") {
        if (m_stops) *m_stops = true;
        if (m_known->isKnown || m_form) m_known = std::make_shared<Known>(), m_form.reset();
        m_candidate.reset(), m_problem.clear(), m_said.clear();
    } else if (m_drawnIn >= ImGui::GetFrameCount() - 1 && !m_known->isAsking) {
        if (const double due = m_known->at ? m_known->at + kSeen : 0; ImGui::GetTime() >= due) Ask(app);
        else app.host.WakeIn(due - ImGui::GetTime());
    }
    if (const auto folder = m_picking.Take()) TakePicked(app, *folder);
    if (const auto origin = m_origin.Take(); origin && m_form) {
        m_form->isLooked = true, m_form->isShallow = (*origin)->isShallow, m_form->id = (*origin)->id, m_form->git = (*origin)->address;
        m_form->what = m_form->id.empty() ? kParts : kIgnoreFile;
    }
    if (const auto looked = m_looking.Take()) m_candidate = *looked, m_cloning.clear(), m_stops.reset();
    if (!m_candidate || !app.team.MayPress() || app.team.IsWaiting()) return; // while an agent has the hands, the person waits
    const Candidate found = *std::exchange(m_candidate, nullptr);
    if (!found.problem.empty()) return void(m_problem = found.problem);
    const auto then = [this, said = found.project.value("name", "") + " is in " + PathText(found.folder) + ". Open the folder, and choose in Assets what to download."](const Json&) { AskAnew(), m_said = said; };
    if (!found.isEmpty && !found.isCloned) return app.team.Ask(HaveQuestion(app, found.project, found.folder, then));
    app.team.Press(app, "team.have", {{"id", found.project["id"]}, {"folder", PathText(found.folder)}, {"parts", found.project.value("parts", Json::array())}, {"withFiles", found.isCloned}}, then);
}

// ─── The form ───────────────────────────────────────────────────────────────

void TeamProjects::Share(App& app, const fs::path& folder) {
    if (!app.team.MayPress()) return;
    m_form.emplace(), m_form->folder = folder, m_form->name = PathText(folder.filename()), m_problem.clear(), m_said.clear();
    if (!folder.empty()) LookAtForm(app);
    app.OpenDocument(kTeamDocument);
}

void TeamProjects::Change(const App& app, const Json& project) {
    Form form;
    form.isNew = false, form.isLooked = true, form.id = project["id"], form.name = project.value("name", ""), form.git = project.value("git", ""), form.folder = PathFrom(project.value("folder", ""));
    const Json waits = project.value("newParts", Json()), parts = waits.is_array() ? waits : project.value("parts", Json::array());
    for (const std::string part : parts) form.parts += part + "\n";
    form.what = parts.empty() ? kIgnoreFile : parts == Json::array({"*"}) ? kAll : kParts;
    const int all = static_cast<int>(std::ranges::find(kRights, project.value("all", "none")) - std::begin(kRights));
    form.right = all == 1 ? 1 : 2;
    for (const Json& person : OthersOf(app)) {
        const int right = form.people[person["person"]] = RightOf(project, person["person"]);
        if (right != all) form.who = 1;
    }
    if (all == 0) form.who = 1;
    form.right -= 1, m_form = std::move(form), m_problem.clear(), m_said.clear();
}

void TeamProjects::AddPart(const std::string& part) {
    if (std::ranges::contains(LinesOf(m_form->parts), part)) return;
    if (!m_form->parts.empty() && !m_form->parts.ends_with('\n')) m_form->parts += '\n';
    m_form->parts += part + "\n";
}

void TeamProjects::Send(App& app) {
    Json people = Json::object(), parts = Json::array();
    if (m_form->who == 1)
        for (const auto& [person, right] : m_form->people)
            if (right) people[person] = kRights[right];
    if (m_form->what == kAll) parts = {"*"};
    else if (m_form->what == kParts) parts = LinesOf(m_form->parts);
    const std::string said = m_form->name + (m_form->isNew ? " is shared." : " is changed.");
    app.team.Press(app, "team.share", {{"folder", m_form->isNew ? PathText(m_form->folder) : ""}, {"name", m_form->name}, {"id", m_form->id}, {"git", m_form->git}, {"all", m_form->who == 1 ? "none" : kRights[m_form->right + 1]}, {"people", people}, {"parts", parts}},
                   [this, said](const Json&) { m_form.reset(), AskAnew(), m_said = said; });
}

void TeamProjects::DrawPeople(App& app) {
    ChoiceField("Who gets it", m_form->who, {"Everybody in the team", "Only some of the team"});
    if (m_form->who == 0) return ChoiceField("They can", m_form->right, {"Get it", "Get it and change it"});
    for (const Json& person : OthersOf(app)) {
        ImGui::PushID(person["person"].get<std::string>().c_str());
        ChoiceField(person["name"].get<std::string>().c_str(), m_form->people[person["person"]], {"Nothing", "Get it", "Get it and change it"});
        ImGui::PopID();
    }
}

void TeamProjects::DrawParts(App& app) {
    ChoiceField("What", m_form->what, {"The assets that .gitignore names", "Only some parts", "All of the folder"});
    if (m_form->what == kIgnoreFile) return Line(m_form->id.empty() ? "This needs a project in git, and this folder has none." : "The code goes by git as before. Each person needs a clone of the project.", m_form->id.empty() ? color::kGold : color::kMuted);
    if (m_form->what == kAll) return Line(kAllGoes, color::kGold);
    Line("One part on each line, as in .gitignore. Creatures/**/Final/ is each folder Final in Creatures, and a ! before it leaves something out.", color::kMuted);
    ImGui::InputTextMultiline("##parts", &m_form->parts, {ImGui::GetContentRegionAvail().x, ImGui::GetTextLineHeight() * kPartLines + 2 * ImGui::GetStyle().FramePadding.y});
    NameItem("Parts");
    if (TextButton(icon::kFolderPlus, "Add a folder...")) Pick(app, Purpose::kPart);
    StayInRow(icon::kX, "Leave out work files");
    if (TextButton(icon::kX, "Leave out work files"))
        for (const char* part : kWorkFiles) AddPart(part);
    Tooltip("Blender, Substance and package files, and the folders Temp and _tmp");
    if (std::ranges::contains(LinesOf(m_form->parts), "*")) Line(kAllGoes, color::kGold);
}

void TeamProjects::DrawForm(App& app) {
    Line(m_form->folder.empty() ? "No folder is picked yet." : PathText(m_form->folder), m_form->folder.empty() ? color::kMuted : color::kText);
    if (m_form->isNew && TextButton(icon::kFolderOpen, m_form->folder.empty() ? "Pick a folder..." : "Another folder...", m_form->folder.empty())) Pick(app, Purpose::kShare);
    std::string wrong;
    if (!m_form->folder.empty()) {
        TextField("Name", "Game", m_form->name, "The name that the team sees");
        DrawPeople(app);
        DrawParts(app);
        const auto others = OthersOf(app);
        const auto count = m_form->who == 0 ? static_cast<long long>(others.size()) : std::ranges::count_if(others, [&](const Json& person) { return m_form->people[person["person"]] > 0; });
        const std::vector<std::string> parts = LinesOf(m_form->parts);
        const auto same = std::ranges::find_if(m_known->offered, [&](const Json& each) { return !m_form->id.empty() && each["id"] == m_form->id; });
        ImGui::Spacing();
        Line(count == 1 ? "1 person gets it." : count ? std::format("{} people get it.", count) : m_form->isNew ? "Nobody gets it yet." : "Nobody gets it any more. What they downloaded stays with them.", color::kText);
        if (!m_form->isLooked) wrong = "Looking at the git of this folder...";
        else if (m_form->isShallow) wrong = "Only the last commits are here, so nobody can know that it is the same project on two PCs. Run \"git fetch --unshallow\" first.";
        else if (m_form->isNew && same != m_known->offered.end()) wrong = (*same).value("by", "") + " shares this project already. Cancel, and pick this folder for it in the list.";
        else if (IsEmpty(m_form->name)) wrong = "Type a name first.";
        else if (m_form->what == kIgnoreFile && m_form->id.empty()) wrong = "Choose what is shared.";
        else if (m_form->what == kParts && std::ranges::all_of(parts, [](const std::string& part) { return part.starts_with('!'); })) wrong = "Add a part that is shared.";
        else if (m_form->isNew && !count) wrong = "Choose who gets it.";
        if (!wrong.empty()) Line(wrong, m_form->isShallow ? color::kGold : color::kMuted);
    }
    DrawWork(app);
    const char* send = m_form->isNew ? "Share" : "Save";
    ImGui::BeginDisabled(m_form->folder.empty() || !wrong.empty() || app.team.IsWaiting() || IsWorking());
    const bool isSent = TextButton(icon::kUsers, send, !m_form->folder.empty());
    ImGui::EndDisabled();
    StayInRow(icon::kX, "Cancel");
    if (TextButton(icon::kX, "Cancel")) return m_problem.clear(), m_form.reset();
    if (isSent) Send(app);
}

// ─── The list ───────────────────────────────────────────────────────────────

void TeamProjects::DrawWork(App& app) {
    if (!m_problem.empty()) Line(m_problem, color::kGold);
    if (!m_said.empty()) Line(m_said, color::kGreen);
    if (m_cloning.empty()) return;
    Line(m_cloning, color::kBlue);
    if (TextButton(icon::kSquare, "Stop") && app.team.MayPress() && m_stops) *m_stops = true;
}

void TeamProjects::DrawOffered(App& app, const Json& project) {
    const std::string git = project.value("git", "");
    Line(project.value("name", ""), color::kText);
    Line(std::format("{} shares it: {}. {}", project.value("by", ""), PartsText(project.value("parts", Json::array())), MyRight(app, project) > 1 ? "You can get it and change it." : "You can get it."), color::kMuted);
    if (!git.empty()) Line(git, color::kMuted);
    const bool needsClone = project.value("parts", Json::array()).empty();
    if (!git.empty()) {
        if (TextButton(icon::kGitBranch, "Clone...", needsClone)) Pick(app, Purpose::kClone, project);
        Tooltip("Asks for the folder in which the new one is made");
        StayInRow(icon::kFolderOpen, "Pick a folder...");
    }
    if (TextButton(icon::kFolderOpen, "Pick a folder...", !needsClone)) Pick(app, Purpose::kHave, project);
    Tooltip(needsClone ? "The clone of this project that you have" : "Where its files go. Nothing comes before you ask for it");
}

void TeamProjects::DrawHere(App& app, const Json& project) {
    const std::string folder = project.value("folder", "");
    const Json parts = project.value("parts", Json::array()), fresh = project.value("newParts", Json());
    std::vector<std::string> names;
    const std::vector<Json> others = OthersOf(app);
    for (const Json& person : others)
        if (RightOf(project, person["person"])) names.push_back(person["name"]);
    Line(project.value("name", ""), color::kText);
    Line(std::format("{} shares it with {}: {}.", project.value("by", ""), names.empty() ? "nobody" : names.size() == others.size() ? "everybody" : Joined(names), PartsText(parts)), color::kMuted);
    Line(folder, color::kMuted);
    if (fresh.is_array()) {
        const std::string by = project.value("changedBy", "");
        Line((by.empty() ? "Other parts of it are shared now." : by + " shares other parts of it now.") + " Until you accept them, the ones before count on this PC.", color::kGold);
        Line("Before: " + PartsText(parts), color::kText);
        Line("Now: " + PartsText(fresh), color::kText);
        if (IsAllOfIt(fresh)) Line(kAllGoes, color::kGold);
        if (TextButton(icon::kCheck, "Accept")) app.team.Press(app, "team.have", {{"id", project["id"]}, {"folder", folder}, {"parts", fresh}, {"withFiles", true}}, AfterPress());
        StayInRow(icon::kPackage, "Assets");
    }
    const bool isOpen = app.HasFolder() && PathText(app.folder).size() == folder.size() && Matches(folder, PathText(app.folder));
    if (TextButton(isOpen ? icon::kPackage : icon::kFolderOpen, isOpen ? "Assets" : "Open folder")) isOpen ? void(RunCommand(app, "side.assets")) : app.OpenFolder(PathFrom(folder));
    if (project.value("mayChange", false)) {
        StayInRow(icon::kPencil, "Change...");
        if (TextButton(icon::kPencil, "Change...")) Change(app, project);
    }
    StayInRow(icon::kX, "Stop sharing...");
    if (TextButton(icon::kX, "Stop sharing...")) app.team.Ask(UnshareQuestion(project.value("name", ""), project["id"], AfterPress()));
}

void TeamProjects::Draw(App& app) {
    shown.clear(), m_drawnIn = ImGui::GetFrameCount();
    if (m_form) return DrawForm(app);
    const Json offered = m_known->offered, projects = m_known->projects; // a press changes them
    if (!m_known->problem.empty()) Line(m_known->problem, color::kGold);
    if (!m_known->isKnown) return Line("Asking the host...", color::kMuted);
    if (offered.empty() && projects.empty() && m_known->listed == m_known->changes) Line("Nobody shares a project yet.", color::kMuted);
    DrawWork(app);
    ImGui::BeginDisabled(IsWorking());
    for (const Json* list : {&offered, &projects})
        for (const Json& project : *list) {
            ImGui::PushID(project["id"].get<std::string>().c_str());
            list == &offered ? DrawOffered(app, project) : DrawHere(app, project);
            ImGui::PopID();
            ImGui::Spacing();
        }
    const bool isShared = std::ranges::any_of(projects, [&](const Json& each) { return Matches(each.value("folder", ""), PathText(app.folder)); });
    if (app.HasFolder() && !isShared) {
        if (TextButton(icon::kUsers, "Share this folder...")) Share(app, app.folder);
        StayInRow(icon::kFolderOpen, "Share another folder...");
    }
    if (TextButton(icon::kFolderOpen, "Share another folder...")) Share(app, {});
    ImGui::EndDisabled();
}

} // namespace next
