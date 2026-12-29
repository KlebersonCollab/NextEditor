#pragma once
#include "agent/agent_link.h"
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace next {

/// Generic Agent Client Protocol (ACP, JSON-RPC 2.0 over stdio) link.
/// Works with Antigravity (`agy acp --stdio`), OpenCode (`opencode acp`),
/// Gemini (`gemini --acp`), Kimi (`kimi acp`), and user-configured ACP agents.
class AcpLink : public AgentLink {
public:
    AgentProtocol Protocol() const override { return AgentProtocol::Acp; }

    std::string Start(const LinkStart& start, SessionCallback onSession = {}, ModelsCallback onModels = {}) override;
    bool IsRunning() const override { return m_process.IsRunning(); }
    bool IsReady() const override { return m_isReady; }
    void End() override;
    unsigned long ExitCode() const override { return m_process.ExitCode(); }
    unsigned long Id() const override { return m_process.Id(); }
    const std::string& LastWords() const override { return m_lastWords; }
    const std::string& SessionId() const { return m_sessionId; }

    void SendPrompt(const Json& content, const std::string& uuid = {}) override;
    void Interrupt() override;
    void SetModel(const std::string& model) override;
    void SetMode(const std::string& mode) override;
    void SetEffort(const std::string& effort) override;
    void AnswerPermission(const std::string& requestId, const Json& answer) override;
    std::vector<Json> Read() override;

    /// Converts NextEditor/Claude mode ids to ACP mode ids for this provider.
    static std::string ToAcpMode(const std::string& mode, bool isAntigravity, const std::vector<ProviderModeInfo>& available = {});
    /// Converts ACP mode ids back to NextEditor/Claude mode ids.
    static std::string FromAcpMode(const std::string& mode);

    /// CLI discovery helpers for built-in ACP providers.
    static std::filesystem::path FindOpenCode();
    static std::filesystem::path FindGemini();
    static std::filesystem::path FindKimi();

private:
    struct PendingPermission {
        Json rpcId;
        std::string allowOnce;
        std::string allowAlways;
        std::string rejectOnce;
    };

    void SendRpc(const std::string& method, Json params, std::function<void(const Json& msg)> onReply = {});
    void SendNotification(const std::string& method, Json params);
    void HandleRpcMessage(const Json& message, std::vector<Json>& out);
    void HandleSessionUpdate(const Json& update, std::vector<Json>& out);
    void HandlePermissionRequest(const Json& message, std::vector<Json>& out);
    void CloseLiveBlock(std::vector<Json>& out);
    void OpenSession(const LinkStart& start, SessionCallback onSession, ModelsCallback onModels);
    void FlushWaiting();

    ChildProcess m_process;
    std::map<int, std::function<void(const Json&)>> m_replies;
    std::map<std::string, PendingPermission> m_permissions;
    std::vector<Json> m_waitingPrompts;
    std::vector<ProviderModeInfo> m_availableModes;
    std::string m_lastWords;
    std::string m_sessionId;
    std::string m_pendingModel;
    std::string m_pendingMode;
    std::string m_pendingEffort;
    std::string m_modelConfigId;
    std::string m_modeConfigId;
    std::string m_liveKind; // "", "text", "thinking"
    int m_nextRpcId = 1;
    int m_activePromptId = -1;
    int m_liveIndex = 0;
    bool m_isAntigravity = false;
    bool m_isReady = false;
    bool m_turnActive = false;
    bool m_wasCancelled = false;
};

} // namespace next
