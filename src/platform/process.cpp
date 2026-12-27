#include "platform/process.h"
#include <algorithm>
#include <iterator>
#include <thread>
#include <windows.h>

namespace next {
namespace {

constexpr DWORD kPipeSize = 1 << 20;
constexpr std::size_t kMaxReadPerFrame = 1 << 18;

std::wstring Wide(std::string_view text) {
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring result(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size);
    return result;
}

void Close(HANDLE& handle) {
    if (handle) CloseHandle(handle);
    handle = nullptr;
}

/// As the programs of Windows take it apart: a quote inside gets a backslash, and backslashes before a quote are doubled.
std::wstring Quoted(const std::wstring& argument) {
    std::wstring result = L"\"";
    std::size_t backslashes = 0;
    for (const wchar_t letter : argument) {
        if (letter == L'"') result.append(backslashes + 1, L'\\');
        backslashes = letter == L'\\' ? backslashes + 1 : 0;
        result += letter;
    }
    return result.append(backslashes, L'\\') + L"\"";
}

/// Windows only reads them, and an empty text means those of the editor.
void* VariablesFor(const std::wstring& variables) { return variables.empty() ? nullptr : const_cast<wchar_t*>(variables.c_str()); }

/// Every child belongs to this job, and Windows ends the job when its last handle closes: when the editor is gone.
HANDLE ChildrenJob() {
    static const HANDLE job = [] {
        const HANDLE created = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(created, JobObjectExtendedLimitInformation, &limits, sizeof limits);
        return created;
    }();
    return job;
}

/// Pipe where only one end can be given to a child.
bool CreatePipeFor(HANDLE& read, HANDLE& write, bool childReads) {
    SECURITY_ATTRIBUTES security{sizeof security, nullptr, TRUE};
    if (!CreatePipe(&read, &write, &security, kPipeSize)) return false;
    return SetHandleInformation(childReads ? write : read, HANDLE_FLAG_INHERIT, 0);
}

/// Holds a process before the others while it is in use, and gives it back to Windows after that.
class Precedence {
public:
    void Keep(HANDLE process, bool isInUse) {
        const ULONGLONG now = GetTickCount64();
        if (isInUse ? m_isHeld && now < m_again : !m_isHeld) return;
        m_isHeld = isInUse, m_again = now + kSaidAgain;
        SetPriorityClass(process, isInUse ? ABOVE_NORMAL_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS);
        // A mask without a state turns the saving of energy off, and no mask leaves it to Windows.
        PROCESS_POWER_THROTTLING_STATE saving{PROCESS_POWER_THROTTLING_CURRENT_VERSION, 0, 0};
        if (isInUse) saving.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED | PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
        SetProcessInformation(process, ProcessPowerThrottling, &saving, sizeof saving);
    }

private:
    static constexpr ULONGLONG kSaidAgain = 1000; // milliseconds
    ULONGLONG m_again = 0;
    bool m_isHeld = false;
};

/// Starts a program without a window, which waits until ResumeThread. It inherits only these ends of its pipes, not the ones
/// of its siblings.
bool CreateHidden(const std::filesystem::path& program, const std::vector<std::string>& arguments, const std::filesystem::path& folder, const std::wstring& variables, HANDLE input, HANDLE output, HANDLE errors,
                  PROCESS_INFORMATION& information) {
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<unsigned char> storage(size);
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof startup;
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = input;
    startup.StartupInfo.hStdOutput = output;
    startup.StartupInfo.hStdError = errors;
    startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &size);
    HANDLE inherited[] = {input, output, errors};
    const size_t count = errors == output ? 2 : 3; // Windows refuses the same one twice
    UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, count * sizeof(HANDLE), nullptr, nullptr);
    std::wstring command = CommandLineOf(program, arguments);
    const BOOL started = CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT,
                                        VariablesFor(variables), folder.empty() ? nullptr : folder.c_str(), &startup.StartupInfo, &information);
    DeleteProcThreadAttributeList(startup.lpAttributeList);
    return started != FALSE;
}

/// Takes what is in a pipe now. Never waits.
bool Drain(HANDLE pipe, std::string& text) {
    bool hasMore = false;
    char block[8192];
    for (DWORD available = 0, read = 0; PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr) && available; hasMore = true) {
        if (!ReadFile(pipe, block, std::min<DWORD>(available, sizeof block), &read, nullptr)) break;
        text.append(block, read);
    }
    return hasMore;
}

/// A program of the variable PATH. The current folder is left out, because it can be one that the person only opened to read.
std::filesystem::path FindProgram(const wchar_t* name) {
    std::wstring folders(32767, L'\0');
    folders.resize(GetEnvironmentVariableW(L"PATH", folders.data(), static_cast<DWORD>(folders.size())));
    wchar_t path[MAX_PATH] = {};
    const DWORD size = folders.empty() ? 0 : SearchPathW(folders.c_str(), name, nullptr, MAX_PATH, path, nullptr);
    return size && size < MAX_PATH ? std::filesystem::path(path) : std::filesystem::path();
}

} // namespace

std::wstring CommandLineOf(const std::filesystem::path& program, const std::vector<std::string>& arguments) {
    std::wstring command = L"\"" + program.wstring() + L"\"";
    for (const std::string& argument : arguments) command += L" " + Quoted(Wide(argument));
    return command;
}

void EndWithEditor(void* process) { AssignProcessToJobObject(ChildrenJob(), process); }

std::string JoinFields(const std::vector<std::string>& fields) {
    std::string line;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        if (i) line += '\t';
        for (const char letter : fields[i]) {
            if (letter == '\t') line += "\\t";
            else if (letter == '\n') line += "\\n";
            else if (letter == '\\') line += "\\\\";
            else if (letter != '\r') line += letter;
        }
    }
    return line;
}

std::vector<std::string> SplitFields(std::string_view line) {
    std::vector<std::string> fields(1);
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '\t') fields.emplace_back();
        else if (line[i] == '\\' && i + 1 < line.size()) {
            const char next = line[++i];
            fields.back() += next == 't' ? '\t' : next == 'n' ? '\n' : next;
        } else fields.back() += line[i];
    }
    return fields;
}

struct ChildProcess::State {
    HANDLE process = nullptr;
    HANDLE input = nullptr;
    HANDLE output = nullptr;
    DWORD id = 0;
    std::string pending;

    ~State() {
        if (process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT) TerminateProcess(process, 1);
        Close(input);
        Close(output);
        Close(process);
    }
};

ChildProcess::ChildProcess() = default;
ChildProcess::~ChildProcess() = default;
ChildProcess::ChildProcess(ChildProcess&&) noexcept = default;
ChildProcess& ChildProcess::operator=(ChildProcess&&) noexcept = default;

bool ChildProcess::Start(const std::filesystem::path& program, const std::vector<std::string>& arguments, const std::filesystem::path& folder, const std::wstring& variables) {
    m_state = std::make_unique<State>();
    HANDLE childInput = nullptr, childOutput = nullptr;
    if (!CreatePipeFor(childInput, m_state->input, true) || !CreatePipeFor(m_state->output, childOutput, false)) return false;

    PROCESS_INFORMATION information{};
    const bool started = CreateHidden(program, arguments, folder, variables, childInput, childOutput, childOutput, information);
    Close(childInput);
    Close(childOutput);
    if (!started) {
        m_state.reset();
        return false;
    }
    Adopt(information.hProcess, information.hThread, information.dwProcessId);
    return true;
}

bool ChildProcess::StartInTerminal(const std::filesystem::path& program, const std::vector<std::string>& arguments, const std::wstring& variables) {
    m_state = std::make_unique<State>();
    std::wstring command = CommandLineOf(program, arguments);
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION information{};
    if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT, VariablesFor(variables), nullptr, &startup, &information)) {
        m_state.reset();
        return false;
    }
    Adopt(information.hProcess, information.hThread, information.dwProcessId);
    return true;
}

void ChildProcess::Adopt(void* process, void* thread, unsigned long id) {
    EndWithEditor(process);
    ResumeThread(thread);
    CloseHandle(thread);
    m_state->process = process;
    m_state->id = id;
}

void ChildProcess::Send(const std::vector<std::string>& fields) {
    SendLine(JoinFields(fields));
}

void ChildProcess::SendLine(const std::string& text) {
    if (!m_state || !m_state->input) return;
    const std::string line = text + "\n";
    DWORD written = 0;
    WriteFile(m_state->input, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
}

void ChildProcess::SendAllAndClose(const std::string& text) {
    if (!m_state || !m_state->input) return;
    DWORD written = 0;
    WriteFile(m_state->input, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    Close(m_state->input);
}

std::vector<std::string> ChildProcess::ReadLines() {
    std::vector<std::string> lines;
    if (!m_state || !m_state->output) return lines;
    DWORD available = 0;
    std::size_t total = 0;
    while (total < kMaxReadPerFrame && PeekNamedPipe(m_state->output, nullptr, 0, nullptr, &available, nullptr) && available) {
        char block[8192];
        DWORD read = 0;
        if (!ReadFile(m_state->output, block, std::min<DWORD>(available, sizeof block), &read, nullptr)) break;
        m_state->pending.append(block, read);
        total += read;
    }
    std::size_t start = 0;
    for (std::size_t end; (end = m_state->pending.find('\n', start)) != std::string::npos; start = end + 1) {
        std::string line = m_state->pending.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(std::move(line));
    }
    m_state->pending.erase(0, start);
    return lines;
}

bool ChildProcess::IsRunning() const { return m_state && m_state->process && WaitForSingleObject(m_state->process, 0) == WAIT_TIMEOUT; }

unsigned long ChildProcess::ExitCode() const {
    DWORD code = 0;
    if (m_state && !IsRunning()) GetExitCodeProcess(m_state->process, &code);
    return code;
}

unsigned long ChildProcess::Id() const { return m_state ? m_state->id : 0; }

void ChildProcess::Kill() { m_state.reset(); }

ProgramResult RunProgram(const std::filesystem::path& program, const std::vector<std::string>& arguments, const std::filesystem::path& folder, const std::string& input, const std::wstring& variables) {
    constexpr DWORD kLookEvery = 5; // milliseconds
    ProgramResult result;
    HANDLE childInput = nullptr, toChild = nullptr, output = nullptr, childOutput = nullptr, errors = nullptr, childErrors = nullptr;
    PROCESS_INFORMATION information{};
    result.started = CreatePipeFor(childInput, toChild, true) && CreatePipeFor(output, childOutput, false) && CreatePipeFor(errors, childErrors, false) &&
                     CreateHidden(program, arguments, folder, variables, childInput, childOutput, childErrors, information);
    Close(childInput), Close(childOutput), Close(childErrors);
    if (result.started) {
        EndWithEditor(information.hProcess);
        ResumeThread(information.hThread);
        // Apart, because a long text waits until the program reads it, and the program may wait until somebody reads its own.
        std::thread writer([&] {
            for (size_t from = 0; from < input.size();) {
                DWORD written = 0;
                if (!WriteFile(toChild, input.data() + from, static_cast<DWORD>(std::min<size_t>(input.size() - from, kPipeSize)), &written, nullptr)) break;
                from += written;
            }
            Close(toChild);
        });
        // Until the program ends, and not until its pipes do: what it left running in the background can hold them for hours.
        for (bool isRunning = true; isRunning;) {
            const bool hasOutput = Drain(output, result.output), hasErrors = Drain(errors, result.errors);
            isRunning = WaitForSingleObject(information.hProcess, hasOutput || hasErrors ? 0 : kLookEvery) == WAIT_TIMEOUT;
        }
        Drain(output, result.output), Drain(errors, result.errors);
        writer.join();
        GetExitCodeProcess(information.hProcess, &result.code);
    }
    Close(information.hThread), Close(information.hProcess);
    Close(toChild), Close(output), Close(errors);
    return result;
}

bool OpenProgram(const std::filesystem::path& program, const std::vector<std::string>& arguments) {
    std::wstring command = CommandLineOf(program, arguments);
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION information{};
    if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &information)) return false;
    CloseHandle(information.hThread);
    CloseHandle(information.hProcess);
    return true;
}

bool StartApart() {
    BOOL isInJob = FALSE;
    if (!IsProcessInJob(GetCurrentProcess(), nullptr, &isInJob) || !isInJob) return false;
    DWORD desktop = 0;
    GetWindowThreadProcessId(GetShellWindow(), &desktop);
    HANDLE parent = OpenProcess(PROCESS_CREATE_PROCESS, FALSE, desktop);
    if (!parent) return false;
    // A process is born in the jobs of its parent. To let children leave the job of the editor would let go of those of an
    // agent too, because Git Bash takes every child out of a job that allows it.
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<unsigned char> storage(size);
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof startup;
    startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &size);
    UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PARENT_PROCESS, &parent, sizeof parent, nullptr, nullptr);
    std::wstring command = GetCommandLineW();
    PROCESS_INFORMATION information{};
    const BOOL started = CreateProcessW(OwnProgram().c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &startup.StartupInfo, &information);
    DeleteProcThreadAttributeList(startup.lpAttributeList);
    CloseHandle(parent);
    if (!started) return false;
    // When the desktop is in a job too, this one stays, instead of starting again without end.
    const bool isApart = IsProcessInJob(information.hProcess, nullptr, &isInJob) && !isInJob;
    if (isApart) AllowSetForegroundWindow(information.dwProcessId), ResumeThread(information.hThread);
    else TerminateProcess(information.hProcess, EXIT_FAILURE);
    CloseHandle(information.hThread);
    CloseHandle(information.hProcess);
    return isApart;
}

void ComeFirst(bool isInUse) {
    static Precedence own;
    own.Keep(GetCurrentProcess(), isInUse);
}

unsigned long OwnId() { return GetCurrentProcessId(); }

std::filesystem::path OwnProgram() {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return path;
}

std::filesystem::path FindPython() {
    const std::filesystem::path python = FindProgram(L"python.exe");
    // The entry that Windows puts in WindowsApps only opens the store.
    return python.wstring().contains(L"WindowsApps") ? std::filesystem::path() : python;
}

std::filesystem::path FindGit() { return FindProgram(L"git.exe"); }

} // namespace next
