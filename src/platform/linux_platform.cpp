#if !defined(_WIN32)

#include "platform/agent_ceiling.h"
#include "platform/crash_report.h"
#include "platform/file_hash.h"
#include "platform/file_types.h"
#include "platform/files.h"
#include "platform/guard.h"
#include "platform/ico.h"
#include "platform/kept_process.h"
#include "platform/look_back.h"
#include "platform/move_files.h"
#include "platform/piped_program.h"
#include "platform/process.h"
#include "platform/processors.h"
#include "platform/read_picture.h"
#include "platform/recorder.h"
#include "platform/reports.h"
#include "platform/secret_text.h"
#include "platform/shortcut.h"
#include "platform/web.h"
#include "platform/web_send.h"
#include "platform/windows_log.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <sstream>
#include <stb_image.h>
#include <stb_image_write.h>
#include <system_error>
#include <thread>
#include <unistd.h>

namespace next {

namespace fs = std::filesystem;

// ─── secret_text.h ──────────────────────────────────────────────────────────

Wiped::~Wiped() {
    if (!text.empty()) ::explicit_bzero(text.data(), text.size());
}

SecretText::SecretText(std::string_view text) : m_size(text.size()), m_data(text.begin(), text.end()), m_isSafe(true) {}

SecretText::~SecretText() {
    if (!m_data.empty()) ::explicit_bzero(m_data.data(), m_data.size());
}

void SecretText::AppendTo(Wiped& to) const {
    to.text.append(reinterpret_cast<const char*>(m_data.data()), m_data.size());
}

bool IsSameSecret(std::string_view one, std::string_view other) {
    if (one.size() != other.size()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < one.size(); ++i) diff |= static_cast<unsigned char>(one[i] ^ other[i]);
    return diff == 0;
}

std::string Seal(Wiped& /*text*/) { return {}; }
bool Unseal(std::string /*sealed*/, Wiped& /*text*/) { return false; }

std::string HexOf(std::string_view bytes) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (unsigned char b : bytes) {
        out.push_back(kHex[b >> 4]);
        out.push_back(kHex[b & 0xF]);
    }
    return out;
}

std::optional<std::string> FromHex(std::string_view hex) {
    if (hex.size() % 2 != 0) return std::nullopt;
    auto digit = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
        return -1;
    };
    std::string out;
    out.reserve(hex.size() / 2);
    for (size_t i = 0; i < hex.size(); i += 2) {
        const int hi = digit(hex[i]), lo = digit(hex[i + 1]);
        if (hi < 0 || lo < 0) return std::nullopt;
        out.push_back(static_cast<char>((hi << 4) | lo));
    }
    return out;
}

// ─── file_hash.h ────────────────────────────────────────────────────────────

std::string HashOfFile(const fs::path& file) {
    const std::string data = ReadFile(file);
    if (data.empty() && !fs::exists(file)) return {};
    std::array<unsigned char, 32> digest{};
    for (size_t lane = 0; lane < 4; ++lane) {
        uint64_t h = 14695981039346656037ull ^ (lane * 0x9e3779b97f4a7c15ull);
        for (unsigned char c : data) h = (h ^ c) * 1099511628211ull;
        for (size_t b = 0; b < 8; ++b) digest[lane * 8 + b] = static_cast<unsigned char>((h >> (b * 8)) & 0xFFu);
    }
    return HexOf({reinterpret_cast<const char*>(digest.data()), digest.size()});
}

// ─── file_types.h / shortcut.h ──────────────────────────────────────────────

std::string RegisterMenu(const fs::path&, const std::wstring&) { return "Not implemented on Linux yet"; }
std::string UnregisterMenu(const std::wstring&) { return {}; }
std::string RegisterWorkspaces(const fs::path&, const std::wstring&) { return "Not implemented on Linux yet"; }
std::string UnregisterWorkspaces(const std::wstring&) { return {}; }
bool OpensWorkspaces(const std::wstring&) { return false; }
std::string AddToPath(const fs::path&, const std::wstring&) { return "Not implemented on Linux yet"; }
std::string RemoveFromPath(const fs::path&, const std::wstring&) { return {}; }
std::string Register(const Registration&) { return "Not implemented on Linux yet"; }
std::string Unregister(const Registration&) { return {}; }
bool IsRegistered(const Registration&) { return false; }

void NameProgramForWindows() {}
fs::path StartMenuOfUser() { return {}; }
std::string KeepShortcut(const fs::path&, const fs::path&) { return {}; }

// ─── ico.h / read_picture.h ─────────────────────────────────────────────────

bool IsIco(const fs::path& file) {
    std::string ext = PathText(file.extension());
    std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext == ".ico";
}

Pixels ReadIco(const fs::path&) { return {}; }

bool IsTransparent(const std::vector<unsigned char>& rgba) {
    for (size_t i = 3; i < rgba.size(); i += 4)
        if (rgba[i] < 255) return true;
    return false;
}

PictureRead ReadPicture(const std::vector<unsigned char>& file, int /*moment*/) {
    PictureRead out;
    if (file.empty()) {
        out.problem = "Empty image";
        return out;
    }
    int w = 0, h = 0, ch = 0;
    unsigned char* data = stbi_load_from_memory(file.data(), static_cast<int>(file.size()), &w, &h, &ch, 4);
    if (!data) {
        out.problem = "Could not decode image";
        return out;
    }
    out.width = w;
    out.height = h;
    out.pixels.width = w;
    out.pixels.height = h;
    out.pixels.rgba.assign(data, data + static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    out.isTransparent = IsTransparent(out.pixels.rgba);
    stbi_image_free(data);
    return out;
}

struct PictureReel::State {
    std::vector<unsigned char> rgba;
    int width = 0;
    int height = 0;
};

PictureReel::PictureReel(const std::vector<unsigned char>& file) : m_state(std::make_unique<State>()) {
    const PictureRead read = ReadPicture(file, 0);
    m_state->rgba = read.pixels.rgba;
    m_state->width = read.width;
    m_state->height = read.height;
}

PictureReel::~PictureReel() = default;
bool PictureReel::Next() { return false; }
const std::vector<unsigned char>& PictureReel::Rgba() const { return m_state->rgba; }
int PictureReel::Width() const { return m_state->width; }
int PictureReel::Height() const { return m_state->height; }
int PictureReel::Moment() const { return 0; }
int PictureReel::Count() const { return m_state->rgba.empty() ? 0 : 1; }
int PictureReel::Milliseconds() const { return 100; }

namespace {
void WritePngToVector(void* context, void* data, int size) {
    auto* out = static_cast<std::vector<unsigned char>*>(context);
    const auto* bytes = static_cast<const unsigned char*>(data);
    out->insert(out->end(), bytes, bytes + size);
}
} // namespace

std::vector<unsigned char> PngOf(const Pixels& pixels) {
    std::vector<unsigned char> out;
    if (pixels.width <= 0 || pixels.height <= 0 || pixels.rgba.empty()) return out;
    stbi_write_png_to_func(WritePngToVector, &out, pixels.width, pixels.height, 4, pixels.rgba.data(), pixels.width * 4);
    return out;
}

// ─── move_files.h ───────────────────────────────────────────────────────────

std::string MoveOnDisk(const fs::path& from, const fs::path& to, bool* isOtherDisk) {
    std::error_code ec;
    if (fs::exists(to, ec)) return "Destination already exists";
    fs::rename(from, to, ec);
    if (ec == std::errc::cross_device_link && isOtherDisk) *isOtherDisk = true;
    return ec ? ec.message() : std::string{};
}

std::string CopyOnDisk(const fs::path& from, const fs::path& to, CopyWork& work) {
    std::error_code ec;
    if (work.isStopped) return "Canceled";
    const fs::file_status st = fs::symlink_status(from, ec);
    if (ec) return ec.message();
    if (st.type() == fs::file_type::symlink) {
        ++work.links;
        return {};
    }
    if (st.type() == fs::file_type::directory) {
        fs::create_directories(to, ec);
        if (ec) return ec.message();
        for (const auto& entry : fs::directory_iterator(from, ec)) {
            if (const std::string err = CopyOnDisk(entry.path(), to / entry.path().filename(), work); !err.empty()) return err;
        }
        return ec ? ec.message() : std::string{};
    }
    fs::copy_file(from, to, fs::copy_options::none, ec);
    if (!ec) {
        ++work.files;
        work.bytes += fs::file_size(from, ec);
    }
    return ec ? ec.message() : std::string{};
}

bool DeleteOnDisk(const fs::path& path) {
    std::error_code ec;
    const fs::file_status st = fs::symlink_status(path, ec);
    if (ec || st.type() == fs::file_type::not_found) return true;
    if (st.type() == fs::file_type::symlink) return fs::remove(path, ec);
    if (st.type() == fs::file_type::directory) {
        for (const auto& entry : fs::directory_iterator(path, ec)) {
            if (!DeleteOnDisk(entry.path())) return false;
        }
        return fs::remove(path, ec);
    }
    return fs::remove(path, ec);
}

fs::path FreeName(const fs::path& file) {
    std::error_code ec;
    if (!fs::exists(file, ec)) return file;
    const fs::path parent = file.parent_path();
    const std::string stem = PathText(file.stem());
    const std::string ext = PathText(file.extension());
    for (int i = 1; i < 10000; ++i) {
        const fs::path candidate = parent / PathFrom(i == 1 ? stem + " copy" + ext : std::format("{} copy {}{}", stem, i, ext));
        if (!fs::exists(candidate, ec)) return candidate;
    }
    return file;
}

bool IsWithin(const fs::path& path, const fs::path& folder) {
    std::error_code ec;
    const fs::path a = fs::weakly_canonical(path, ec);
    const fs::path b = fs::weakly_canonical(folder, ec);
    if (ec) return false;
    auto [bi, ai] = std::mismatch(b.begin(), b.end(), a.begin(), a.end());
    return bi == b.end();
}

// ─── processors.h / agent_ceiling.h / guard.h ──────────────────────────────

std::vector<Core> CoresOfComputer() {
    std::vector<Core> cores;
    const unsigned int count = std::min(64u, std::max(1u, std::thread::hardware_concurrency()));
    for (unsigned int i = 0; i < count; ++i) cores.push_back({1ull << i, 0});
    return cores;
}

void AgentCeiling::Open(const std::string&, const AgentLimits& limits) { m_limits = limits; }
void AgentCeiling::Update(const AgentLimits& limits) { m_limits = limits; }
void AgentCeiling::Hold(void*) {}
void AgentCeiling::Slow(bool isSlow, bool) { m_isSlow = isSlow; }
void AgentCeiling::Measure() {}
void AgentCeiling::Look(unsigned long) {}
void AgentCeiling::Fence() {}
void AgentCeiling::Cap() {}
uint64_t AgentCeiling::Processors() { return 0; }
void AgentCeiling::PutProcessors() {}
void AgentCeiling::FollowPerson(const std::stop_token&) {}

AgentCeiling& GetAgentCeiling() {
    static AgentCeiling instance;
    return instance;
}

struct Guard::State {};
Guard::Guard() : m_state(std::make_unique<State>()) {}
Guard::~Guard() = default;
void Guard::Open(const std::string&, const GuardLimits&, std::unique_ptr<GuardSenses>, std::function<void(std::string_view)>) {}
void Guard::Update(const GuardLimits&) {}
void Guard::Close() {}
std::vector<GuardNotice> Guard::TakeNew() { return {}; }
std::vector<GuardNotice> Guard::Unread() const { return {}; }
void Guard::CloseNotices() {}
std::string Guard::TakeWord(unsigned long, const std::string&) { return {}; }
Guard& GetGuard() {
    static Guard instance;
    return instance;
}

std::unique_ptr<GuardSenses> SensesOfComputer() { return {}; }
std::unique_ptr<GuardSenses> SensesFromFile(const fs::path&) { return {}; }
std::string EndProgramOf(void*, const GuardProgram&) { return "Not implemented on Linux yet"; }

// ─── web.h / web_send.h ─────────────────────────────────────────────────────

WebAnswer ReadWeb(const std::string&, size_t) { return {0, {}, false}; }

bool IsOwnComputer(const std::string& address) {
    return address.starts_with("http://127.0.0.1") || address.starts_with("http://localhost") ||
           address.starts_with("http://[::1]") || address.starts_with("https://127.0.0.1") ||
           address.starts_with("https://localhost") || address.starts_with("https://[::1]");
}

bool IsUnder(const std::string& address, const std::vector<std::string>& allowed) {
    for (const auto& base : allowed) {
        if (address == base || (address.starts_with(base) && (base.ends_with('/') || address[base.size()] == '/' || address[base.size()] == '?'))) {
            return true;
        }
    }
    return false;
}

WebReply SendWeb(const WebRequest&, const WebKeys&, size_t) {
    WebReply reply;
    reply.problem = "HTTP client not linked on Linux yet (libcurl pending)";
    return reply;
}

WebReply StreamWeb(const WebRequest&, const WebKeys&, const WebSink&) {
    WebReply reply;
    reply.problem = "HTTP client not linked on Linux yet (libcurl pending)";
    return reply;
}

// ─── windows_log.h / recorder.h / reports.h / look_back.h ──────────────────

std::vector<WindowsEvent> ReadWindowsLog(const std::string&) { return {}; }

std::vector<WindowsEvent> ParseWindowsLog(std::string_view text, const std::string& from) {
    std::vector<WindowsEvent> out;
    std::istringstream in{std::string(text)};
    std::string line;
    while (std::getline(in, line)) {
        WindowsEvent ev;
        std::istringstream ls(line);
        std::string id;
        if (!std::getline(ls, ev.time, '\t')) continue;
        if (!from.empty() && ev.time < from) continue;
        std::getline(ls, ev.source, '\t');
        std::getline(ls, id, '\t');
        std::getline(ls, ev.text);
        ev.id = std::strtoul(id.c_str(), nullptr, 10);
        out.push_back(std::move(ev));
    }
    return out;
}

std::string TimeText() {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    const time_t t = system_clock::to_time_t(now);
    struct tm local{};
    ::localtime_r(&t, &local);
    return std::format("{:04d}-{:02d}-{:02d} {:02d}:{:02d}:{:02d}.{:03d}",
                       local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
                       local.tm_hour, local.tm_min, local.tm_sec, static_cast<int>(ms.count()));
}

std::string TimeBefore(const std::string& time, int seconds) {
    int y = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0, ms = 0;
    if (std::sscanf(time.c_str(), "%4d-%2d-%2d %2d:%2d:%2d.%3d", &y, &mo, &d, &h, &mi, &s, &ms) < 6) return {};
    struct tm t{};
    t.tm_year = y - 1900;
    t.tm_mon = mo - 1;
    t.tm_mday = d;
    t.tm_hour = h;
    t.tm_min = mi;
    t.tm_sec = s - seconds;
    t.tm_isdst = -1;
    const time_t epoch = std::mktime(&t);
    if (epoch < 0) return {};
    struct tm out{};
    ::localtime_r(&epoch, &out);
    return std::format("{:04d}-{:02d}-{:02d} {:02d}:{:02d}:{:02d}.{:03d}",
                       out.tm_year + 1900, out.tm_mon + 1, out.tm_mday,
                       out.tm_hour, out.tm_min, out.tm_sec, ms);
}

struct Recorder::State {};
Recorder::Recorder() = default;
Recorder::~Recorder() = default;
void Recorder::Open(const fs::path&, const std::string&, const Pace&, void*, void*) {}
void Recorder::Write(std::string_view, std::string_view) {}
void Recorder::Close(bool) {}
void Recorder::Run(const std::shared_ptr<State>&) {}
void Recorder::Try(const std::shared_ptr<State>&) {}
fs::path RecorderFolder(const fs::path& reports) { return reports / "recorder"; }
std::vector<std::string> ReadRecorder(const fs::path&) { return {}; }
std::map<unsigned long, std::string> CommandsOpen(const std::vector<std::string>&) { return {}; }

fs::path ReportFolder(const fs::path& reports, unsigned long process, const std::string& time) {
    std::string stamp = time;
    for (char& c : stamp) if (c == ':' || c == ' ') c = '-';
    return reports / "crashes" / std::format("{}_{}", stamp, process);
}
unsigned long ProcessOf(std::string_view name) {
    const size_t us = name.rfind('_');
    if (us == std::string_view::npos) return 0;
    return std::strtoul(std::string(name.substr(us + 1)).c_str(), nullptr, 10);
}
bool IsPlain(const fs::path& path, bool isFolder) {
    std::error_code ec;
    const fs::file_status st = fs::symlink_status(path, ec);
    if (ec) return false;
    return isFolder ? st.type() == fs::file_type::directory : st.type() == fs::file_type::regular;
}
std::vector<fs::path> In(const fs::path& folder) {
    std::vector<fs::path> out;
    if (!IsPlain(folder, true)) return out;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(folder, ec)) out.push_back(entry.path());
    return out;
}
std::vector<CrashSummary> ListReports(const fs::path&) { return {}; }
void KeepNewestReports(const fs::path&) {}
unsigned long ProcessOfRecorder(const fs::path& file) { return ProcessOf(PathText(file.stem())); }
std::vector<std::string> LinesOfWindow(const fs::path&, unsigned long) { return {}; }
std::string TextOfRecorder(const std::vector<std::string>&) { return {}; }
void CopyRecorder(const fs::path&, unsigned long, const std::vector<std::string>&) {}
std::string EndOfLog(const fs::path&) { return {}; }
void CopyLog(const fs::path&, const fs::path&) {}

std::vector<CrashSummary> LookBack(const fs::path&, const std::optional<fs::path>&) { return {}; }

// ─── kept_process.h / piped_program.h ───────────────────────────────────────

struct KeptProcess::State {
    std::string id;
    std::string problem;
    uint64_t lastLine = 0;
    uint64_t lastBefore = 0;
};

KeptProcess::KeptProcess() : m_state(std::make_unique<State>()) {}
KeptProcess::~KeptProcess() = default;
KeptProcess::KeptProcess(KeptProcess&&) noexcept = default;
KeptProcess& KeptProcess::operator=(KeptProcess&&) noexcept = default;
bool KeptProcess::Start(const KeeperPlace&, const fs::path&, const std::vector<std::string>&, const fs::path&, const std::wstring&) {
    m_state->problem = "Keepers (nexthost) are not running on Linux yet";
    return false;
}
bool KeptProcess::Attach(const std::string&, uint64_t) { return false; }
bool KeptProcess::WasAlone(const fs::path&, const std::string&) { return false; }
void KeptProcess::Send(const std::vector<std::string>&) {}
void KeptProcess::SendLine(const std::string&) {}
void KeptProcess::SendAllAndClose(const std::string&) {}
std::vector<std::string> KeptProcess::ReadLines() { return {}; }
bool KeptProcess::IsRunning() const { return false; }
unsigned long KeptProcess::ExitCode() const { return 1; }
unsigned long KeptProcess::Id() const { return 0; }
void KeptProcess::Kill() {}
void KeptProcess::Leave() {}
const std::string& KeptProcess::Keeper() const { return m_state->id; }
uint64_t KeptProcess::LastLine() const { return m_state->lastLine; }
uint64_t KeptProcess::LastBefore() const { return m_state->lastBefore; }
void KeptProcess::Have(uint64_t) {}
bool KeptProcess::IsRefused() const { return false; }
bool KeptProcess::EndRefused(const std::string&) { return false; }
bool KeptProcess::Knows(const std::string&, unsigned long, std::string_view) { return false; }
std::vector<std::string> KeptProcess::HeldKeepers() { return {}; }
bool KeptProcess::IsTaken() const { return false; }
bool KeptProcess::TakesInput() const { return false; }
std::string KeptProcess::Problem() const { return m_state->problem; }
void KeptProcess::Open(std::string, std::string, const KeeperPlace*) {}

std::string KeptTerminal::Start(const KeeperPlace&, const fs::path&, const std::vector<std::string>&, const fs::path&, int, int, const std::wstring&) {
    return "Keepers (nexthost) are not running on Linux yet";
}
bool KeptTerminal::Attach(const std::string&) { return false; }
bool KeptTerminal::Write(std::string_view) { return false; }
std::string KeptTerminal::Read() { return {}; }
bool KeptTerminal::HasAllBefore() const { return true; }
void KeptTerminal::Resize(int, int) {}
KeptTerminal::Size KeptTerminal::SizeBefore() const { return {}; }

struct PipedProgram::State {};
void PipedProgram::Start(Calls calls) {
    if (calls.ended) calls.ended("PipedProgram not wired on Linux yet");
}
void PipedProgram::Write(std::size_t, std::function<std::string()>) {}
std::size_t PipedProgram::Unsent() const { return 0; }
void PipedProgram::CloseInput() {}
void PipedProgram::End() {}
unsigned long PipedProgram::Id() const { return 0; }
void PipedProgram::Run(const std::shared_ptr<State>&, const Calls&) {}

} // namespace next

#endif
