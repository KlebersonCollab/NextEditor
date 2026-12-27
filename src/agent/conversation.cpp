#include "agent/conversation.h"
#include "agent/agent_words.h"
#include "app/app.h"
#include "code/editor_code.h"
#include "platform/files.h"
#include "platform/host.h"
#include "settings/settings.h"
#include <algorithm>
#include <chrono>
#include <format>
#include <imgui.h>

namespace next {
namespace {

using Kind = ChatEntry::Kind;

/// Enough for the last hours of a long conversation. The rest is read when the person asks for it.
constexpr uintmax_t kLargestRead = 24 * 1024 * 1024;
/// A conversation that somebody else wrote to since then may still be open there. Two writers would ruin its file.
constexpr auto kOthersWork = std::chrono::minutes(2);
constexpr double kStopsWithin = 6;
/// Name of what Claude Code asks the editor before each tool that reads or changes a file.
constexpr const char* kBeforeFile = "before-file";
/// Claude Code says this in every problem that a login solves.
constexpr const char* kAsksLogin = "/login";
constexpr const char* kStop = "The user doesn't want to proceed with this tool use. The tool use was rejected. Stop what you are doing and wait for the user to tell you how to proceed.";

Json TextBlock(const std::string& text) { return {{"type", "text"}, {"text", text}}; }

std::string LostText(const std::vector<std::string>& names) {
    std::string list;
    for (const std::string& name : names) list += (list.empty() ? "" : ", ") + name;
    return "<system-reminder>These agents ended before their work was done, because the process of the conversation ended: " + list + ". They will not report. Start again those that are still needed.</system-reminder>";
}

/// How a path is named in a message, so that Claude Code finds it.
std::string Mention(const std::string& path) { return path.contains(' ') ? "@\"" + path + "\"" : "@" + path; }

Json ContentOf(const Draft& draft) {
    Json content = Json::array();
    if (!draft.seen.empty()) content.push_back(TextBlock(draft.seen));
    std::string text;
    for (const Attachment& attachment : draft.attachments) {
        if (attachment.kind == Attachment::Kind::File) text += Mention(attachment.text) + " ";
        if (attachment.kind == Attachment::Kind::Text) content.push_back(TextBlock(std::format("<editor_context name=\"{}\">{}</editor_context>", attachment.name, attachment.text)));
        if (attachment.kind == Attachment::Kind::Picture) content.push_back({{"type", "image"}, {"source", {{"type", "base64"}, {"media_type", attachment.media}, {"data", attachment.data}}}});
    }
    text += draft.text;
    if (!text.empty()) content.push_back(TextBlock(text));
    return content;
}

/// "You've hit your session limit, resets 3:45pm". Too many requests at once is another thing, and passes by itself.
bool IsLimitText(const std::string& text) { return text.contains("limit") && (text.contains("You've hit your") || text.contains("You've reached your") || text.contains("usage limit reached")); }

std::string ResultText(const Json& result) {
    if (std::string text = TextOf(result, "result"); !text.empty()) return text;
    std::string text;
    for (const Json& each : PartOf(result, "errors"))
        if (each.is_string()) text += (text.empty() ? "" : "\n") + each.get<std::string>();
    const std::string kind = TextOf(result, "subtype");
    return !text.empty() ? text : kind.empty() || kind == "success" ? "Claude Code stopped without saying why" : "Claude Code stopped: " + kind;
}

bool IsSameFolder(const std::filesystem::path& a, const std::filesystem::path& b) { return (a / "").lexically_normal() == (b / "").lexically_normal(); }

bool IsFresh(const std::filesystem::path& file) {
    std::error_code problem;
    const auto written = std::filesystem::last_write_time(file, problem);
    return !problem && std::filesystem::file_time_type::clock::now() - written < kOthersWork;
}

/// What the person wrote in a file and did not save goes to the disk before Claude Code reads or changes that file. Not
/// when another program changed it meanwhile: the person decides about that. A scene, a material and an animation have
/// operations of their own, which see them as they are on the screen.
void SaveForTool(App& app, const Json& input) {
    const std::filesystem::path file = PathFrom(TextOf(input, "file_path"));
    if (file.empty() || !app.info || !GetSettings().On("agent.autosave")) return;
    for (const Document& document : app.documents) {
        auto* code = app.IsDirty(document) ? dynamic_cast<CodeEditor*>(document.editor.get()) : nullptr;
        std::error_code problem;
        if (code && std::filesystem::equivalent(app.Resolve(code->Path()), file, problem) && code->CanSaveAlone()) code->Save(app);
    }
}

ModelChoice ModelFrom(const Json& json) {
    ModelChoice model{TextOf(json, "value"), TextOf(json, "displayName"), TextOf(json, "description"), {}, FlagOf(json, "supportsAutoMode")};
    for (const Json& effort : PartOf(json, "supportedEffortLevels"))
        if (effort.is_string()) model.efforts.push_back(effort.get<std::string>());
    return model;
}

} // namespace

const std::vector<AgentMode>& AgentModes() {
    static const std::vector<AgentMode> modes = {{"default", "Ask before edits", "Claude asks before it changes a file or the scene, or runs a command"},
                                                 {"acceptEdits", "Edit automatically", "Claude changes files and the scene without asking. Commands are still asked"},
                                                 {"plan", "Plan mode", "Claude looks at the project and shows a plan before it changes anything"},
                                                 {"auto", "Auto mode", "Claude decides by itself what is safe, and asks about the rest"},
                                                 {"bypassPermissions", "Bypass permissions", "Nothing is asked, not even a command that can delete work"}};
    return modes;
}

// ─── What it is ─────────────────────────────────────────────────────────────

Json Conversation::Saved() const {
    return {{"session", m_session}, {"account", m_account}, {"title", m_title}, {"named", m_isNamed}, {"earlier", m_earlier}, {"mode", m_mode}, {"model", m_model}, {"effort", m_effort}, {"draft", draft.text}};
}

void Conversation::Restore(const Json& saved) {
    m_isNamed = FlagOf(saved, "named");
    m_mode = TextOf(saved, "mode"), m_model = TextOf(saved, "model"), m_effort = TextOf(saved, "effort");
    for (const Json& each : PartOf(saved, "earlier"))
        if (each.is_string()) m_earlier.push_back(each.get<std::string>());
    draft.text = TextOf(saved, "draft");
    const std::string session = TextOf(saved, "session"), account = TextOf(saved, "account");
    const Account* owner = m_shared.accounts.Find(account);
    if (session.empty() || !owner) return;
    PastConversation past;
    past.session = session, past.account = account, past.title = TextOf(saved, "title");
    past.file = FindConversation(m_shared.accounts.FolderOf(*owner), session);
    m_shared.written.insert(session);
    if (!past.file.empty()) Open(past);
}

void Conversation::Open(const PastConversation& past) {
    m_session = past.session, m_account = past.account, m_file = past.file, m_title = past.title;
    m_reading.Start([file = m_file] { return ReadTranscript(file, kLargestRead); });
}

void Conversation::ReadAll() {
    if (!m_file.empty() && !m_isWorking) m_reading.Start([file = m_file] { return ReadTranscript(file, 0); });
}

void Conversation::TakePast(ReadConversation read) {
    m_timeline.Clear();
    for (const Json& message : read.messages) m_timeline.Take(message, true);
    m_timeline.EndTurn();
    m_isCut = read.isCut;
    if (!m_isNamed && (read.hasName || m_title.empty())) m_title = read.title;
    if (!read.problem.empty()) m_timeline.Add(Kind::Problem, read.problem);
}

void Conversation::Rename(const std::string& title) {
    m_title = title, m_isNamed = true;
    if (m_process.IsRunning()) m_process.Ask({{"subtype", "rename_session"}, {"title", title}});
    Changed();
}

void Conversation::GiveBack(Draft given) {
    if (given.IsEmpty()) return;
    draft.text = given.text + (given.text.empty() || draft.text.empty() ? "" : "\n") + draft.text;
    draft.attachments.insert(draft.attachments.begin(), std::make_move_iterator(given.attachments.begin()), std::make_move_iterator(given.attachments.end()));
}

double Conversation::WorkingSeconds() const { return m_isWorking ? ImGui::GetTime() - m_workingSince : 0; }

// ─── The process ────────────────────────────────────────────────────────────

bool Conversation::Start(App& app) {
    if (m_process.IsRunning()) return true;
    const Settings& settings = GetSettings();
    const Account& account = m_shared.accounts.InUse();
    ClaudeStart start;
    start.program = m_shared.program, start.account = account.folder, start.folder = m_folder;
    start.server = app.EngineFile("editor/python/nexteditor_mcp.py");
    if (settings.On("agent.engine"))
        for (const std::filesystem::path& other : {app.info->folder, app.EngineFile("")})
            if (!IsSameFolder(other, m_folder)) start.moreFolders.push_back(other);
    start.model = m_model, start.effort = m_effort, start.mode = m_mode;
    start.canBypass = m_canBypass = settings.On("agent.bypass");
    start.suggests = settings.On("agent.suggestions");
    const bool isElsewhere = !m_cut && !m_file.empty() && !m_shared.written.contains(m_session) && IsFresh(m_file);
    start.goesOn = !m_cut && !m_file.empty() && m_account == account.Id() && !isElsewhere;
    start.session = start.goesOn ? m_session : NewUuid();
    if (!start.goesOn && !(m_cut && m_cut->empty())) start.from = m_file, start.until = m_cut.value_or("");
    if (const std::string problem = m_process.Start(start); !problem.empty()) return m_timeline.Add(Kind::Problem, problem), false;
    m_nextSession = start.session;
    if (isElsewhere) m_session.clear(), m_timeline.Add(Kind::Notice, "Another program wrote to this conversation a moment ago, so it goes on here as a copy");
    m_processAccount = account.Id();
    AskAbilities();
    app.Log(LogLevel::Info, "Agent", "Claude Code started with the account " + account.name);
    return true;
}

void Conversation::AskAbilities() {
    const Json hooks = {{"PreToolUse", Json::array({{{"matcher", "Read|Edit|MultiEdit|Write"}, {"hookCallbackIds", Json::array({kBeforeFile})}}})}};
    m_process.Ask({{"subtype", "initialize"}, {"hooks", hooks}}, [this](const Json& answer, const std::string&) {
        if (!PartOf(answer, "models").empty()) {
            m_shared.models.clear();
            for (const Json& each : PartOf(answer, "models")) m_shared.models.push_back(ModelFrom(each));
        }
        if (PartOf(answer, "commands").empty()) return;
        m_shared.commands.clear();
        for (const Json& each : PartOf(answer, "commands")) m_shared.commands.push_back({TextOf(each, "name"), TextOf(each, "description"), TextOf(each, "argumentHint")});
    });
}

void Conversation::KeepFile() {
    if (m_nextSession.empty() || (m_nextSession == m_session && !m_file.empty())) return;
    const Account* account = m_shared.accounts.Find(m_processAccount);
    const std::filesystem::path file = account ? FindConversation(m_shared.accounts.FolderOf(*account), m_nextSession) : std::filesystem::path();
    if (file.empty()) return;
    if (!m_session.empty() && m_session != m_nextSession) m_earlier.push_back(m_session);
    m_session = m_nextSession, m_account = m_processAccount, m_file = file;
    m_cut.reset();
    m_shared.written.insert(m_session);
    Changed();
}

void Conversation::CloseProcess() {
    KeepFile();
    std::ranges::move(m_timeline.EndProcess(), std::back_inserter(m_lostAgents));
    m_process.End();
    m_nextSession.clear();
}

void Conversation::Update(App& app) {
    if (std::optional<ReadConversation> read = m_reading.Take()) TakePast(std::move(*read));
    if (!m_nextSession.empty()) {
        const bool isAlive = m_process.IsRunning(); // asked before reading, so that the last lines are not lost
        for (const Json& message : m_process.Read()) Take(app, message);
        if (!isAlive && !m_process.IsRunning() && !m_nextSession.empty()) {
            const bool isStrange = m_isWorking && !m_isInterrupted;
            const std::string words = m_process.LastWords().empty() ? std::format("Claude Code ended with code {}", m_process.ExitCode()) : m_process.LastWords();
            CloseProcess();
            EndTurn();
            if (isStrange) m_timeline.Add(Kind::Problem, words);
        }
    }
    if (m_rewinds) GiveBack(RewindTo(*std::exchange(m_rewinds, {})));
    if (m_stopBy > 0 && ImGui::GetTime() > m_stopBy) { // it does not listen any more
        CloseProcess();
        EndTurn();
        m_timeline.Add(Kind::Notice, "Interrupted");
    }
    if (m_leaves && !m_isWorking && (m_isBlocked || m_timeline.Agents().empty()) && std::ranges::all_of(m_queue, &Queued::isHeld)) Leave(app);
    if (m_isWorking || IsReading() || m_process.IsRunning()) app.host.Wake();
}

// ─── Messages of the person ─────────────────────────────────────────────────

void Conversation::Show(const Queued& message) {
    ChatEntry& entry = m_timeline.Add(Kind::Person, message.draft.text);
    entry.id = message.id;
    entry.attachments = message.draft.attachments;
}

void Conversation::Send(App& app, std::vector<Queued> messages) {
    if (messages.empty()) return;
    const bool isInLine = m_isWorking;
    if (!isInLine) m_open.clear(), m_didSomething = m_isInterrupted = m_isLimited = m_isBlocked = false, m_workingSince = ImGui::GetTime();
    const bool isThere = Start(app);
    for (Queued& message : messages) {
        message.isHeld = false;
        if (isThere && !m_lostAgents.empty() && message.content.is_array()) message.content.insert(message.content.begin(), TextBlock(LostText(std::exchange(m_lostAgents, {}))));
        if (isThere) m_process.Send({{"type", "user"}, {"uuid", message.id}, {"message", {{"role", "user"}, {"content", message.content}}}});
        (isInLine ? m_queue : m_open).push_back(std::move(message)); // also when it did not start, to send it again later
    }
    m_isWorking = isThere;
    m_suggestion.clear();
}

void Conversation::Say(App& app, Draft said) {
    Json content = ContentOf(said);
    Queued message{NewUuid(), std::move(content), std::move(said), m_leaves};
    if (m_leaves) return m_queue.push_back(std::move(message)); // the next account gets it
    const std::string text = message.draft.text;
    if (!m_isWorking) Show(message);
    Send(app, {std::move(message)});
    if (m_title.empty() && m_process.IsRunning()) AskTitle(text);
}

void Conversation::AskTitle(const std::string& text) {
    m_title = text.substr(0, text.find('\n'));
    m_process.Ask({{"subtype", "generate_session_title"}, {"description", text}, {"persist", true}}, [this](const Json& answer, const std::string&) {
        if (const std::string title = TextOf(answer, "title"); !title.empty() && !m_isNamed) m_title = title, Changed();
    });
}

void Conversation::TakeBack(size_t index) {
    if (index >= m_queue.size()) return;
    if (m_queue[index].isHeld) return void(m_queue.erase(m_queue.begin() + static_cast<std::ptrdiff_t>(index)));
    m_process.Ask({{"subtype", "cancel_async_message"}, {"message_uuid", m_queue[index].id}}, [this, id = m_queue[index].id](const Json& answer, const std::string&) {
        if (FlagOf(answer, "cancelled")) std::erase_if(m_queue, [&](const Queued& each) { return each.id == id; });
    });
}

void Conversation::Interrupt() {
    for (size_t i = m_questions.size(); i-- > 0;) Refuse(i, "");
    m_isInterrupted = true;
    m_stopBy = ImGui::GetTime() + kStopsWithin;
    m_process.Ask({{"subtype", "interrupt"}, {"cancel_queued", true}});
}

void Conversation::Stop() {
    if (!m_isWorking || IsStopping()) return;
    Draft given;
    for (Queued& message : std::exchange(m_queue, {})) {
        given.text += (given.text.empty() ? "" : "\n") + message.draft.text;
        std::ranges::move(message.draft.attachments, std::back_inserter(given.attachments));
    }
    GiveBack(std::move(given));
    m_leaves = m_goesOnThere = false;
    Interrupt();
}

void Conversation::EndTurn() {
    m_timeline.EndTurn();
    m_questions.clear();
    m_status.clear();
    m_isWorking = false;
    m_stopBy = 0;
}

void Conversation::Repeat(App& app, const std::string& notice) {
    if (!CanContinue()) return;
    std::vector<Queued> open = std::exchange(m_open, {});
    CloseProcess();
    if (m_didSomething) {
        m_timeline.Add(Kind::Notice, notice.empty() ? "Going on from where it stopped" : notice + ". Going on from where it stopped");
        Send(app, {Queued{NewUuid(), Json::array({TextBlock(kGoOn)}), {}, false}});
        m_didSomething = true; // until the request ends well, what was done before still counts
        return;
    }
    // Nothing came back, so the request goes again as if it was never sent, and the history has it once.
    std::vector<ChatEntry>& entries = m_timeline.Entries();
    const auto first = std::ranges::find_if(entries, [&](const ChatEntry& entry) { return entry.kind == Kind::Person && entry.id == open.front().id; });
    if (first != entries.end()) m_cut = first->before, m_timeline.CutFrom(static_cast<size_t>(first - entries.begin()));
    if (!notice.empty()) m_timeline.Add(Kind::Notice, notice);
    for (Queued& message : open) message.id = NewUuid(), Show(message);
    Send(app, std::move(open));
}

// ─── Another account ────────────────────────────────────────────────────────

void Conversation::FollowAccount(App& app, bool now) {
    if (m_nextSession.empty() && !m_isBlocked) return; // the next message starts with the account in use anyway
    if (m_processAccount == m_shared.accounts.InUse().Id() && !m_isBlocked) { // the person changed back before it left
        m_leaves = m_goesOnThere = false;
        return m_isWorking ? void() : SendHeld(app);
    }
    if (!m_isWorking && (now || m_isBlocked || m_timeline.Agents().empty())) return Leave(app);
    m_leaves = true;
    for (const Queued& message : m_queue) {
        if (message.isHeld) continue;
        m_process.Ask({{"subtype", "cancel_async_message"}, {"message_uuid", message.id}}, [this, id = message.id](const Json& answer, const std::string&) {
            const auto found = std::ranges::find(m_queue, id, &Queued::id);
            if (found != m_queue.end() && FlagOf(answer, "cancelled")) found->isHeld = true;
        });
    }
    if (!now || !m_isWorking || IsStopping()) return;
    m_goesOnThere = true;
    Interrupt();
}

void Conversation::Leave(App& app) {
    const bool goesOn = (std::exchange(m_goesOnThere, false) || m_isBlocked) && CanContinue();
    const std::string& notice = m_shared.accountNews;
    m_leaves = m_isBlocked = false;
    CloseProcess();
    if (goesOn) Repeat(app, notice);
    else if (!m_timeline.Entries().empty()) m_timeline.Add(Kind::Notice, notice);
    SendHeld(app);
}

void Conversation::SendHeld(App& app) {
    std::vector<Queued> held = std::exchange(m_queue, {});
    if (!m_isWorking)
        for (const Queued& message : held) Show(message);
    Send(app, std::move(held));
}

// ─── What Claude Code says ──────────────────────────────────────────────────

void Conversation::Take(App& app, const Json& message) {
    const std::string type = TextOf(message, "type"), subtype = TextOf(message, "subtype");
    hasNews = true;
    if (type == "control_request") return TakeRequest(app, message);
    if (type == "control_cancel_request") return void(std::erase_if(m_questions, [&](const Question& question) { return question.request == TextOf(message, "request_id"); }));
    if (type == "command_lifecycle") return TakeLifecycle(message);
    if (type == "rate_limit_event") return TakeLimit(PartOf(message, "rate_limit_info"));
    if (type == "prompt_suggestion") return void(m_suggestion = TextOf(message, "suggestion"));
    if (type == "result") return TakeResult(message);
    // An agent that ends behind the answer makes Claude go on by itself, with no message of the person.
    if (!m_isWorking && ((type == "system" && subtype == "init") || (type == "stream_event" && TextOf(PartOf(message, "event"), "type") == "message_start"))) BeginTurn();
    if (type == "system" && subtype == "init") m_modelInUse = TextOf(message, "model");
    if (type == "system" && subtype == "session_title_changed" && !m_isNamed) m_title = TextOf(message, "title"), Changed();
    if (type == "system" && subtype == "status") {
        m_status = TextOf(message, "status");
        if (const std::string mode = TextOf(message, "permissionMode"); !mode.empty()) m_mode = mode;
    }
    const Timeline::News news = m_timeline.Take(message, false);
    m_didSomething |= news.didSomething;
    if (news.didSomething) KeepFile();
    if (news.changedFiles) app.ScanNow();
}

void Conversation::BeginTurn() {
    m_open.clear();
    m_didSomething = false, m_isWorking = true, m_workingSince = ImGui::GetTime();
}

void Conversation::TakeLifecycle(const Json& message) {
    const std::string id = TextOf(message, "command_uuid");
    const auto found = std::ranges::find(m_queue, id, &Queued::id);
    if (found == m_queue.end() || TextOf(message, "state") != "started") return;
    // It is part of the turn from now on, in the middle of an answer or as the next one.
    if (!m_isWorking) BeginTurn();
    Show(*found);
    m_open.push_back(std::move(*found));
    m_queue.erase(found);
}

void Conversation::TakeLimit(const Json& info) {
    if (Account* account = m_shared.accounts.Find(m_processAccount)) m_shared.accounts.TakeLimit(*account, info);
    m_isLimited |= TextOf(info, "status") == "rejected" && !FlagOf(info, "isUsingOverage"); // with extra usage it goes on
}

void Conversation::TakeResult(const Json& result) {
    KeepFile();
    const std::string text = ResultText(result);
    const bool failed = FlagOf(result, "is_error"), wasInterrupted = std::exchange(m_isInterrupted, false);
    EndTurn();
    const auto endsWith = [&](Kind kind) { return !m_timeline.Entries().empty() && m_timeline.Entries().back().kind == kind; };
    m_isBlocked = failed && !wasInterrupted && (m_isLimited || IsLimitText(text));
    if (Account* account = m_shared.accounts.Find(m_processAccount)) {
        if (m_isBlocked) m_shared.accounts.TakeRefusal(*account);
        else if (!failed && account == &m_shared.accounts.InUse()) account->isSpent = false;
        else if (failed && !wasInterrupted && text.contains(kAsksLogin)) account->state = Account::State::Out;
    }
    if (wasInterrupted && !endsWith(Kind::Notice)) m_timeline.Add(Kind::Notice, "Interrupted");
    if (failed && !wasInterrupted && !endsWith(Kind::Problem)) m_timeline.Add(Kind::Problem, text);
    // What did not end well can be sent again. What the person stopped cannot, unless it goes on with another account.
    if (wasInterrupted ? !m_goesOnThere : !failed) m_open.clear();
    AskMeters();
    Changed();
}

void Conversation::AskMeters() {
    m_process.Ask({{"subtype", "get_context_usage"}, {"detail", "summary"}}, [this](const Json& answer, const std::string& problem) {
        if (!problem.empty()) return;
        m_context = {NumberOf(answer, "totalTokens"), NumberOf(answer, "maxTokens"), {}};
        for (const Json& part : PartOf(answer, "categories"))
            if (const double tokens = NumberOf(part, "tokens"); tokens > 0) m_context.parts.emplace_back(TextOf(part, "name"), tokens);
    });
    m_process.Ask({{"subtype", "get_usage"}}, [this, id = m_processAccount](const Json& answer, const std::string&) {
        if (Account* account = m_shared.accounts.Find(id)) Accounts::TakeUsage(*account, answer);
    });
}

// ─── Questions ──────────────────────────────────────────────────────────────

void Conversation::TakeRequest(App& app, const Json& message) {
    const std::string request = TextOf(message, "request_id");
    const Json& asked = PartOf(message, "request");
    if (TextOf(asked, "subtype") == "hook_callback" && TextOf(asked, "callback_id") == kBeforeFile) {
        SaveForTool(app, PartOf(PartOf(asked, "input"), "tool_input"));
        return m_process.Answer(request, {{"continue", true}});
    }
    if (TextOf(asked, "subtype") != "can_use_tool")
        return m_process.Send({{"type", "control_response"}, {"response", {{"subtype", "error"}, {"request_id", request}, {"error", "The editor does not answer this"}}}});
    Question question;
    question.request = request;
    question.id = TextOf(asked, "tool_use_id"), question.tool = TextOf(asked, "tool_name");
    question.input = PartOf(asked, "input"), question.rules = PartOf(asked, "permission_suggestions"), question.reason = TextOf(asked, "decision_reason");
    m_timeline.ToolOf(question.id, question.tool, question.input).tool.state = ToolUse::State::Asking;
    m_questions.push_back(question);
    if (!IsOwnTool(question.tool)) return;
    // The operations of the editor are known here, and those that only look are never worth a question.
    const AgentEffect effect = EffectOf(question.tool, question.input);
    const bool isFree = m_mode == "bypassPermissions" || effect == AgentEffect::Looks || (effect == AgentEffect::Changes && (m_mode == "acceptEdits" || m_mode == "auto"));
    if (m_mode == "plan" && effect != AgentEffect::Looks) Refuse(m_questions.size() - 1, "The person is in plan mode: look, and present the plan before you change anything.");
    else if (isFree) Allow(m_questions.size() - 1, nullptr, nullptr);
}

void Conversation::Allow(size_t index, const Json& rules, const Json& input) {
    if (index >= m_questions.size()) return;
    const Question question = std::move(m_questions[index]);
    m_questions.erase(m_questions.begin() + static_cast<std::ptrdiff_t>(index));
    Json answer = {{"behavior", "allow"}, {"updatedInput", input.is_object() ? input : question.input}};
    if (rules.is_array() && !rules.empty()) answer["updatedPermissions"] = rules;
    m_process.Answer(question.request, answer);
    if (ChatEntry* entry = m_timeline.FindTool(question.id)) entry->tool.state = ToolUse::State::Working, ++entry->revision;
    for (const Json& rule : rules)
        if (TextOf(rule, "type") == "setMode") m_mode = TextOf(rule, "mode");
}

void Conversation::Refuse(size_t index, const std::string& message) {
    if (index >= m_questions.size()) return;
    const Question question = std::move(m_questions[index]);
    m_questions.erase(m_questions.begin() + static_cast<std::ptrdiff_t>(index));
    m_process.Answer(question.request, {{"behavior", "deny"}, {"message", message.empty() ? kStop : message}, {"interrupt", message.empty()}});
    m_isInterrupted |= message.empty();
    if (ChatEntry* entry = m_timeline.FindTool(question.id)) entry->tool.state = ToolUse::State::Refused, ++entry->revision;
}

// ─── In the middle ──────────────────────────────────────────────────────────

void Conversation::SetMode(const std::string& mode) {
    m_mode = mode;
    Changed();
    if (!m_process.IsRunning()) return;
    if (mode == "bypassPermissions" && !m_canBypass && !m_isWorking) return CloseProcess(); // the next message starts one that can
    m_process.Ask({{"subtype", "set_permission_mode"}, {"mode", mode}}, [this](const Json&, const std::string& problem) {
        if (!problem.empty()) m_timeline.Add(Kind::Problem, problem), m_mode = "default";
    });
}

void Conversation::SetModel(const std::string& model) {
    m_model = model;
    if (m_process.IsRunning()) m_process.Ask({{"subtype", "set_model"}, {"model", model.empty() ? "default" : model}});
    Changed();
}

void Conversation::SetEffort(const std::string& effort) {
    m_effort = effort;
    if (m_process.IsRunning()) m_process.Ask({{"subtype", "apply_flag_settings"}, {"settings", {{"effortLevel", effort.empty() ? Json() : Json(effort)}}}});
    Changed();
}

void Conversation::AskServers(App& app) {
    if (!Start(app)) return;
    m_process.Ask({{"subtype", "mcp_status"}}, [this](const Json& answer, const std::string&) {
        m_servers.clear();
        for (const Json& each : PartOf(answer, "mcpServers")) m_servers.push_back({TextOf(each, "name"), TextOf(each, "status"), TextOf(each, "error"), TextOf(each, "scope")});
    });
}

void Conversation::ChangeServer(const std::string& name, bool isOn) { m_process.Ask({{"subtype", "mcp_toggle"}, {"serverName", name}, {"enabled", isOn}}); }
void Conversation::ReconnectServer(const std::string& name) { m_process.Ask({{"subtype", "mcp_reconnect"}, {"serverName", name}}); }
void Conversation::StopTask(const std::string& task) {
    for (RunningAgent& agent : m_timeline.Agents())
        if (agent.task == task) agent.isStopping = true;
    m_process.Ask({{"subtype", "stop_task"}, {"task_id", task}}, [this, task](const Json&, const std::string& problem) {
        if (problem.empty()) return;
        for (RunningAgent& agent : m_timeline.Agents())
            if (agent.task == task) agent.isStopping = false;
    });
}

void Conversation::AskAside(App& app, const std::string& text) {
    if (!Start(app)) return;
    m_timeline.Add(Kind::Notice, "Beside the conversation: " + text);
    m_process.Ask({{"subtype", "side_question"}, {"question", text}}, [this](const Json& answer, const std::string& problem) {
        m_timeline.Add(problem.empty() ? Kind::Local : Kind::Problem, problem.empty() ? TextOf(answer, "response") : problem);
    });
}

// ─── Going back ─────────────────────────────────────────────────────────────

void Conversation::RewindFiles(App& app, size_t index, bool isAll) {
    if (index >= m_timeline.Entries().size() || m_isWorking || !Start(app)) return;
    m_process.Ask({{"subtype", "rewind_files"}, {"user_message_id", m_timeline.Entries()[index].id}}, [this, index, isAll](const Json& answer, const std::string& problem) {
        if (!problem.empty() || !FlagOf(answer, "canRewind")) {
            const std::string reason = problem.empty() ? TextOf(answer, "error") : problem;
            return void(m_timeline.Add(Kind::Problem, "The files were not changed. " + (reason.empty() ? "Claude Code has no copy of them from that moment" : reason)));
        }
        if (isAll) return void(m_rewinds = index); // the process that answers now ends with it, so not in the middle of its answer
        const size_t files = PartOf(answer, "filesChanged").size();
        m_timeline.Add(Kind::Notice, files ? std::format("{} file{} as before that message", files, files == 1 ? " is" : "s are") : "No file had changed since that message");
    });
}

Draft Conversation::RewindTo(size_t index) {
    if (index >= m_timeline.Entries().size() || m_isWorking) return {};
    const ChatEntry entry = m_timeline.Entries()[index];
    CloseProcess();
    m_cut = entry.before;
    m_open.clear();
    m_isBlocked = false;
    m_timeline.CutFrom(index);
    m_context = {};
    return {entry.text, entry.attachments, ""};
}

std::unique_ptr<Conversation> Conversation::ForkAt(size_t index) const {
    auto fork = std::make_unique<Conversation>(m_shared, m_folder);
    fork->m_timeline = m_timeline;
    fork->m_file = m_file, fork->m_account = m_account;
    fork->m_mode = m_mode, fork->m_model = m_model, fork->m_effort = m_effort;
    fork->m_title = m_title, fork->m_isNamed = m_isNamed;
    fork->m_timeline.EndTurn();
    if (index >= m_timeline.Entries().size()) {
        fork->m_cut = m_timeline.Last();
        return fork;
    }
    const ChatEntry& entry = m_timeline.Entries()[index];
    fork->m_cut = entry.before;
    fork->draft = {entry.text, entry.attachments, ""};
    fork->m_timeline.CutFrom(index);
    return fork;
}

} // namespace next
