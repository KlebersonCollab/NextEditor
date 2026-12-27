#include "app/app.h"
#include "platform/files.h"
#include "platform/host.h"
#include "platform/later.h"
#include "platform/process.h"
#include "remote/channel.h"
#include "remote/operations.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <format>
#include <memory>
#include <stdexcept>
#include <thread>

/// The conversations of the other windows of the editor: which ones are open, and a message to one of them.
/// See docs/specs/messages-between-windows.md.
namespace next {
namespace {

/// Seconds that the other window has to take a message. It waits while the person holds the mouse there.
constexpr double kLongestAnswer = 15;
constexpr std::chrono::seconds kLongestLook{4};
constexpr size_t kLongestMessage = 20000;

/// {"result"} or {"error"}, as the other editor says it.
Json Ask(unsigned long process, const char* method, const Json& parameters) {
    const Json request = {{"method", method}, {"client", "Another window"}, {"parameters", parameters}};
    const std::optional<std::string> answer = AskEditor(process, request.dump(-1, ' ', false, Json::error_handler_t::replace));
    Json said = answer ? Json::parse(*answer, nullptr, false) : Json();
    if (!said.is_object()) said = {{"error", "That window closed before it answered"}};
    return said;
}

/// Does some work on another thread. The function gives null until the result is there.
template <typename Work>
std::function<Json()> InBackground(Work work) {
    const auto later = std::make_shared<Later<Json>>();
    later->Start(std::move(work));
    return [later] {
        std::optional<Json> done = later->Take();
        return done ? std::move(*done) : Json();
    };
}

/// What a window says about itself, an empty object when it does not answer.
Json LookAt(unsigned long process) {
    const Json said = Ask(process, "conversations", Json::object());
    if (said.contains("result")) return said["result"];
    // An editor that was built before there were messages still tells which folder it has.
    const Json status = Ask(process, "status", Json::object());
    if (!status.contains("result")) return Json::object();
    const Json& old = status["result"];
    return {{"project", old.value("project", "")}, {"folder", old.value("folder", "")}, {"process", process}, {"hidden", old.value("hidden", false)},
            {"takesNoMessages", "It runs a version of the editor from before the messages. The command app.restart opens the new one there"}};
}

/// The windows of these processes. One that does not answer in time is left out.
Json LookAtAll(const std::vector<unsigned long>& processes, bool isHidden) {
    std::vector<std::function<Json()>> asked;
    for (const unsigned long process : processes) asked.push_back(InBackground([process] { return LookAt(process); }));
    Json windows = Json::array();
    for (const auto giveUp = std::chrono::steady_clock::now() + kLongestLook; !asked.empty() && std::chrono::steady_clock::now() < giveUp; std::this_thread::sleep_for(std::chrono::milliseconds(5)))
        std::erase_if(asked, [&](const std::function<Json()>& take) {
            Json window = take();
            if (window.is_null()) return false;
            // A hidden editor is a check or the tool of an agent, and never one of the windows of the person.
            if (window.contains("folder") && window.value("hidden", false) == isHidden) windows.push_back(std::move(window));
            return true;
        });
    for (Json& window : windows) window.erase("hidden");
    std::sort(windows.begin(), windows.end(), [](const Json& a, const Json& b) { return a["folder"].get<std::string>() < b["folder"].get<std::string>(); });
    return windows;
}

Json DescribeOwn(const App& app) {
    Json window = {{"project", app.ProjectName()}, {"folder", PathText(app.folder)}, {"process", OwnId()}, {"hidden", app.host.IsHidden()}};
    if (const std::string problem = app.chat.WhyNoMessages(); !problem.empty()) window["takesNoMessages"] = problem;
    else window["conversations"] = app.chat.Describe();
    return window;
}

std::function<Json()> LookAtOthers(const App& app) {
    std::vector<unsigned long> others = ListeningEditors();
    std::erase(others, OwnId());
    return InBackground([others = std::move(others), isHidden = app.host.IsHidden()] { return LookAtAll(others, isHidden); });
}

std::optional<Json> ListWindows(App& app, RemoteCall& call) {
    if (!call.take) call.take = LookAtOthers(app);
    Json others = call.take();
    if (others.is_null()) return std::nullopt;
    Json own = DescribeOwn(app);
    own.erase("hidden");
    return Json{{"this", std::move(own)}, {"others", std::move(others)}};
}

// ─── A message ──────────────────────────────────────────────────────────────

/// The window that has this folder, or this name of a project when no folder is as this.
const Json& WindowOf(const Json& windows, const std::string& asked) {
    const auto folderOf = [](const std::string& text) {
        std::string folder = PathText(PathFrom(text).lexically_normal());
        while (folder.size() > 3 && folder.ends_with('/')) folder.pop_back();
        std::ranges::transform(folder, folder.begin(), [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
        return folder;
    };
    const auto find = [&](auto isIt) -> const Json* {
        const auto count = std::count_if(windows.begin(), windows.end(), isIt);
        if (count > 1) throw std::runtime_error("More than one window has " + asked + ". Give the whole path of the folder, or close one of them");
        return count ? &*std::find_if(windows.begin(), windows.end(), isIt) : nullptr;
    };
    if (const Json* found = find([&](const Json& window) { return folderOf(window["folder"].get<std::string>()) == folderOf(asked); })) return *found;
    if (const Json* found = find([&](const Json& window) { return window["project"] == asked; })) return *found;
    std::vector<std::string> open;
    for (const Json& window : windows) open.push_back(window["folder"].get<std::string>());
    throw std::runtime_error("No other window has " + asked + " open. " + (open.empty() ? "There is no other window" : "The others have " + Listed(open)));
}

std::optional<Json> SendMessage(App& app, RemoteCall& call) {
    const std::string text = call.Get<std::string>("text", "");
    if (!call.take) {
        if (text.find_first_not_of(" \t\r\n") == std::string::npos) throw std::runtime_error("text is empty");
        if (text.size() > kLongestMessage) throw std::runtime_error(std::format("text has {} bytes, and a message has at most {}. Put the rest in a file and name it", text.size(), kLongestMessage));
        if (const std::string problem = app.chat.WhyNoMessages(); !problem.empty()) throw std::runtime_error(problem);
        call.take = LookAtOthers(app);
    }
    const bool isSent = call.notes.contains("sent");
    Json answer = call.take();
    if (answer.is_null()) {
        if (isSent && call.seconds > call.notes["sent"].get<double>() + kLongestAnswer)
            throw std::runtime_error("That window did not answer in time. The message may still arrive, so look with the operation windows before you send it again");
        return std::nullopt;
    }
    if (!isSent) {
        const Json& window = WindowOf(answer, call.Get<std::string>("folder", ""));
        const std::string folder = window["folder"].get<std::string>();
        if (window.contains("takesNoMessages")) throw std::runtime_error(folder + " does not take messages. " + window["takesNoMessages"].get<std::string>());
        if (const std::string problem = app.chat.WhyNoMessages(PathFrom(folder)); !problem.empty()) throw std::runtime_error(problem);
        call.notes = {{"sent", call.seconds}, {"folder", folder}, {"project", window["project"]}};
        // Who sends is written here, from what is open in this window, and not by the one who asks.
        const Json message = {{"folder", PathText(app.folder)}, {"project", app.ProjectName()}, {"text", text}, {"session", call.Get<std::string>("session", "")}, {"inARow", app.chat.InARow(PathFrom(folder)) + 1}};
        call.take = InBackground([process = window["process"].get<unsigned long>(), message] { return Ask(process, "take_message", message); });
        return std::nullopt;
    }
    if (!answer.contains("result")) throw std::runtime_error("Not delivered. " + answer.value("error", "That window gave no reason"));
    Json result = answer["result"];
    app.chat.InARow(PathFrom(call.notes["folder"].get<std::string>())) = result.value("inARow", 1);
    result.erase("inARow");
    result["project"] = call.notes["project"], result["folder"] = call.notes["folder"];
    app.Log(LogLevel::Info, "Agent", "A message went to the window of " + call.notes["project"].get<std::string>());
    return result;
}

std::optional<Json> TakeMessage(App& app, RemoteCall& call) {
    if (!IsEditor(call.process)) throw std::runtime_error("Only another window of the editor brings a message, so that it says where it comes from. Use send_message");
    const auto text = [&](const char* name) { return call.parameters[name].get<std::string>(); };
    return app.chat.TakeMessage(app, PathFrom(text("folder")), text("project"), text("text"), call.Get<std::string>("session", ""), call.parameters["inARow"].get<int>());
}

} // namespace

std::vector<RemoteOperation> MessageOperations() {
    return {
        {"windows", "The windows of the editor that are open, one for each folder: project, folder, process, and the conversations with Claude of each one: title, session, name of the account and "
                    "state (idle, working, interrupted in the middle of its work, waits for the person, stopped at the limit of the account). 'active' is the one that the person has in front. "
                    "Ask for it before send_message.",
         "{}", {}, RemoteEffect::Reads, ListWindows},
        {"send_message", "Sends a message to a conversation with Claude in another window of the editor, such as 'continue from where you left off'. When its Claude is off, it starts and goes on with the same "
                         "session. When it is working, it reads the message as soon as it can. The other side is told which project the message is from, and that the person did not write it, so it is no approval "
                         "for anything. Nothing comes back by itself: ask in the text for an answer with send_message to your folder. Only between folders that the person trusts, not to a conversation that waits "
                         "for the person, and only a few in a row until the person writes. Returns to whom it was delivered.",
         R"({"folder": {"type": "string", "description": "Whole path of the folder of that window, or the name of its project"},
             "text": {"type": "string", "description": "What to say. The other conversation knows nothing about this one"},
             "session": {"type": "string", "description": "Of the conversation, from the operation windows. Without it, the one that is active there"}})",
         {"folder", "text"}, RemoteEffect::Changes, SendMessage},
        {"conversations", "What this window tells the others about itself.", "{}", {}, RemoteEffect::Reads, [](App& app, RemoteCall&) -> std::optional<Json> { return DescribeOwn(app); }, true},
        {"take_message", "How send_message arrives in the other window.",
         R"({"folder": {"type": "string"}, "project": {"type": "string"}, "text": {"type": "string"}, "session": {"type": "string"}, "inARow": {"type": "integer"}})",
         {"folder", "project", "text", "inARow"}, RemoteEffect::Changes, TakeMessage, true},
    };
}

} // namespace next
