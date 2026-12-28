// Runs the windowless parts of src/agent/agy_link.cpp for test_agy.py.
// Answers with one JSON line on stdout.
//   agy_probe modes <id>      {toAgy, fromAgy}
//   agy_probe models          parsed `agy models` rows from stdin
//   agy_probe usage           parsed `agy usage` rows from stdin
//   agy_probe servers         parsed `agy mcp list` rows from stdin
//   agy_probe conversations   parsed `agy conversations list` rows from stdin
#include "agent/agy_link.h"
#include "agent/claude_link.h"
#include "platform/crash_report.h"
#include "platform/json_text.h"
#include <chrono>
#include <fcntl.h>
#include <io.h>
#include <iostream>
#include <iterator>
#include <string>
#include <thread>

using namespace next;

void next::WriteLog(std::string_view, std::string_view, std::string_view) {}

int main(int count, char** given) {
    const std::string what = count > 1 ? given[1] : "";
    const std::string arg = count > 2 ? given[2] : "";
    _setmode(_fileno(stdin), _O_BINARY);
    const std::string text{std::istreambuf_iterator<char>(std::cin), {}};

    Json answer;
    if (what == "modes") {
        const std::string agy = AgyLink::ToAgyMode(arg);
        answer = {{"toAgy", agy}, {"fromAgy", AgyLink::FromAgyMode(arg)}};
    } else if (what == "models") {
        answer = Json::array();
        for (const AgyModelInfo& each : AgyLink::ParseModels(text)) answer.push_back({{"id", each.id}, {"name", each.name}});
    } else if (what == "usage") {
        answer = Json::array();
        for (const AgyUsageLimit& each : AgyLink::ParseUsage(text))
            answer.push_back({{"group", each.group}, {"window", each.window}, {"used", each.used}, {"returns", each.returns}, {"disabled", each.disabled}});
    } else if (what == "servers") {
        answer = Json::array();
        for (const AgyMcpServer& each : AgyLink::ParseServers(text))
            answer.push_back({{"name", each.name}, {"type", each.type}, {"status", each.status}, {"command", each.command}});
    } else if (what == "conversations") {
        answer = Json::array();
        for (const AgyConversationInfo& each : AgyLink::ParseConversations(text))
            answer.push_back({{"id", each.id}, {"modified", each.modified}, {"title", each.title}});
    } else if (what == "session") {
        AgyLink link;
        AgyStart start;
        start.program = arg;
        start.folder = std::filesystem::current_path();
        start.model = "fake-model-a";
        start.mode = "default";
        std::string sessionId;
        Json models = Json::array();
        Json modes = Json::array();
        const std::string err = link.Start(
            start,
            [&](const std::string& id) { sessionId = id; },
            [&](const std::vector<AgyModelInfo>& m, const std::vector<AgyModeInfo>& mo, const std::string&, const std::string&) {
                for (const auto& each : m) models.push_back({{"id", each.id}, {"name", each.name}});
                for (const auto& each : mo) modes.push_back({{"id", each.id}, {"name", each.name}, {"description", each.description}});
            });
        if (!err.empty()) {
            std::cerr << err << "\n";
            return 1;
        }
        link.SendPrompt(Json::array({{{"type", "text"}, {"text", "hello"}}}));
        Json events = Json::array();
        bool gotResult = false;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!gotResult && std::chrono::steady_clock::now() < deadline) {
            for (const Json& evt : link.Read()) {
                events.push_back(evt);
                if (TextOf(evt, "type") == "control_request") {
                    link.AnswerPermission(TextOf(evt, "request_id"), true, false);
                } else if (TextOf(evt, "type") == "result") {
                    gotResult = true;
                }
            }
            if (!gotResult) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        link.SetModel("fake-model-b");
        link.SetMode("acceptEdits");
        link.SetEffort("high");
        const auto modeDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        bool gotModeUpdate = false;
        while (!gotModeUpdate && std::chrono::steady_clock::now() < modeDeadline) {
            for (const Json& evt : link.Read()) {
                events.push_back(evt);
                if (TextOf(evt, "type") == "system" && TextOf(evt, "subtype") == "status" && TextOf(evt, "permissionMode") == "acceptEdits")
                    gotModeUpdate = true;
            }
            if (!gotModeUpdate) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        link.End();
        answer = {{"sessionId", sessionId}, {"models", models}, {"modes", modes}, {"events", events}, {"gotResult", gotResult}, {"gotModeUpdate", gotModeUpdate}};
    } else {
        std::cerr << "unknown probe command: " << what << "\n";
        return 1;
    }

    std::cout << answer.dump() << "\n";
    return 0;
}
