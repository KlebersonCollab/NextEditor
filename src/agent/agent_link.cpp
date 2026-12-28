#include "agent/agent_link.h"
#include "agent/acp_link.h"
#include "agent/codex_link.h"
#include "platform/files.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <cwctype>
#include <sstream>
#include <windows.h>

namespace next {
namespace {

namespace fs = std::filesystem;

std::wstring ToWide(std::string_view text) {
    if (text.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring wide(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), needed);
    return wide;
}

bool EqualsIgnoreCase(std::wstring_view a, std::wstring_view b) {
    return a.size() == b.size() && std::ranges::equal(a, b, [](wchar_t x, wchar_t y) { return std::towupper(x) == std::towupper(y); });
}

std::string Trim(std::string_view sv) {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) sv.remove_prefix(1);
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) sv.remove_suffix(1);
    return std::string(sv);
}

std::string Slugify(std::string_view name) {
    std::string out;
    for (unsigned char c : name) {
        if (std::isalnum(c)) out.push_back(static_cast<char>(std::tolower(c)));
        else if (!out.empty() && out.back() != '-') out.push_back('-');
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out.empty() ? "acp-custom" : out;
}

std::vector<std::string> SplitCommandLine(std::string_view text) {
    std::vector<std::string> tokens;
    std::string current;
    bool inQuote = false;
    char quoteChar = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (inQuote) {
            if (c == quoteChar) inQuote = false;
            else current.push_back(c);
        } else if (c == '"' || c == '\'') {
            inQuote = true;
            quoteChar = c;
        } else if (std::isspace(static_cast<unsigned char>(c))) {
            if (!current.empty()) tokens.push_back(std::move(current)), current.clear();
        } else {
            current.push_back(c);
        }
    }
    if (!current.empty()) tokens.push_back(std::move(current));
    return tokens;
}

fs::path ResolveCommandPath(const std::string& command) {
    if (command.empty()) return {};
    std::error_code ec;
    const fs::path direct = PathFrom(command);
    if (fs::is_regular_file(direct, ec)) return direct;
    return FindCliOnSystem({command, command + ".exe", command + ".cmd"});
}

} // namespace

void AgentLink::AskControl(Json, Reply reply) {
    if (reply) reply(Json::object(), "not supported by this provider");
}

std::string ClaudeLinkAdapter::Start(const LinkStart& start, SessionCallback, ModelsCallback) {
    ClaudeStart claude;
    claude.program = start.program;
    claude.account = start.account;
    claude.folder = start.folder;
    claude.server = start.server;
    claude.model = start.model;
    claude.effort = start.effort;
    claude.mode = start.mode;
    claude.canBypass = start.canBypass;
    claude.suggests = start.suggests;
    claude.session = start.session;
    claude.from = start.from;
    claude.goesOn = start.goesOn;
    claude.until = start.until;
    return m_link.Start(claude);
}

void ClaudeLinkAdapter::SendPrompt(const Json& content, const std::string& uuid) {
    Json msg = {{"type", "user"}, {"message", {{"role", "user"}, {"content", content}}}};
    if (!uuid.empty()) msg["uuid"] = uuid;
    m_link.Send(std::move(msg));
}

std::wstring EnvWithOverride(std::string_view varName, const fs::path& value) {
    if (varName.empty() || value.empty()) return {};
    const std::wstring targetKey = ToWide(varName);
    std::wstring all;
    wchar_t* const own = GetEnvironmentStringsW();
    for (const wchar_t* each = own; *each; each += std::wcslen(each) + 1) {
        const std::wstring_view entry(each);
        const size_t eq = entry.find(L'=');
        if (eq != std::wstring_view::npos && EqualsIgnoreCase(entry.substr(0, eq), targetKey)) continue;
        all.append(entry).push_back(L'\0');
    }
    FreeEnvironmentStringsW(own);
    all.append(targetKey).append(L"=").append(fs::path(value).make_preferred().wstring()).push_back(L'\0');
    return all;
}

bool PrepareProgramLaunch(fs::path& program, std::vector<std::string>& arguments) {
    if (program.empty()) return false;
    std::string ext = program.extension().string();
    std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (ext == ".py") {
        arguments.insert(arguments.begin(), {"-X", "utf8", PathText(program)});
        program = FindPython();
        return !program.empty();
    }
    if (ext == ".cmd" || ext == ".bat") {
        arguments.insert(arguments.begin(), {"/c", PathText(program)});
        wchar_t comspec[MAX_PATH] = {};
        if (GetEnvironmentVariableW(L"COMSPEC", comspec, MAX_PATH)) program = fs::path(comspec);
        else program = L"C:\\Windows\\System32\\cmd.exe";
        return true;
    }
    return true;
}

fs::path FindCliOnSystem(const std::vector<std::string>& names, const std::vector<fs::path>& extraPaths) {
    std::error_code ec;
    for (const std::string& name : names) {
        if (name.empty()) continue;
        const std::wstring wide = ToWide(name);
        wchar_t found[MAX_PATH] = {};
        if (SearchPathW(nullptr, wide.c_str(), nullptr, MAX_PATH, found, nullptr))
            if (fs::is_regular_file(found, ec)) return fs::path(found);
    }
    for (const fs::path& candidate : extraPaths) {
        if (!candidate.empty() && fs::is_regular_file(candidate, ec)) return candidate;
    }
    return {};
}

std::vector<ProviderSpec> ParseCustomAcpAgents(std::string_view settingText) {
    std::vector<ProviderSpec> result;
    const std::string trimmed = Trim(settingText);
    if (trimmed.empty()) return result;

    if (trimmed.front() == '[') {
        const Json parsed = Json::parse(trimmed, nullptr, false);
        if (parsed.is_array()) {
            for (const Json& item : parsed) {
                if (!item.is_object()) continue;
                const std::string name = TextOf(item, "name");
                const std::string command = TextOf(item, "command");
                if (name.empty() || command.empty()) continue;
                ProviderSpec spec;
                spec.id = TextOf(item, "id");
                if (spec.id.empty()) spec.id = "acp:" + Slugify(name);
                spec.name = name;
                spec.protocol = AgentProtocol::Acp;
                spec.program = ResolveCommandPath(command);
                if (const Json& args = PartOf(item, "args"); args.is_array()) {
                    for (const Json& arg : args)
                        if (arg.is_string()) spec.args.push_back(arg.get<std::string>());
                }
                spec.envHomeVar = TextOf(item, "envHomeVar");
                if (const Json& login = PartOf(item, "loginArgs"); login.is_array()) {
                    for (const Json& arg : login)
                        if (arg.is_string()) spec.loginArgs.push_back(arg.get<std::string>());
                }
                spec.isCustom = true;
                result.push_back(std::move(spec));
            }
            return result;
        }
    }

    // Simple text syntax: one entry per line or ';', formatted as `Name=command arg1 arg2`.
    std::string normalized = trimmed;
    std::ranges::replace(normalized, ';', '\n');
    std::istringstream stream(normalized);
    std::string line;
    while (std::getline(stream, line)) {
        const std::string entry = Trim(line);
        if (entry.empty()) continue;
        const size_t eq = entry.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        const std::string name = Trim(std::string_view(entry).substr(0, eq));
        const std::vector<std::string> tokens = SplitCommandLine(std::string_view(entry).substr(eq + 1));
        if (name.empty() || tokens.empty()) continue;
        ProviderSpec spec;
        spec.id = "acp:" + Slugify(name);
        spec.name = name;
        spec.protocol = AgentProtocol::Acp;
        spec.program = ResolveCommandPath(tokens[0]);
        spec.args.assign(tokens.begin() + 1, tokens.end());
        spec.isCustom = true;
        result.push_back(std::move(spec));
    }
    return result;
}

std::unique_ptr<AgentLink> MakeAgentLink(AgentProtocol protocol) {
    switch (protocol) {
    case AgentProtocol::Claude: return std::make_unique<ClaudeLinkAdapter>();
    case AgentProtocol::Acp: return std::make_unique<AcpLink>();
    case AgentProtocol::Codex: return std::make_unique<CodexLink>();
    }
    return std::make_unique<ClaudeLinkAdapter>();
}

bool OpenProviderLogin(ChildProcess& process, const ProviderSpec& spec, const fs::path& accountFolder, bool isLogin) {
    if (spec.program.empty()) return false;
    fs::path program = spec.program;
    std::vector<std::string> args = isLogin ? spec.loginArgs : spec.logoutArgs;
    if (args.empty() && isLogin) args = {"login"};
    if (args.empty() && !isLogin) args = {"logout"};
    if (spec.id == "antigravity" && !accountFolder.empty()) {
        args.emplace_back("--gemini-dir");
        args.push_back(PathText(accountFolder));
        args.emplace_back("--app-data-dir");
        args.push_back(PathText(accountFolder / "antigravity-cli"));
    }
    if (!PrepareProgramLaunch(program, args)) return false;
    const std::wstring env = spec.id == "antigravity" ? std::wstring() : EnvWithOverride(spec.envHomeVar, accountFolder);
    return process.StartInTerminal(program, args, env);
}

} // namespace next
