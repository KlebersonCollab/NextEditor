#include "nexthost/services/own_keeper.h"
#include "platform/files.h"
#include "platform/json_text.h"
#include "platform/process.h"
#include <cstdlib>
#include <exception>
#include <format>
#include <string>
#include <system_error>
#include <thread>
#include <vector>
#include <windows.h>

namespace next::services::own {
namespace {

namespace fs = std::filesystem;

constexpr int kNotKept = 3;
constexpr size_t kLastWords = 16 << 10;
constexpr DWORD kLooksEvery = 200, kWaitsForEnd = 10000; // milliseconds

/// Seconds without those that the computer slept, in which the script did nothing either.
double Awake() {
    ULONGLONG ticks = 0;
    QueryUnbiasedInterruptTime(&ticks);
    return static_cast<double>(ticks) / 1e7;
}

/// All that the script says until nobody has its output any more. Only the end of it stays.
void Listen(HANDLE output, std::string& last) {
    char block[4096];
    for (DWORD count = 0; ::ReadFile(output, block, sizeof block, &count, nullptr) && count;) {
        last.append(block, count);
        if (last.size() > 2 * kLastWords) last.erase(0, last.size() - kLastWords);
    }
    if (last.size() > kLastWords) last.erase(0, last.size() - kLastWords);
}

struct End {
    DWORD code = 1;
    bool isByTime = false, isStopped = false;
    std::string words = {};
};

/// Throws when the program does not start.
End RunIt(const fs::path& folder) {
    const Json run = Json::parse(next::ReadFile(folder / kRun));
    const double endsAt = Awake() + run.at("minutes").get<double>() * 60;
    // Without KILL_ON_JOB_CLOSE an end of this keeper, such as in the Task Manager, would leave the script alone on the card.
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits)) throw std::runtime_error(std::format("Windows error {}", GetLastError()));
    const WaitingProgram made = CreateWaiting(PathFrom(run.at("program")), run.at("arguments").get<std::vector<std::string>>(), PathFrom(run.at("folder")), OwnVariables());
    if (made.input) CloseHandle(made.input); // it has nobody to ask
    if (!made.process) {
        if (made.output) CloseHandle(made.output);
        throw std::runtime_error(std::format("It did not start: {}", std::system_category().message(static_cast<int>(made.problem))));
    }
    if (!AssignProcessToJobObject(job, made.process)) {
        const DWORD why = GetLastError();
        TerminateProcess(made.process, 1);
        throw std::runtime_error(std::format("It could not be held, Windows error {}", why));
    }
    End end;
    std::thread listener(Listen, made.output, std::ref(end.words));
    ResumeThread(made.thread);
    std::error_code problem;
    while (WaitForSingleObject(made.process, kLooksEvery) == WAIT_TIMEOUT) {
        end.isStopped = fs::exists(folder / kStop, problem), end.isByTime = !end.isStopped && Awake() >= endsAt;
        if (end.isStopped || end.isByTime) break;
    }
    if (!end.isStopped && !end.isByTime) GetExitCodeProcess(made.process, &end.code);
    TerminateJobObject(job, 1);
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION left{};
    for (DWORD waited = 0; waited < kWaitsForEnd && QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &left, sizeof left, nullptr) && left.ActiveProcesses; waited += 20) Sleep(20);
    listener.join();
    CloseHandle(made.output), CloseHandle(made.thread), CloseHandle(made.process), CloseHandle(job);
    return end;
}

} // namespace

int RunKeeper(const fs::path& folder) {
    std::error_code problem;
    const HANDLE alive = CreateFileW((folder / kAlive).c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (alive == INVALID_HANDLE_VALUE) return kNotKept;
    if (fs::exists(folder / kEnded, problem) || fs::exists(folder / kStop, problem)) return CloseHandle(alive), kNotKept;
    const std::string id = std::to_string(OwnId());
    DWORD written = 0;
    WriteFile(alive, id.data(), static_cast<DWORD>(id.size()), &written, nullptr);
    Json said;
    try {
        const End end = RunIt(folder);
        said = {{"code", end.code}, {"isByTime", end.isByTime}, {"isStopped", end.isStopped}, {"words", Decoded(end.words)}};
    } catch (const std::exception& wrong) {
        said = {{"problem", wrong.what()}};
    }
    const std::string wrong = WriteWhole(folder / kEnded, said.dump(1, ' ', false, Json::error_handler_t::replace));
    CloseHandle(alive); // only now, so that one who sees it gone finds how it ended
    return wrong.empty() ? EXIT_SUCCESS : EXIT_FAILURE;
}

bool IsKept(const fs::path& folder) {
    const HANDLE file = CreateFileW((folder / kAlive).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) return CloseHandle(file), false; // left by a computer that lost its power
    const DWORD why = GetLastError();
    return why != ERROR_FILE_NOT_FOUND && why != ERROR_PATH_NOT_FOUND;
}

} // namespace next::services::own
