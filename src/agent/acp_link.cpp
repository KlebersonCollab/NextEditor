#include "agent/acp_link.h"
#include "platform/agent_ceiling.h"
#include "platform/files.h"
#include <algorithm>
#include <windows.h>

namespace next {
namespace {

namespace fs = std::filesystem;

Json BuildMcpServers(const fs::path& server, const fs::path& python) {
    if (server.empty() || python.empty()) return Json::array();
    return Json::array({{
        {"name", "nexteditor"},
        {"command", PathText(python)},
        {"args", Json::array({PathText(server), "--inside"})},
        {"env", Json::array({{{"name", "NEXTEDITOR"}, {"value", std::to_string(OwnId())}}})},
    }});
}

Json ToAcpPromptBlocks(const Json& content) {
    Json blocks = Json::array();
    if (content.is_string()) {
        blocks.push_back({{"type", "text"}, {"text", content.get<std::string>()}});
        return blocks;
    }
    if (!content.is_array()) return blocks;
    for (const Json& part : content) {
        const std::string type = TextOf(part, "type");
        if (type == "text") {
            const std::string text = TextOf(part, "text");
            if (!text.empty()) blocks.push_back({{"type", "text"}, {"text", text}});
        } else if (type == "image") {
            const Json& source = PartOf(part, "source");
            const std::string data = TextOf(source, "data");
            const std::string mime = TextOf(source, "media_type");
            if (!data.empty()) blocks.push_back({{"type", "image"}, {"data", data}, {"mimeType", mime.empty() ? "image/png" : mime}});
        }
    }
    return blocks;
}

std::string ToolUpdateText(const Json& update) {
    const Json& content = PartOf(update, "content");
    if (content.is_string()) return content.get<std::string>();
    std::string text;
    if (content.is_array()) {
        for (const Json& item : content) {
            const std::string type = TextOf(item, "type");
            if (type == "content") {
                const Json& inner = PartOf(item, "content");
                if (const std::string chunk = TextOf(inner, "text"); !chunk.empty()) text += (text.empty() ? "" : "\n") + chunk;
            } else if (type == "text") {
                if (const std::string chunk = TextOf(item, "text"); !chunk.empty()) text += (text.empty() ? "" : "\n") + chunk;
            }
        }
    }
    if (text.empty()) {
        const Json& rawOutput = PartOf(update, "rawOutput");
        if (rawOutput.is_string()) text = rawOutput.get<std::string>();
        else if (!rawOutput.is_null()) text = OneLine(rawOutput);
    }
    return text;
}

std::string RpcIdKey(const Json& id) {
    if (id.is_number_integer()) return std::to_string(id.get<int64_t>());
    if (id.is_string()) return id.get<std::string>();
    return OneLine(id);
}

fs::path EnvPath(const wchar_t* name) {
    wchar_t buf[MAX_PATH] = {};
    return GetEnvironmentVariableW(name, buf, MAX_PATH) ? fs::path(buf) : fs::path();
}

} // namespace

std::string AcpLink::ToAcpMode(const std::string& mode, bool isAntigravity, const std::vector<ProviderModeInfo>& available) {
    if (isAntigravity) {
        if (mode == "acceptEdits") return "accept-edits";
        if (mode == "auto" || mode == "plan" || mode == "default") return mode;
        return "default";
    }
    for (const ProviderModeInfo& each : available)
        if (each.id == mode) return mode;
    if (mode == "plan") {
        for (const ProviderModeInfo& each : available)
            if (each.id == "plan") return "plan";
    }
    if (mode == "default" || mode == "acceptEdits" || mode == "auto") {
        for (const ProviderModeInfo& each : available)
            if (each.id == "build" || each.id == "default" || each.id == "code") return each.id;
    }
    return !available.empty() ? available.front().id : mode;
}

std::string AcpLink::FromAcpMode(const std::string& mode) {
    if (mode == "accept-edits") return "acceptEdits";
    if (mode == "build" || mode == "code") return "default";
    if (mode == "auto" || mode == "plan" || mode == "default") return mode;
    return mode.empty() ? "default" : mode;
}

fs::path AcpLink::FindOpenCode() {
    const fs::path local = EnvPath(L"LOCALAPPDATA");
    const fs::path appData = EnvPath(L"APPDATA");
    const fs::path home = EnvPath(L"USERPROFILE");
    std::vector<fs::path> extra;
    if (!local.empty()) extra.push_back(local / "Programs/ai.opencode.desktop/opencode-cli.exe");
    if (!home.empty()) {
        extra.push_back(home / ".opencode/bin/opencode.exe");
        extra.push_back(home / ".local/bin/opencode.exe");
        extra.push_back(home / ".bun/bin/opencode.exe");
    }
    if (!appData.empty()) extra.push_back(appData / "npm/opencode.cmd");
    return FindCliOnSystem({"opencode.exe", "opencode-cli.exe", "opencode.cmd"}, extra);
}

fs::path AcpLink::FindGemini() {
    const fs::path appData = EnvPath(L"APPDATA");
    const fs::path home = EnvPath(L"USERPROFILE");
    std::vector<fs::path> extra;
    if (!appData.empty()) extra.push_back(appData / "npm/gemini.cmd");
    if (!home.empty()) extra.push_back(home / ".local/bin/gemini.exe");
    return FindCliOnSystem({"gemini.exe", "gemini.cmd"}, extra);
}

fs::path AcpLink::FindKimi() {
    const fs::path home = EnvPath(L"USERPROFILE");
    const fs::path local = EnvPath(L"LOCALAPPDATA");
    std::vector<fs::path> extra;
    if (!home.empty()) extra.push_back(home / ".local/bin/kimi.exe");
    if (!local.empty()) extra.push_back(local / "Programs/kimi/kimi.exe");
    return FindCliOnSystem({"kimi.exe", "kimi.cmd"}, extra);
}

std::string AcpLink::Start(const LinkStart& start, SessionCallback onSession, ModelsCallback onModels) {
    if (start.program.empty()) return "ACP agent program was not found on this computer";
    m_replies.clear();
    m_permissions.clear();
    m_waitingPrompts.clear();
    m_availableModes.clear();
    m_lastWords.clear();
    m_sessionId.clear();
    m_modelConfigId.clear();
    m_modeConfigId.clear();
    m_liveKind.clear();
    m_liveIndex = 0;
    m_isAntigravity = start.providerId == "antigravity";
    m_isReady = false;
    m_turnActive = false;
    m_activePromptId = -1;
    m_wasCancelled = false;
    m_pendingModel = start.model;
    m_pendingMode = start.mode;
    m_pendingEffort = start.effort;

    std::vector<std::string> arguments = start.args;
    if (arguments.empty()) arguments = m_isAntigravity ? std::vector<std::string>{"acp", "--stdio"} : std::vector<std::string>{"acp"};
    if (m_isAntigravity && !start.account.empty()) {
        arguments.emplace_back("--gemini-dir");
        arguments.push_back(PathText(start.account));
        arguments.emplace_back("--app-data-dir");
        arguments.push_back(PathText(start.account / "antigravity-cli"));
    }
    if (m_isAntigravity && start.canBypass && start.mode == "bypassPermissions") arguments.emplace_back("--dangerously-skip-permissions");

    fs::path executable = start.program;
    if (!PrepareProgramLaunch(executable, arguments)) return "Could not prepare ACP agent executable";

    const std::wstring env = m_isAntigravity ? std::wstring() : EnvWithOverride(start.envHomeVar, start.account);
    if (!m_process.Start(executable, arguments, start.folder, env, [](void* started) { GetAgentCeiling().Hold(started); }))
        return "ACP agent could not be started";

    const LinkStart copy = start;
    SendRpc("initialize",
            {
                {"protocolVersion", 1},
                {"clientCapabilities", {{"fs", {{"readTextFile", false}, {"writeTextFile", false}}}, {"terminal", false}}},
                {"clientInfo", {{"name", "nexteditor"}, {"version", "0.1"}}},
            },
            [this, copy, onSession = std::move(onSession), onModels = std::move(onModels)](const Json& msg) mutable {
                if (msg.contains("error")) {
                    m_lastWords = TextOf(PartOf(msg, "error"), "message");
                    return;
                }
                OpenSession(copy, std::move(onSession), std::move(onModels));
            });
    return "";
}

void AcpLink::OpenSession(const LinkStart& start, SessionCallback onSession, ModelsCallback onModels) {
    const fs::path python = FindPython();
    Json params = {
        {"cwd", PathText(start.folder)},
        {"mcpServers", BuildMcpServers(start.server, python)},
    };
    if (m_isAntigravity) params["_meta"] = {{"antigravity", {{"systemPrompt", {{"append", EditorAgentRole()}}}}}};
    const bool resume = start.goesOn && !start.session.empty();
    if (resume) params["sessionId"] = start.session;

    const std::string method = resume ? "session/load" : "session/new";
    SendRpc(method, std::move(params),
            [this, onSession = std::move(onSession), onModels = std::move(onModels), fallbackStart = start](const Json& msg) mutable {
                if (msg.contains("error")) {
                    if (fallbackStart.goesOn && !fallbackStart.session.empty()) {
                        fallbackStart.goesOn = false;
                        fallbackStart.session.clear();
                        OpenSession(fallbackStart, std::move(onSession), std::move(onModels));
                        return;
                    }
                    m_lastWords = TextOf(PartOf(msg, "error"), "message");
                    return;
                }
                const Json& result = PartOf(msg, "result");
                m_sessionId = TextOf(result, "sessionId");
                if (onSession && !m_sessionId.empty()) onSession(m_sessionId);

                std::vector<ProviderModelInfo> models;
                std::vector<ProviderModeInfo> modes;
                std::string currentModel;
                std::string currentMode;

                // Legacy/Antigravity ACP schema: result.models & result.modes.
                if (const Json& modelsObj = PartOf(result, "models"); modelsObj.is_object()) {
                    currentModel = TextOf(modelsObj, "currentModelId");
                    for (const Json& each : PartOf(modelsObj, "availableModels")) {
                        const std::string id = TextOf(each, "modelId");
                        const std::string name = TextOf(each, "name");
                        if (!id.empty()) models.push_back({id, name.empty() ? id : name});
                    }
                }
                if (const Json& modesObj = PartOf(result, "modes"); modesObj.is_object()) {
                    currentMode = FromAcpMode(TextOf(modesObj, "currentModeId"));
                    for (const Json& each : PartOf(modesObj, "availableModes")) {
                        const std::string id = FromAcpMode(TextOf(each, "id"));
                        const std::string name = TextOf(each, "name");
                        const std::string desc = TextOf(each, "description");
                        if (!id.empty()) modes.push_back({id, name.empty() ? id : name, desc});
                    }
                }

                // Standard ACP v1 configOptions schema (used by OpenCode, etc.).
                if (const Json& configs = PartOf(result, "configOptions"); configs.is_array()) {
                    for (const Json& opt : configs) {
                        const std::string cfgId = TextOf(opt, "id");
                        const std::string cat = TextOf(opt, "category");
                        if (cat == "model" || cfgId == "model") {
                            m_modelConfigId = cfgId;
                            if (currentModel.empty()) currentModel = TextOf(opt, "currentValue");
                            if (models.empty()) {
                                for (const Json& choice : PartOf(opt, "options")) {
                                    const std::string id = TextOf(choice, "value");
                                    const std::string name = TextOf(choice, "name");
                                    if (!id.empty()) models.push_back({id, name.empty() ? id : name});
                                }
                            }
                        } else if (cat == "mode" || cfgId == "mode") {
                            m_modeConfigId = cfgId;
                            if (currentMode.empty()) currentMode = FromAcpMode(TextOf(opt, "currentValue"));
                            if (modes.empty()) {
                                for (const Json& choice : PartOf(opt, "options")) {
                                    const std::string rawId = TextOf(choice, "value");
                                    const std::string name = TextOf(choice, "name");
                                    const std::string desc = TextOf(choice, "description");
                                    if (!rawId.empty()) modes.push_back({rawId, name.empty() ? rawId : name, desc});
                                }
                            }
                        }
                    }
                }

                m_availableModes = modes;
                if (onModels) onModels(models, modes, currentModel, currentMode);

                m_isReady = true;
                if (!m_pendingModel.empty()) SetModel(m_pendingModel);
                if (!m_pendingMode.empty() && m_pendingMode != "bypassPermissions") SetMode(m_pendingMode);
                if (!m_pendingEffort.empty()) SetEffort(m_pendingEffort);
                FlushWaiting();
            });
}

void AcpLink::End() {
    m_process.Kill();
    m_replies.clear();
    m_permissions.clear();
    m_waitingPrompts.clear();
    m_liveKind.clear();
    m_isReady = false;
    m_turnActive = false;
    m_activePromptId = -1;
    m_wasCancelled = false;
}

void AcpLink::SendRpc(const std::string& method, Json params, std::function<void(const Json&)> onReply) {
    const int id = m_nextRpcId++;
    if (onReply) m_replies[id] = std::move(onReply);
    m_process.SendLine(OneLine({{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", std::move(params)}}));
}

void AcpLink::SendNotification(const std::string& method, Json params) {
    m_process.SendLine(OneLine({{"jsonrpc", "2.0"}, {"method", method}, {"params", std::move(params)}}));
}

void AcpLink::FlushWaiting() {
    if (!m_isReady || m_turnActive || m_waitingPrompts.empty()) return;
    Json next = std::move(m_waitingPrompts.front());
    m_waitingPrompts.erase(m_waitingPrompts.begin());
    SendPrompt(next);
}

void AcpLink::SendPrompt(const Json& content, const std::string&) {
    if (!m_isReady || m_turnActive) {
        m_waitingPrompts.push_back(content);
        return;
    }
    m_turnActive = true;
    m_wasCancelled = false;
    m_activePromptId = m_nextRpcId;
    SendRpc("session/prompt", {{"sessionId", m_sessionId}, {"prompt", ToAcpPromptBlocks(content)}});
}

void AcpLink::Interrupt() {
    if (!m_isReady || m_sessionId.empty()) return;
    m_wasCancelled = true;
    SendNotification("session/cancel", {{"sessionId", m_sessionId}});
}

void AcpLink::SetModel(const std::string& model) {
    m_pendingModel = model;
    if (!m_isReady || m_sessionId.empty() || model.empty()) return;
    if (!m_modelConfigId.empty())
        SendRpc("session/set_config_option", {{"sessionId", m_sessionId}, {"configId", m_modelConfigId}, {"value", model}});
    else
        SendRpc("session/set_model", {{"sessionId", m_sessionId}, {"modelId", model}});
}

void AcpLink::SetMode(const std::string& mode) {
    m_pendingMode = mode;
    if (!m_isReady || m_sessionId.empty() || mode == "bypassPermissions") return;
    const std::string mapped = ToAcpMode(mode, m_isAntigravity, m_availableModes);
    if (!m_modeConfigId.empty())
        SendRpc("session/set_config_option", {{"sessionId", m_sessionId}, {"configId", m_modeConfigId}, {"value", mapped}});
    else
        SendRpc("session/set_mode", {{"sessionId", m_sessionId}, {"modeId", mapped}});
}

void AcpLink::SetEffort(const std::string& effort) {
    m_pendingEffort = effort;
    if (!m_isReady || m_sessionId.empty() || effort.empty()) return;
    SendRpc("session/set_config_option", {{"sessionId", m_sessionId}, {"configId", "thought_level"}, {"value", effort}});
}

void AcpLink::AnswerPermission(const std::string& requestId, const Json& answer) {
    const auto found = m_permissions.find(requestId);
    if (found == m_permissions.end()) return;
    const PendingPermission pending = std::move(found->second);
    m_permissions.erase(found);

    const bool allow = TextOf(answer, "behavior") == "allow";
    const bool always = PartOf(answer, "updatedPermissions").is_array() && !PartOf(answer, "updatedPermissions").empty();
    Json outcome;
    if (allow) {
        const std::string optionId = always && !pending.allowAlways.empty() ? pending.allowAlways : pending.allowOnce;
        if (!optionId.empty()) outcome = {{"outcome", "selected"}, {"optionId", optionId}};
        else outcome = {{"outcome", "cancelled"}};
    } else if (!pending.rejectOnce.empty()) {
        outcome = {{"outcome", "selected"}, {"optionId", pending.rejectOnce}};
    } else {
        outcome = {{"outcome", "cancelled"}};
    }

    m_process.SendLine(OneLine({{"jsonrpc", "2.0"}, {"id", pending.rpcId}, {"result", {{"outcome", std::move(outcome)}}}}));
}

void AcpLink::CloseLiveBlock(std::vector<Json>& out) {
    if (m_liveKind.empty()) return;
    out.push_back({{"type", "stream_event"}, {"event", {{"type", "content_block_stop"}, {"index", m_liveIndex}}}});
    m_liveKind.clear();
}

void AcpLink::HandleSessionUpdate(const Json& update, std::vector<Json>& out) {
    const std::string kind = TextOf(update, "sessionUpdate");
    if (kind == "user_message_chunk") {
        const std::string text = TextOf(PartOf(update, "content"), "text");
        if (text.empty()) return;
        CloseLiveBlock(out);
        out.push_back({{"type", "user"}, {"message", {{"role", "user"}, {"content", Json::array({{{"type", "text"}, {"text", text}}})}}}});
        return;
    }

    if (kind == "agent_message_chunk" || kind == "agent_thought_chunk") {
        const bool isThought = kind == "agent_thought_chunk";
        const std::string target = isThought ? "thinking" : "text";
        const std::string text = TextOf(PartOf(update, "content"), "text");
        if (text.empty()) return;
        if (m_liveKind != target) {
            CloseLiveBlock(out);
            m_liveKind = target;
            ++m_liveIndex;
            out.push_back({{"type", "stream_event"}, {"event", {{"type", "content_block_start"}, {"index", m_liveIndex}, {"content_block", {{"type", target}}}}}});
        }
        const char* deltaType = isThought ? "thinking_delta" : "text_delta";
        const char* field = isThought ? "thinking" : "text";
        out.push_back({{"type", "stream_event"}, {"event", {{"type", "content_block_delta"}, {"index", m_liveIndex}, {"delta", {{"type", deltaType}, {field, text}}}}}});
        return;
    }

    if (kind == "tool_call") {
        CloseLiveBlock(out);
        const std::string id = TextOf(update, "toolCallId");
        std::string name = TextOf(update, "title");
        if (name.empty()) name = TextOf(update, "name");
        if (name.empty()) name = TextOf(update, "kind");
        if (name.empty()) name = "Tool";
        const Json input = PartOf(update, "rawInput").is_object() ? PartOf(update, "rawInput")
                           : PartOf(update, "args").is_object()   ? PartOf(update, "args")
                                                                  : Json::object();
        out.push_back({{"type", "system"}, {"subtype", "pre_tool_use"}, {"tool_name", name}, {"input", input}});
        out.push_back({{"type", "assistant"}, {"message", {{"content", Json::array({{{"type", "tool_use"}, {"id", id}, {"name", name}, {"input", input}}})}}}});
        return;
    }

    if (kind == "tool_call_update") {
        const std::string status = TextOf(update, "status");
        if (status != "completed" && status != "failed") return;
        CloseLiveBlock(out);
        const std::string id = TextOf(update, "toolCallId");
        out.push_back({{"type", "user"}, {"message", {{"content", Json::array({{{"type", "tool_result"}, {"tool_use_id", id}, {"content", ToolUpdateText(update)}, {"is_error", status == "failed"}}})}}}});
        return;
    }

    if (kind == "current_mode_update") {
        const std::string mode = FromAcpMode(TextOf(update, "currentModeId"));
        out.push_back({{"type", "system"}, {"subtype", "status"}, {"permissionMode", mode}});
        return;
    }

    if (kind == "available_commands_update") {
        Json commands = Json::array();
        for (const Json& each : PartOf(update, "availableCommands")) {
            const std::string name = TextOf(each, "name");
            if (name.empty()) continue;
            std::string hint = TextOf(PartOf(each, "input"), "hint");
            commands.push_back({{"name", name}, {"description", TextOf(each, "description")}, {"argumentHint", std::move(hint)}});
        }
        out.push_back({{"type", "system"}, {"subtype", "commands"}, {"commands", std::move(commands)}});
        return;
    }

    if (kind == "session_info_update") {
        const std::string title = TextOf(update, "title");
        if (!title.empty()) out.push_back({{"type", "system"}, {"subtype", "session_title_changed"}, {"title", title}});
        return;
    }

    if (kind == "usage_update") {
        const Json& usage = PartOf(update, "usage").is_object() ? PartOf(update, "usage") : update;
        out.push_back({{"type", "system"}, {"subtype", "context_usage"}, {"usage", usage}});
        return;
    }
}

void AcpLink::HandlePermissionRequest(const Json& message, std::vector<Json>& out) {
    CloseLiveBlock(out);
    const Json& id = PartOf(message, "id");
    const std::string requestId = RpcIdKey(id);
    const Json& params = PartOf(message, "params");
    const Json& toolCall = PartOf(params, "toolCall");

    PendingPermission pending;
    pending.rpcId = id;
    for (const Json& option : PartOf(params, "options")) {
        const std::string optId = TextOf(option, "optionId");
        const std::string optKind = TextOf(option, "kind");
        if (optKind == "allow_once" && pending.allowOnce.empty()) pending.allowOnce = optId;
        else if (optKind == "allow_always" && pending.allowAlways.empty()) pending.allowAlways = optId;
        else if (optKind == "reject_once" && pending.rejectOnce.empty()) pending.rejectOnce = optId;
    }
    m_permissions[requestId] = std::move(pending);

    const std::string toolUseId = TextOf(toolCall, "toolCallId");
    std::string toolName = TextOf(toolCall, "title");
    if (toolName.empty()) toolName = TextOf(toolCall, "kind");
    if (toolName.empty()) toolName = "Tool";
    const Json input = PartOf(toolCall, "rawInput").is_object() ? PartOf(toolCall, "rawInput") : Json::object();

    out.push_back({
        {"type", "control_request"},
        {"request_id", requestId},
        {"request",
         {
             {"subtype", "can_use_tool"},
             {"tool_use_id", toolUseId},
             {"tool_name", toolName},
             {"input", input},
             {"permission_suggestions", Json::array()},
             {"decision_reason", TextOf(params, "reason")},
         }},
    });
}

void AcpLink::HandleRpcMessage(const Json& message, std::vector<Json>& out) {
    const std::string method = TextOf(message, "method");

    if (method.empty() && message.contains("id")) {
        const Json& idVal = PartOf(message, "id");
        if (idVal.is_number_integer()) {
            const int id = idVal.get<int>();
            if (const auto found = m_replies.find(id); found != m_replies.end()) {
                CloseLiveBlock(out);
                const auto callback = std::move(found->second);
                m_replies.erase(found);
                callback(message);
                return;
            }
        }
        if (m_turnActive && idVal.is_number_integer() && idVal.get<int>() == m_activePromptId) {
            CloseLiveBlock(out);
            m_turnActive = false;
            m_activePromptId = -1;
            if (message.contains("error")) {
                out.push_back({{"type", "result"}, {"is_error", true}, {"result", TextOf(PartOf(message, "error"), "message")}});
            } else {
                const Json& res = PartOf(message, "result");
                const std::string stopReason = TextOf(res, "stopReason");
                Json evt = {{"type", "result"}, {"is_error", false}, {"stop_reason", stopReason}};
                if (const Json& usage = PartOf(res, "usage"); usage.is_object()) evt["usage"] = usage;
                else if (const Json& turnUsage = PartOf(PartOf(PartOf(res, "_meta"), "antigravity"), "turnUsage"); turnUsage.is_object()) evt["usage"] = turnUsage;
                out.push_back(std::move(evt));
            }
            FlushWaiting();
        }
        return;
    }

    if (method == "session/request_permission" && message.contains("id")) {
        HandlePermissionRequest(message, out);
        return;
    }

    if (method == "session/update") {
        HandleSessionUpdate(PartOf(PartOf(message, "params"), "update"), out);
        return;
    }
}

std::vector<Json> AcpLink::Read() {
    std::vector<Json> messages;
    for (const std::string& line : m_process.ReadLines()) {
        Json message = Json::parse(line, nullptr, false);
        if (!message.is_object()) {
            if (!line.empty()) m_lastWords = line;
            continue;
        }
        HandleRpcMessage(message, messages);
    }
    return messages;
}

} // namespace next
