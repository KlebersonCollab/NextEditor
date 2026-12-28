#include "platform/crash_codes.h"
#include "platform/crash_report.h"
#include "platform/files.h"
#include "platform/process.h"
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <format>
#include <fstream>
#include <vector>
#include <windows.h>

#include <dbghelp.h>

namespace next {
namespace {

constexpr std::size_t kShownCalls = 64;
/// Enough for a stack of 1 MB that is full.
constexpr int kDeepestStack = 100000;
constexpr std::size_t kShownLines = 40;
constexpr std::size_t kLongestName = 1024;

/// The process that broke, stopped in its handler and waiting for the report.
struct Broken {
    HANDLE process = nullptr;
    HANDLE thread = nullptr;
    DWORD processId = 0;
    DWORD threadId = 0;
    unsigned long long pointers = 0;
    int quiet = 0;
    EXCEPTION_RECORD record{};
    CONTEXT context{};

    template <typename T>
    bool Read(const void* from, T& into) const { return ReadProcessMemory(process, from, &into, sizeof into, nullptr); }

    bool Open(const std::string& request) {
        if (std::sscanf(request.c_str(), "%lu %lu %llu %d", &processId, &threadId, &pointers, &quiet) != 4) return false;
        process = OpenProcess(PROCESS_ALL_ACCESS, FALSE, processId);
        thread = OpenThread(THREAD_ALL_ACCESS, FALSE, threadId);
        EXCEPTION_POINTERS exception{};
        return process && thread && Read(reinterpret_cast<const void*>(static_cast<ULONG_PTR>(pointers)), exception) && Read(exception.ExceptionRecord, record) && Read(exception.ContextRecord, context);
    }
};

std::string WhatHappened(const EXCEPTION_RECORD& record) {
    switch (record.ExceptionCode) {
    case EXCEPTION_ACCESS_VIOLATION: {
        const ULONG_PTR kind = record.ExceptionInformation[0];
        return std::format("{} memory that is not there, at address 0x{:X} (access violation)", kind == 0 ? "Read" : kind == 1 ? "Wrote to" : "Ran", record.ExceptionInformation[1]);
    }
    case EXCEPTION_STACK_OVERFLOW: return "A function called itself without end (stack overflow)";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "Division by zero";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "Code that should never run was reached (illegal instruction)";
    case kUncaughtException: return "C++ exception that nobody caught, its message is at the end of the log";
    case kAborted: return "The program gave up (abort)";
    default: return std::format("Exception 0x{:08X}", record.ExceptionCode);
    }
}

/// "next::CodeEditor::Draw  (editor_code.cpp:104)", or the module and the offset when there are no symbols.
std::string NameOf(HANDLE process, DWORD64 address) {
    alignas(SYMBOL_INFO) char memory[sizeof(SYMBOL_INFO) + kLongestName] = {};
    auto& symbol = *reinterpret_cast<SYMBOL_INFO*>(memory);
    symbol.SizeOfStruct = sizeof(SYMBOL_INFO);
    symbol.MaxNameLen = kLongestName - 1;
    IMAGEHLP_MODULE64 module{};
    module.SizeOfStruct = sizeof module;
    const bool hasModule = SymGetModuleInfo64(process, address, &module);
    DWORD64 offset = 0;
    if (!SymFromAddr(process, address, &offset, &symbol)) return hasModule ? std::format("{} + 0x{:X}", module.ModuleName, address - module.BaseOfImage) : std::format("0x{:X}", address);
    const char* name = symbol.Name; // the member is declared as an array of one letter
    IMAGEHLP_LINE64 line{};
    line.SizeOfStruct = sizeof line;
    DWORD column = 0;
    if (!SymGetLineFromAddr64(process, address, &column, &line)) return std::format("{}  ({})", name, hasModule ? module.ModuleName : "?");
    return std::format("{}  ({}:{})", name, std::filesystem::path(line.FileName).filename().string(), line.LineNumber);
}

std::vector<std::string> ReadStack(const Broken& broken) {
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_LOAD_LINES | SYMOPT_DEFERRED_LOADS | SYMOPT_FAIL_CRITICAL_ERRORS);
    // Only the folder of the program, so that Windows never looks for symbols on the network.
    SymInitialize(broken.process, OwnProgram().parent_path().string().c_str(), TRUE);
    CONTEXT context = broken.context;
    STACKFRAME64 frame{};
    frame.AddrPC = {context.Rip, 0, AddrModeFlat};
    frame.AddrFrame = {context.Rbp, 0, AddrModeFlat};
    frame.AddrStack = {context.Rsp, 0, AddrModeFlat};
    std::vector<std::string> stack;
    DWORD64 last = 0;
    int repeated = 0;
    const auto endRepetition = [&] {
        if (repeated > 0) stack.back() += std::format("  and {} times more", repeated);
        repeated = 0;
    };
    for (int depth = 0; depth < kDeepestStack && stack.size() < kShownCalls; ++depth) {
        if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, broken.process, broken.thread, &frame, &context, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr) || !frame.AddrPC.Offset) break;
        if (frame.AddrPC.Offset == last) {
            ++repeated;
            continue;
        }
        endRepetition();
        last = frame.AddrPC.Offset;
        stack.push_back(NameOf(broken.process, last - (depth == 0 ? 0 : 1))); // a return address is one past its call
    }
    endRepetition();
    SymCleanup(broken.process);
    return stack;
}

/// The first function of the editor itself, because the libraries only show where the mistake was noticed.
std::string WhereItBroke(const std::vector<std::string>& stack) {
    for (const std::string& name : stack)
        if (name.starts_with("next::") && !name.contains("ReportException") && !name.contains("ReportAbort")) return name;
    return stack.empty() ? "unknown" : stack.front();
}

void WriteDump(const Broken& broken, const std::filesystem::path& path) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    MINIDUMP_EXCEPTION_INFORMATION exception{broken.threadId, reinterpret_cast<EXCEPTION_POINTERS*>(static_cast<ULONG_PTR>(broken.pointers)), TRUE};
    MiniDumpWriteDump(broken.process, broken.processId, file, static_cast<MINIDUMP_TYPE>(MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithThreadInfo), &exception, nullptr, nullptr);
    CloseHandle(file);
}

std::deque<std::string> EndOf(const std::filesystem::path& log) {
    std::deque<std::string> lines;
    std::ifstream file(log);
    for (std::string line; std::getline(file, line);) {
        lines.push_back(std::move(line));
        if (lines.size() > kShownLines) lines.pop_front();
    }
    return lines;
}

void WriteText(const std::filesystem::path& path, const std::string& when, const std::string& what, const std::string& where, const std::vector<std::string>& stack, const std::filesystem::path& log) {
    std::ofstream file(path);
    file << "NextEditor, crash report\n\n" << kWhat << what << '\n' << kWhere << where << '\n' << "When:    " << when << "\n\nCalls, from the last one to the first\n";
    for (std::size_t i = 0; i < stack.size(); ++i) file << std::format("  {:>2}  {}\n", i, stack[i]);
    file << "\nEnd of the log (all of it is in editor.log)\n";
    for (const std::string& line : EndOf(log)) file << "  " << line << '\n';
}

/// Returns false when the person does not want it.
bool OfferToOpenAgain(const std::filesystem::path& folder, const std::string& where, const std::filesystem::path& opened, std::vector<std::string> arguments) {
    const std::wstring text = L"The editor closed because of an error in\n" + std::wstring(where.begin(), where.end()) + L"\n\nThe report and the log are in\n" + folder.wstring() + L"\n\nOpen the editor again?";
    if (MessageBoxW(nullptr, text.c_str(), L"NextEditor", MB_YESNO | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST) != IDYES) return false;
    arguments.insert(arguments.end(), {"--after-crash", PathText(folder)});
    if (!opened.empty()) arguments.push_back(PathText(opened));
    OpenProgram(OwnProgram(), arguments);
    return true;
}

} // namespace

int WriteCrashReport(const std::string& request, const std::filesystem::path& log, const std::filesystem::path& opened, const std::vector<std::string>& carried) {
    Broken broken;
    if (!broken.Open(request)) return EXIT_FAILURE;
    SYSTEMTIME now;
    GetLocalTime(&now);
    const std::string day = std::format("{:04}-{:02}-{:02}", now.wYear, now.wMonth, now.wDay);
    const std::filesystem::path folder = log.parent_path().parent_path() / "crashes" / std::format("{}_{:02}-{:02}-{:02}_{}", day, now.wHour, now.wMinute, now.wSecond, broken.processId);
    std::error_code problem;
    std::filesystem::create_directories(folder, problem);

    const std::vector<std::string> stack = ReadStack(broken);
    const std::string where = WhereItBroke(stack);
    WriteText(folder / "crash.txt", std::format("{} {:02}:{:02}:{:02}", day, now.wHour, now.wMinute, now.wSecond), WhatHappened(broken.record), where, stack, log);
    WriteDump(broken, folder / "crash.dmp");
    std::filesystem::copy_file(log, folder / "editor.log", problem);
    TerminateProcess(broken.process, broken.record.ExceptionCode); // its frozen window goes away before the question
    return broken.quiet || OfferToOpenAgain(folder, where, opened, carried) ? EXIT_SUCCESS : kStaysClosed;
}

} // namespace next
