#include "nexthost/services/own_runs.h"
#include "nexthost/services/own_keeper.h"
#include "nexthost/services/project_files.h"
#include "platform/files.h"
#include "platform/move_files.h"
#include "platform/process.h"
#include "platform/secrets.h"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <format>
#include <stdexcept>
#include <thread>
#include <utility>
#include <windows.h>

namespace next::services::own {
namespace {

namespace fs = std::filesystem;

constexpr const char *kEntry = "own-script.json", *kRuns = "own", *kStarted = "started", *kSaved = "saved.json", *kWordsFile = "words.txt";
constexpr size_t kLargestPicture = 16 << 20, kLongestWords = 500, kMostFiles = 50;
constexpr uintmax_t kMostBytes = 1ull << 30;
/// A keeper that another host started shows itself within this.
constexpr std::chrono::seconds kComesUp{10};

/// "j12-1" as 12 and 1. Nothing for another name.
std::optional<std::pair<long long, int>> PartsOf(std::string_view name) {
    std::pair<long long, int> parts;
    const char* const end = name.data() + name.size();
    if (!name.starts_with('j')) return {};
    const auto job = std::from_chars(name.data() + 1, end, parts.first);
    if (job.ec != std::errc() || job.ptr == end || *job.ptr != '-') return {};
    const auto run = std::from_chars(job.ptr + 1, end, parts.second);
    return run.ec == std::errc() && run.ptr == end ? std::optional(parts) : std::nullopt;
}

/// What it said last, for a person to read.
std::string LastWords(const Json& ended) {
    std::string words = HideSecrets(ended.value("words", ""));
    while (!words.empty() && std::isspace(static_cast<unsigned char>(words.back()))) words.pop_back();
    if (words.empty()) return {};
    size_t from = words.size() > kLongestWords ? words.size() - kLongestWords : 0;
    while (from < words.size() && (static_cast<unsigned char>(words[from]) & 0xC0) == 0x80) ++from;
    return ". The last that it said: " + words.substr(from);
}

Outcome No(std::string reason) { return {.answer = Answer::Refused, .reason = std::move(reason)}; }

/// The files of these kinds in the folder of the script. A link is not followed, because it can show any file of the computer.
std::vector<fs::path> MadeIn(const fs::path& out, const std::vector<std::string>& gives) {
    std::vector<fs::path> files;
    uintmax_t bytes = 0;
    std::error_code problem;
    for (auto each = fs::recursive_directory_iterator(out, problem); !problem && each != fs::recursive_directory_iterator(); each.increment(problem)) {
        const DWORD kind = GetFileAttributesW(each->path().c_str());
        if (kind == INVALID_FILE_ATTRIBUTES || kind & FILE_ATTRIBUTE_REPARSE_POINT) {
            each.disable_recursion_pending();
            continue;
        }
        std::string end = PathText(each->path().extension());
        std::ranges::transform(end, end.begin(), [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
        if (kind & FILE_ATTRIBUTE_DIRECTORY || !std::ranges::contains(gives, end)) continue;
        bytes += fs::file_size(each->path(), problem);
        files.push_back(each->path());
    }
    if (problem) throw std::runtime_error("The folder of its files could not be read: " + problem.message());
    if (files.size() > kMostFiles) throw std::runtime_error(std::format("It made {} files, and at most {} are taken", files.size(), kMostFiles));
    if (bytes > kMostBytes) throw std::runtime_error("It made more than 1 GB");
    std::ranges::sort(files);
    return files;
}

} // namespace

bool Runs::Earlier::operator()(const std::string& one, const std::string& other) const { return PartsOf(one) < PartsOf(other); }

Runs::~Runs() {
    for (auto& [name, run] : m_runs) {
        if (run.copy) run.copy->isStopped = true;
        if (run.keeper) CloseHandle(run.keeper);
    }
}

std::string Runs::Open(const fs::path& store) {
    m_store = store;
    std::error_code problem;
    for (const auto& each : fs::directory_iterator(store / kRuns, problem))
        if (const std::string name = PathText(each.path().filename()); PartsOf(name)) m_runs.try_emplace(name);
    if (!fs::exists(store / kEntry, problem)) return {};
    try {
        m_entry = EntryFrom(Json::parse(next::ReadFile(store / kEntry)));
    } catch (const std::exception& wrong) {
        return std::format("The 3D script of the person is off, because {} cannot be read: {}", kEntry, wrong.what());
    }
    return {};
}

void Runs::Set(std::optional<Entry> entry) {
    std::error_code problem;
    if (!entry) fs::remove(m_store / kEntry, problem);
    const std::string wrong = entry ? WriteWhole(m_store / kEntry, ToJson(*entry).dump(1, ' ', false, Json::error_handler_t::replace)) : problem ? problem.message() : "";
    if (!wrong.empty()) throw std::runtime_error("It could not be written: " + wrong);
    m_entry = std::move(entry);
}

std::string Runs::WhyNot(const Work& work) const {
    if (!m_entry) return "Our 3D is not set up";
    if (std::ranges::any_of(work.from, [](const Work::Picture& picture) { return picture.bytes.size() > kLargestPicture; })) return "Our 3D takes pictures of at most 16 MB";
    return own::WhyNot(*m_entry, work.from.size());
}

Outcome Runs::Begin(const Job& job) {
    try {
        // Read again and not kept from before, because the host may be another one since.
        Work work;
        for (const std::string& from : job.from) work.from.push_back(ReadPicture(job.project, from));
        if (const std::string why = WhyNot(work); !why.empty()) return No(why);
        CheckThere(*m_entry);
        const std::string name = std::format("{}-{}", job.id, job.made + 1);
        const fs::path folder = Folder(name);
        if (!DeleteOnDisk(folder)) throw std::runtime_error("The folder of an earlier run is in use");
        fs::create_directories(folder / kOutFolder);
        const auto write = [&](const fs::path& file, const std::string& bytes) {
            if (const std::string wrong = WriteWhole(file, bytes); !wrong.empty()) throw std::runtime_error("What it starts from could not be written: " + wrong);
            return file;
        };
        Given given{.out = folder / kOutFolder};
        constexpr const char* kSides[] = {"front", "left", "back", "right"};
        for (size_t i = 0; i < work.from.size(); ++i) given.pictures.push_back(write(folder / (kSides[i] + std::string(work.from[i].type == "image/jpeg" ? ".jpg" : "." + work.from[i].type.substr(6))), work.from[i].bytes));
        if (work.from.empty()) given.words = write(folder / kWordsFile, job.work->prompt);
        // Another one for each job, so that the same pictures asked for again give another model.
        given.number = static_cast<int>(m_entry->from + (PartsOf(name)->first + job.made) % (static_cast<long long>(m_entry->to) - m_entry->from + 1));
        write(folder / kRun, Json{{"program", PathText(m_entry->program)}, {"folder", PathText(m_entry->folder)}, {"arguments", ArgumentsOf(*m_entry, given)}, {"gives", m_entry->gives}, {"minutes", m_entry->minutes}}.dump(1, ' ', false, Json::error_handler_t::replace));
        m_runs.insert_or_assign(name, Run{});
        return {.answer = Answer::Working, .handle = name, .progress = "Waits for the card"};
    } catch (const std::exception& wrong) {
        return No(wrong.what());
    }
}

bool Runs::HasEnded(const std::string& name) const {
    std::error_code problem;
    return fs::exists(Folder(name) / kEnded, problem);
}

bool Runs::IsRunning(const std::string& name, const Run& run) const {
    if (run.keeper ? WaitForSingleObject(run.keeper, 0) == WAIT_TIMEOUT : IsKept(Folder(name))) return true;
    std::error_code problem;
    const auto started = fs::last_write_time(Folder(name) / kStarted, problem);
    return !run.keeper && !problem && !HasEnded(name) && fs::file_time_type::clock::now() - started < kComesUp;
}

Outcome Runs::Start(const std::string& name, Run& run) {
    run.keeper = OpenApart(OwnProgram(), {"--run", PathText(Folder(name))}, OwnProgram().parent_path());
    if (!run.keeper) return No("What keeps it did not start");
    // Only now: a host that ends before this line starts another keeper, and of two only one gets the folder.
    WriteWhole(Folder(name) / kStarted, "");
    return {.answer = Answer::Working, .progress = "On the card"};
}

Outcome Runs::Look(const Job& job) {
    const auto found = m_runs.find(job.handle);
    if (found == m_runs.end()) return No("The folder of this run is gone");
    const auto& [name, run] = *found;
    std::error_code problem;
    if (found->second.copy) return TakeEnded(job, found->second);
    const auto started = fs::last_write_time(Folder(name) / kStarted, problem);
    const bool isStarted = !problem;
    if (IsRunning(name, run)) {
        const auto spent = isStarted ? std::chrono::duration_cast<std::chrono::minutes>(fs::file_time_type::clock::now() - started).count() : 0;
        const Json about = Json::parse(next::ReadFile(Folder(name) / kRun), nullptr, false);
        return {.answer = Answer::Working, .progress = std::format("On the card for {} of at most {} minutes", spent, about.is_object() ? about.value("minutes", 0.0) : 0.0)};
    }
    if (HasEnded(name)) return TakeEnded(job, found->second);
    if (isStarted) return No("It was cut off, such as by the end of Windows, and is not begun again by itself");
    const auto before = std::ranges::count_if(m_runs, [&](const auto& other) { return other.first != name && (IsRunning(other.first, other.second) || (Earlier()(other.first, name) && !other.second.isStopped && !HasEnded(other.first))); });
    if (before) return {.answer = Answer::Working, .progress = std::format("Waits for the card, {} before it", before)};
    return Start(name, found->second);
}

Outcome Runs::TakeEnded(const Job& job, Run& run) {
    const fs::path folder = Folder(job.handle);
    const Json ended = Json::parse(next::ReadFile(folder / kEnded), nullptr, false), about = Json::parse(next::ReadFile(folder / kRun), nullptr, false);
    if (!ended.is_object() || !about.is_object()) return No("How it ended cannot be read");
    if (ended.contains("problem")) return No(ended.value("problem", ""));
    if (ended.value("isByTime", false)) return No(std::format("It was ended after {} minutes, with all that it had started{}", about.value("minutes", 0.0), LastWords(ended)));
    if (const long long code = ended.value("code", 1LL)) return No(std::format("It ended with code {}{}", code, LastWords(ended)));
    if (!run.copy) {
        run.copy = std::make_shared<Copy>();
        std::thread([copy = run.copy, folder, gives = about.value("gives", std::vector<std::string>()), project = job.project, to = job.to, number = job.made + 1, mark = job.handle] {
            try {
                // What a host before this one brought already is not brought again.
                Json saved = Json::parse(next::ReadFile(folder / kSaved), nullptr, false);
                if (!saved.is_object()) saved = Json::object();
                for (const fs::path& file : MadeIn(folder / kOutFolder, gives)) {
                    const std::string from = PathText(file.lexically_relative(folder));
                    if (!saved.contains(from)) {
                        saved[from] = TakeMade(project, to, number, file, mark, copy->isStopped);
                        WriteWhole(folder / kSaved, saved.dump());
                    }
                    copy->files.push_back(saved[from]);
                }
            } catch (const std::exception& wrong) {
                copy->problem = wrong.what();
            }
            copy->isDone = true;
        }).detach();
    }
    if (!run.copy->isDone) return {.answer = Answer::Working, .progress = "Its files are on their way to the project"};
    Outcome outcome{.answer = Answer::Done};
    for (const std::string& file : run.copy->files) outcome.results.push_back({.file = file});
    if (!run.copy->problem.empty()) outcome.answer = Answer::Refused, outcome.reason = run.copy->problem;
    else if (outcome.results.empty()) {
        std::string ends;
        for (const std::string& end : about.value("gives", std::vector<std::string>())) ends += (ends.empty() ? "" : " or ") + end;
        outcome.answer = Answer::Refused, outcome.reason = std::format("It ended well, but there is no {} in the folder {{out}}{}", ends, LastWords(ended));
    }
    return outcome;
}

void Runs::Tidy(const std::vector<std::unique_ptr<Job>>& jobs) {
    std::erase_if(m_runs, [&](auto& each) {
        auto& [name, run] = each;
        if (std::ranges::any_of(jobs, [&](const auto& job) { return job->state == Job::State::Working && job->service == kService && job->step == Job::Step::Look && job->handle == name; })) return false;
        run.isStopped = true;
        if (run.copy && !run.copy->isDone) return run.copy->isStopped = true, false;
        std::error_code problem;
        if (IsRunning(name, run)) {
            if (!fs::exists(Folder(name) / kStop, problem)) WriteWhole(Folder(name) / kStop, "");
            return false;
        }
        if (!DeleteOnDisk(Folder(name))) return false;
        if (run.keeper) CloseHandle(run.keeper);
        return true;
    });
}

} // namespace next::services::own
