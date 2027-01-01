#include "platform/kept_process.h"
#include "git/askpass.h"
#include "platform/files.h"
#include "platform/json_text.h"
#include "platform/process.h"
#include "remote/channel.h"
#include "remote/kept_pipe.h"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cwchar>
#include <deque>
#include <format>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <windows.h>

#include <bcrypt.h>

namespace next {
namespace {

constexpr size_t kMaxReadPerFrame = 1 << 18;
constexpr size_t kMostUnread = 1 << 20; // bytes of a terminal that wait for the window, and then the program waits
constexpr size_t kMostUnsent = 1 << 26; // bytes for a terminal, as in PseudoConsole
constexpr ULONGLONG kOpensIn = 20000;                    // milliseconds, for a keeper that this window started
constexpr std::chrono::milliseconds kAnswersIn(250);     // that Kill gives a keeper which said nothing yet
constexpr std::chrono::milliseconds kGoodbye(5000);      // that Kill and Leave wait at most, on a computer that is too busy
constexpr int kTriesToAsk = 100;
constexpr const wchar_t* kProgram = L"nexthost.exe";
constexpr const char* kFell = "The program that holds it ended";
constexpr const char* kTaken = "Another window has it now";

std::string NewName() {
    unsigned char bytes[16] = {};
    BCryptGenRandom(nullptr, bytes, sizeof bytes, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    std::string name;
    for (const unsigned char byte : bytes) name += std::format("{:02x}", byte);
    return name;
}

/// The names of the keepers whose program this window has. Apart from the lock of each one, which waits for its keeper now and then.
struct Held {
    std::mutex mutex;
    std::vector<std::string> keepers;
};
Held& GetHeld() {
    static Held held;
    return held;
}

/// What the keeper with this name needs to start the program.
Json StartOf(const std::string& id, const KeeperPlace& place, const std::filesystem::path& program, const std::vector<std::string>& arguments, const std::filesystem::path& folder, const std::wstring& variables) {
    // The keeper has the variables of the desktop, so it is always told these.
    const std::wstring all = variables.empty() ? VariablesWith({}, {}) : variables;
    const auto isNamed = [](std::wstring_view one, const wchar_t* name) { return one.starts_with(name) && one.substr(std::wcslen(name)).starts_with(L'='); };
    Json each = Json::array();
    std::string secret; // for the questions of ssh, in the place of that of this window, which ends before the program
    for (const wchar_t* one = all.c_str(); *one; one += std::wcslen(one) + 1) {
        if (isNamed(one, askpass::kTokenVariable)) continue;
        if (!isNamed(one, askpass::kPipeVariable)) {
            each.push_back(Utf8(one));
            continue;
        }
        secret = NewName() + NewName();
        each.push_back(Utf8(std::format(L"{}={}{}", askpass::kPipeVariable, askpass::kKeptPipe, std::wstring(id.begin(), id.end()))));
        each.push_back(Utf8(askpass::kTokenVariable) + "=" + secret);
    }
    std::error_code problem;
    Json start = {{"program", PathText(program)}, {"arguments", arguments}, {"folder", PathText(folder.empty() ? std::filesystem::current_path(problem) : folder)}, {"variables", std::move(each)}};
    if (!secret.empty()) start["secret"] = secret;
    if (!place.ceiling.empty()) start["ceiling"] = {{"name", place.ceiling}, {"processor", place.limits.processor}, {"memory", place.limits.memory}, {"programs", place.limits.programs}, {"away", place.limits.away}};
    return start;
}

std::string MessageOf(const Json& start) { return "start " + start.dump(-1, ' ', false, Json::error_handler_t::replace) + "\n"; }

bool CanStart(const KeeperPlace& place, const std::filesystem::path& program) {
    std::error_code problem;
    return std::filesystem::is_regular_file(place.keeper, problem) && std::filesystem::is_regular_file(program, problem);
}

/// A window has this sign as long as it has the program of the keeper. Windows takes it back when the window ends, however it does.
std::wstring SignOf(const std::string& keeper) { return L"Local\\NextEditor-uses-" + std::wstring(keeper.begin(), keeper.end()); }

bool HasWindow(const std::string& keeper) {
    const HANDLE sign = OpenMutexW(SYNCHRONIZE, FALSE, SignOf(keeper).c_str());
    if (sign) CloseHandle(sign);
    return sign;
}

/// The process of a keeper whose pipe nobody reaches, because it is held before it makes the next place in it. It is known by the line that
/// started it, so it is never another one that got its number. Null when it is not there, or when this window may not end it.
HANDLE FindKeeper(const std::string& keeper) {
    for (const Program& each : ReadPrograms()) {
        if (_wcsicmp(std::filesystem::path(each.name).c_str(), kProgram) != 0) continue;
        const HANDLE program = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, each.id);
        if (!program) continue;
        std::string line = CommandOf(program);
        std::erase(line, '"');
        if (line.contains("--keep " + keeper)) return program;
        CloseHandle(program);
    }
    return nullptr;
}

} // namespace

struct KeptProcess::State {
    struct Line {
        uint64_t number = 0;
        std::string text;
    };

    // Set before the threads begin.
    std::string id;
    std::string first;
    std::filesystem::path keeper;
    std::vector<std::string> arguments;

    mutable std::mutex mutex;
    std::condition_variable changed;
    std::deque<std::string> toSend;
    std::deque<Line> lines;
    /// Of a terminal, the number of its first byte that is still here, and how much waits for the keeper.
    std::string output;
    uint64_t outputFrom = 1;
    size_t unsent = 0;
    KeptTerminal::Size size;
    std::unique_ptr<KeptPipe> pipe;
    std::optional<unsigned long> code;
    std::string problem;
    unsigned long process = 0;
    uint64_t last = 0, read = 0, before = 0;
    bool isAttached = false, isRefused = false, isTaken = false, takesInput = true;
    /// All that the program will say is here, whatever the reason.
    bool isOver = false;
    /// Nobody is at the other end any more.
    bool isClosed = false;
    /// Nobody reads any more.
    bool isUnread = false;
    /// The window does not want it any more, so what waits has to end.
    bool stops = false;
    /// While this window has the program.
    HANDLE sign = nullptr;
    std::thread reader, writer;

    ~State() {
        {
            const std::scoped_lock lock(mutex);
            stops = true;
            if (pipe) pipe->Stop();
            changed.notify_all();
        }
        if (reader.joinable()) reader.join();
    }

    /// The thread that talks to the keeper, from its start to its end.
    void Run() {
        if (Connect() && pipe->Write(std::exchange(first, {}))) {
            writer = std::thread([this] { Write(); });
            while (const std::optional<std::string> line = pipe->ReadLine())
                if (!Take(*line)) break;
            pipe->Stop();
        }
        {
            const std::scoped_lock lock(mutex);
            Hold(false);
            isOver = isClosed = true;
            if (!code && problem.empty()) problem = kFell;
            changed.notify_all();
        }
        if (writer.joinable()) writer.join();
    }

    /// Starts the keeper, when it is a new one, and waits until it has its pipe.
    bool Connect() {
        const HANDLE started = keeper.empty() ? nullptr : OpenApart(keeper, arguments, keeper.parent_path());
        if (!keeper.empty() && !started) return Fail("The program that holds it did not start");
        const DWORD own = started ? GetProcessId(started) : 0;
        std::unique_ptr<KeptPipe> opened;
        // One that was there before has a program at work, so it is waited for as long as it is there.
        for (const ULONGLONG giveUp = GetTickCount64() + kOpensIn; !opened && (!started || GetTickCount64() < giveUp);) {
            if (void* const end = KeptPipe::Connect(id)) {
                opened = std::make_unique<KeptPipe>(end);
                break;
            }
            // A keeper that is not there yet is waited for. One that was there and is gone does not come back.
            if (started ? WaitForSingleObject(started, 10) == WAIT_OBJECT_0 : !KeptPipe::IsThere(id)) break;
            if (!started) Sleep(10);
            const std::scoped_lock lock(mutex);
            if (stops) break;
        }
        // Another program could have made a pipe with this name, and would get the variables.
        const unsigned long at = opened ? opened->Keeper() : 0;
        const bool isKeeper = at && (started ? at == own : _wcsicmp(ProgramOf(at).filename().c_str(), kProgram) == 0);
        const std::scoped_lock lock(mutex);
        const bool isWanted = isKeeper && !stops;
        if (isWanted) pipe = std::move(opened), changed.notify_all();
        if (started && !isWanted) TerminateProcess(started, EXIT_FAILURE); // it has no program yet
        if (started) CloseHandle(started);
        return isWanted;
    }

    /// This window has the program of the keeper from now on, or has it no more.
    void Hold(bool holds) {
        if (holds && !sign) sign = CreateMutexW(nullptr, FALSE, SignOf(id).c_str());
        if (!holds && sign) CloseHandle(std::exchange(sign, nullptr));
        Held& held = GetHeld();
        const std::scoped_lock lock(held.mutex);
        std::erase(held.keepers, id);
        if (holds) held.keepers.push_back(id);
    }

    /// The program was there before this window, which did not reach its keeper yet. Under the lock.
    bool IsUnreached() const { return keeper.empty() && !pipe && !isClosed; }

    bool Fail(const char* why) {
        const std::scoped_lock lock(mutex);
        problem = why;
        return false;
    }

    /// One message of the keeper. False when nothing more comes.
    bool Take(std::string_view message) {
        const std::string_view word = TakeWord(message);
        std::unique_lock lock(mutex);
        changed.notify_all();
        if (word == "bytes") {
            changed.wait(lock, [this] { return stops || isUnread || output.size() < kMostUnread; });
            if (!isUnread) output += FromOneLine(message);
        } else if (word == "line") {
            const std::string_view number = TakeWord(message);
            uint64_t value = 0;
            std::from_chars(number.data(), number.data() + number.size(), value);
            if (value > last) lines.push_back({last = value, std::string(message)});
        } else if (word == "attached") {
            const Json said = Json::parse(message, nullptr, false);
            if (said.is_object()) process = said.value("process", 0UL), before = said.value("last", uint64_t{0}), takesInput = said.value("takesInput", true);
            if (said.is_object() && said.contains("columns")) {
                output = said.value("modes", ""), outputFrom = said.value("first", uint64_t{1}) - output.size();
                size = {said.value("columns", 0), said.value("rows", 0)};
            }
            if (!keeper.empty()) before = 0; // this window started it, so the first questions of the terminal are for this one
            isAttached = true;
            Hold(true);
        } else if (word == "ended") {
            unsigned long value = 1;
            std::from_chars(message.data(), message.data() + message.size(), value);
            code = value, takesInput = false;
            isOver = true; // the keeper stays until Kill tells it that nobody needs its lines
        } else if (word == "taken") {
            isTaken = true, takesInput = false, problem = kTaken;
            return false;
        } else if (word == "failed" || (word == "refused" && !isAttached)) {
            problem = message, isRefused = word == "refused";
            return false;
        }
        return true;
    }

    void Write() {
        std::unique_lock lock(mutex);
        while (true) {
            changed.wait(lock, [this] { return !toSend.empty() || stops || isClosed; });
            if (toSend.empty() || isClosed) return;
            const std::string text = std::move(toSend.front());
            lock.unlock();
            const bool isWritten = pipe->Write(text);
            lock.lock();
            // It leaves the list only now, so that who waits for an empty one knows that all of it went.
            toSend.pop_front();
            unsent -= text.size();
            changed.notify_all();
            if (!isWritten) return;
        }
    }

    void Post(std::string message) {
        const std::scoped_lock lock(mutex);
        if (isTaken || isClosed) return;
        unsent += message.size();
        toSend.push_back(std::move(message));
        changed.notify_all();
    }

    bool HasRoomFor(size_t size) const {
        const std::scoped_lock lock(mutex);
        return unsent + size <= kMostUnsent;
    }
};

KeptProcess::KeptProcess() = default;
KeptProcess::~KeptProcess() { Kill(); }
KeptProcess::KeptProcess(KeptProcess&&) noexcept = default;
KeptProcess& KeptProcess::operator=(KeptProcess&& other) noexcept {
    if (this != &other) Kill(), m_state = std::move(other.m_state);
    return *this;
}

void KeptProcess::Open(std::string id, std::string first, const KeeperPlace* place) {
    Kill();
    m_state = std::make_unique<State>();
    m_state->id = std::move(id), m_state->first = std::move(first);
    if (place) {
        m_state->keeper = place->keeper;
        m_state->arguments = {"--keep", m_state->id, "--store", PathText(place->store), "--editor", PathText(OwnProgram()), "--idle", std::format("{}", place->hours * 3600)};
        if (place->owner) m_state->arguments.insert(m_state->arguments.end(), {"--owner", std::to_string(place->owner), "--hidden"});
    }
    m_state->reader = std::thread([state = m_state.get()] { state->Run(); });
}

bool KeptProcess::Start(const KeeperPlace& place, const std::filesystem::path& program, const std::vector<std::string>& arguments, const std::filesystem::path& folder, const std::wstring& variables) {
    if (!CanStart(place, program)) return false;
    const std::string id = NewName();
    Open(id, MessageOf(StartOf(id, place, program, arguments, folder, variables)), &place);
    return true;
}

bool KeptProcess::Attach(const std::string& keeper, uint64_t after) {
    if (keeper.empty() || !KeptPipe::IsThere(keeper)) return false;
    Open(keeper, std::format("attach {}\n", after), nullptr);
    m_state->last = m_state->read = after;
    return true;
}

bool KeptProcess::WasAlone(const std::filesystem::path& store, const std::string& keeper) {
    std::error_code problem;
    return !keeper.empty() && std::filesystem::exists(MarkOfAlone(store, keeper), problem);
}

void KeptProcess::Send(const std::vector<std::string>& fields) { SendLine(JoinFields(fields)); }

void KeptProcess::SendLine(const std::string& text) {
    if (!m_state) return;
    // Each message is one line, so a text of more lines is as many messages. The program gets the same.
    std::string message;
    for (size_t from = 0; from <= text.size();) {
        const size_t end = std::min(text.find('\n', from), text.size());
        message.append("send ").append(text, from, end - from).push_back('\n');
        from = end + 1;
    }
    m_state->Post(std::move(message));
}

void KeptProcess::SendAllAndClose(const std::string& text) {
    const size_t end = text.rfind('\n');
    if (end != std::string::npos) SendLine(text.substr(0, end));
    if (m_state) m_state->Post("last " + (end == std::string::npos ? text : text.substr(end + 1)) + "\n");
}

std::vector<std::string> KeptProcess::ReadLines() {
    std::vector<std::string> read;
    if (!m_state) return read;
    const std::scoped_lock lock(m_state->mutex);
    for (size_t size = 0; !m_state->lines.empty() && size < kMaxReadPerFrame; m_state->lines.pop_front()) {
        State::Line& line = m_state->lines.front();
        size += line.text.size() + 1;
        m_state->read = line.number;
        read.push_back(std::move(line.text));
    }
    return read;
}

bool KeptProcess::IsRunning() const {
    if (!m_state) return false;
    const std::scoped_lock lock(m_state->mutex);
    return !m_state->isOver || !m_state->lines.empty() || !m_state->output.empty();
}

unsigned long KeptProcess::ExitCode() const {
    if (!m_state || IsRunning()) return 0;
    const std::scoped_lock lock(m_state->mutex);
    return m_state->code.value_or(EXIT_FAILURE);
}

unsigned long KeptProcess::Id() const {
    if (!m_state) return 0;
    const std::scoped_lock lock(m_state->mutex);
    return m_state->process;
}

void KeptProcess::Kill() {
    if (!m_state) return;
    State& state = *m_state;
    {
        std::unique_lock lock(state.mutex);
        // A new keeper that nobody reached yet goes away by itself, without a program. One that this window comes back to has a program,
        // so it is told as soon as it is reached. Another window that has the program meanwhile keeps it, so nothing is told then.
        const auto isOfAnother = [&] { return state.IsUnreached() && HasWindow(state.id); };
        if ((state.pipe || state.keeper.empty()) && !state.isTaken && !state.isClosed && !isOfAnother()) {
            state.isUnread = true;
            state.toSend.emplace_back("end\n");
            state.unsent += state.toSend.back().size();
            state.changed.notify_all();
            // One that does not answer is ended itself, and its program with it, because nobody would have that any more.
            const bool isSilent = state.keeper.empty() && !state.changed.wait_for(lock, kAnswersIn, [&] { return state.isClosed || state.isAttached; });
            if (!isSilent || !isOfAnother()) {
                const HANDLE silent = !isSilent ? nullptr : state.pipe ? OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, state.pipe->Keeper()) : FindKeeper(state.id);
                if (silent) TerminateProcess(silent, EXIT_FAILURE);
                // The keeper ends at once, and that closes the pipe.
                const ULONGLONG giveUp = GetTickCount64() + kGoodbye.count();
                state.changed.wait_for(lock, kGoodbye, [&] { return state.isClosed; });
                // Its pipe can be gone a moment before the job that ends the program.
                if (const ULONGLONG now = GetTickCount64(); silent) WaitForSingleObject(silent, now < giveUp ? static_cast<DWORD>(giveUp - now) : 0), CloseHandle(silent);
            }
        }
    }
    m_state.reset();
}

void KeptProcess::Leave() {
    if (!m_state) return;
    State& state = *m_state;
    {
        std::unique_lock lock(state.mutex);
        state.changed.wait_for(lock, kGoodbye, [&] { return state.isClosed || (state.isAttached && state.toSend.empty()); });
    }
    m_state.reset();
}

const std::string& KeptProcess::Keeper() const {
    static const std::string nobody;
    return m_state ? m_state->id : nobody;
}

uint64_t KeptProcess::LastLine() const {
    if (!m_state) return 0;
    const std::scoped_lock lock(m_state->mutex);
    return m_state->read;
}

uint64_t KeptProcess::LastBefore() const {
    if (!m_state) return 0;
    const std::scoped_lock lock(m_state->mutex);
    return m_state->before;
}

void KeptProcess::Have(uint64_t line) {
    if (m_state) m_state->Post(std::format("have {}\n", line));
}

bool KeptProcess::IsRefused() const {
    if (!m_state) return false;
    const std::scoped_lock lock(m_state->mutex);
    if (!m_state->IsUnreached()) return m_state->isRefused;
    if (HasWindow(m_state->id)) return true;
    const HANDLE program = FindKeeper(m_state->id);
    if (program) CloseHandle(program);
    return !program && KeptPipe::IsThere(m_state->id);
}

bool KeptProcess::EndRefused(const std::string& keeper) {
    const KeptPipe pipe(KeptPipe::Connect(keeper));
    const unsigned long process = pipe.Keeper();
    if (process && _wcsicmp(ProgramOf(process).filename().c_str(), kProgram) != 0) return !KeptPipe::IsThere(keeper);
    const HANDLE program = process ? OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, process) : FindKeeper(keeper);
    if (!program) return !KeptPipe::IsThere(keeper);
    TerminateProcess(program, EXIT_FAILURE); // its job ends what it keeps
    const bool isEnded = WaitForSingleObject(program, static_cast<DWORD>(kGoodbye.count())) == WAIT_OBJECT_0;
    CloseHandle(program);
    return isEnded;
}

bool KeptProcess::Knows(const std::string& keeper, unsigned long process, std::string_view secret) {
    if (secret.empty() || secret.contains('\n')) return false;
    // All the places in its pipe are taken for a moment when somebody else came just now.
    void* end = nullptr;
    for (int i = 0; !(end = KeptPipe::Connect(keeper)) && i < kTriesToAsk && KeptPipe::IsThere(keeper); ++i) Sleep(10);
    KeptPipe pipe(end);
    const unsigned long at = pipe.Keeper();
    if (!at || _wcsicmp(ProgramOf(at).filename().c_str(), kProgram) != 0) return false;
    return pipe.Write(std::format("asks {} {}\n", process, secret)) && pipe.ReadLine() == "asks yes";
}

std::vector<std::string> KeptProcess::HeldKeepers() {
    Held& held = GetHeld();
    const std::scoped_lock lock(held.mutex);
    return held.keepers;
}

bool KeptProcess::IsTaken() const {
    if (!m_state) return false;
    const std::scoped_lock lock(m_state->mutex);
    return m_state->isTaken;
}

bool KeptProcess::TakesInput() const {
    if (!m_state) return false;
    const std::scoped_lock lock(m_state->mutex);
    return m_state->takesInput && !m_state->isOver;
}

std::string KeptProcess::Problem() const {
    if (!m_state) return {};
    const std::scoped_lock lock(m_state->mutex);
    return m_state->problem;
}

std::string KeptTerminal::Start(const KeeperPlace& place, const std::filesystem::path& program, const std::vector<std::string>& arguments, const std::filesystem::path& folder, int columns, int rows, const std::wstring& variables) {
    if (!CanStart(place, program)) return "The program is not there, or the one that holds it";
    KeeperPlace own = place;
    own.ceiling.clear();
    const std::string id = NewName();
    Json start = StartOf(id, own, program, arguments, folder, variables);
    start["terminal"] = {{"columns", columns}, {"rows", rows}};
    m_wasBefore = false;
    m_process.Open(id, MessageOf(start), &place);
    return "";
}

bool KeptTerminal::Attach(const std::string& keeper) {
    m_wasBefore = false;
    return m_process.Attach(keeper, 0);
}

bool KeptTerminal::Write(std::string_view text) {
    if (!m_process.m_state || text.empty()) return true;
    if (!m_process.m_state->HasRoomFor(text.size())) return false;
    m_process.m_state->Post("type " + InOneLine(text) + "\n");
    return true;
}

std::string KeptTerminal::Read() {
    if (!m_process.m_state) return {};
    KeptProcess::State& state = *m_process.m_state;
    const std::scoped_lock lock(state.mutex);
    size_t size = std::min(state.output.size(), kMaxReadPerFrame);
    // Either all of it is from before this window, or nothing.
    if (size && state.outputFrom <= state.before) size = static_cast<size_t>(std::min<uint64_t>(size, state.before + 1 - state.outputFrom));
    m_wasBefore = size && state.outputFrom <= state.before;
    std::string text = state.output.substr(0, size);
    state.output.erase(0, size);
    state.outputFrom += size;
    state.changed.notify_all();
    return text;
}

bool KeptTerminal::HasAllBefore() const {
    if (!m_process.m_state) return true;
    const std::scoped_lock lock(m_process.m_state->mutex);
    return m_process.m_state->isAttached && m_process.m_state->outputFrom > m_process.m_state->before;
}

KeptTerminal::Size KeptTerminal::SizeBefore() const {
    if (!m_process.m_state) return {};
    const std::scoped_lock lock(m_process.m_state->mutex);
    return m_process.m_state->size;
}

void KeptTerminal::Resize(int columns, int rows) {
    if (m_process.m_state) m_process.m_state->Post(std::format("size {} {}\n", std::max(columns, 1), std::max(rows, 1)));
}

} // namespace next
