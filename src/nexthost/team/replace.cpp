#include "nexthost/team/replace.h"
#include <windows.h>
#include <restartmanager.h>
#include <shellapi.h>
#include <algorithm>
#include <cstring>
#include <format>

namespace next::team {
#ifdef NEXT_TEAM_STEPS
void AtStep(const char* step); // the test ends the program here
#else
static void AtStep(const char*) {}
#endif

namespace {

struct Closer {
    void operator()(HANDLE handle) const { CloseHandle(handle); }
};
using Handle = std::unique_ptr<void, Closer>;

constexpr DWORD kShareAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
constexpr DWORD kOverReadOnly = 0x40; // FILE_RENAME_IGNORE_READONLY_ATTRIBUTE, which the headers of this compiler do not have
constexpr const char* kChanged = "Somebody put another file there meanwhile";

/// Never goes through a link at the end of the path, and opens a folder as well. Empty when it fails, with the code in GetLastError.
Handle Open(const std::wstring& path, DWORD access, DWORD share, DWORD flags = FILE_FLAG_OPEN_REPARSE_POINT) {
    const HANDLE handle = CreateFileW(path.c_str(), access, share, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | flags, nullptr);
    return Handle(handle == INVALID_HANDLE_VALUE ? nullptr : handle);
}

std::string WithCode(std::string_view what, DWORD code = GetLastError()) { return std::format("{}: Windows answered with code {}", what, code); }

std::string Text(const std::wstring& name) {
    const std::u8string text = std::filesystem::path(name).u8string();
    return std::string(text.begin(), text.end());
}

/// A link to somewhere else, such as a junction. Other reparse points are the file itself, as those of OneDrive.
bool IsLink(const FILE_ATTRIBUTE_TAG_INFO& about) { return (about.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(about.ReparseTag); }

/// What it is now: an empty folder becomes a junction while it is open.
FILE_ATTRIBUTE_TAG_INFO About(HANDLE handle) {
    FILE_ATTRIBUTE_TAG_INFO about{};
    if (!GetFileInformationByHandleEx(handle, FileAttributeTagInfo, &about, sizeof(about))) about = {FILE_ATTRIBUTE_REPARSE_POINT, IO_REPARSE_TAG_SYMLINK};
    return about;
}

/// Begins with \\?\, so the length of a path has no limit. Empty when Windows does not know.
std::wstring TruePath(HANDLE handle) {
    std::wstring path(GetFinalPathNameByHandleW(handle, nullptr, 0, 0), L'\0');
    path.resize(std::min<size_t>(GetFinalPathNameByHandleW(handle, path.data(), static_cast<DWORD>(path.size()), 0), path.size()));
    return path;
}

/// As the shell and the Restart Manager want it.
std::wstring Plain(const std::wstring& path) {
    if (path.starts_with(L"\\\\?\\UNC\\")) return L"\\\\" + path.substr(8);
    return path.starts_with(L"\\\\?\\") ? path.substr(4) : path;
}

/// Takes one name of a file away, also of one that is read-only.
bool DeleteName(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) return true;
    const bool isReadOnly = attributes & FILE_ATTRIBUTE_READONLY;
    if (isReadOnly) SetFileAttributesW(path.c_str(), attributes & ~FILE_ATTRIBUTE_READONLY);
    return DeleteFileW(path.c_str());
}

} // namespace

std::string ToRecycleBin(const std::filesystem::path& file) {
    std::wstring names = Plain(std::filesystem::path(file).make_preferred().wstring());
    const Handle held = Open(file.wstring(), FILE_READ_ATTRIBUTES, kShareAll);
    if (!held) return WithCode("The file for the Recycle Bin cannot be opened");
    names.push_back(L'\0'); // the list of names ends with an empty one
    SHFILEOPSTRUCTW work{};
    work.wFunc = FO_DELETE;
    work.pFrom = names.c_str();
    work.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    if (const int code = SHFileOperationW(&work)) return WithCode("It did not go to the Recycle Bin", static_cast<DWORD>(code));
    std::wstring now = TruePath(held.get());
    CharUpperBuffW(now.data(), static_cast<DWORD>(now.size()));
    return now.contains(L"\\$RECYCLE.BIN\\") ? "" : "There is no Recycle Bin that takes it";
}

struct Place::Handles {
    std::vector<Handle> folders; // the one of the project, and then each on the way
    Handle file;
    std::wstring where; // the last of the folders

    std::wstring Of(const std::wstring& name) const { return where + L'\\' + name; }
};

Place::Place(std::filesystem::path folder, const std::string& path) : m_folder(std::move(folder)), m_handles(std::make_unique<Handles>()) {
    const std::filesystem::path names = std::filesystem::path(std::u8string(path.begin(), path.end())).make_preferred();
    for (const std::filesystem::path& name : names) m_names.push_back(name.wstring());
    m_file = m_folder / names;
}

Place::~Place() = default;

void Place::Let() {
    *m_handles = {};
    m_is = Is::kRefused;
}

bool Place::Refuse(Is is, std::string problem) {
    Let();
    m_is = is;
    m_problem = std::move(problem);
    return false;
}

bool Place::HoldFolders(bool makes) {
    Handles& held = *m_handles;
    // Without FILE_SHARE_DELETE nobody can rename or delete it, and Windows looks at that only when more than the attributes are asked for
    constexpr DWORD kAccess = FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES, kShare = FILE_SHARE_READ | FILE_SHARE_WRITE;
    const auto cannotOpen = [&](const std::string& name) {
        const DWORD code = GetLastError();
        return Refuse(code == ERROR_SHARING_VIOLATION ? Is::kOpen : Is::kRefused, WithCode(std::format("The folder {} cannot be opened", name), code));
    };
    if (held.folders.empty()) { // the folder of the project may be behind a link: the person chose it
        Handle folder = Open(m_folder.wstring(), kAccess, kShare, 0);
        if (!folder) return cannotOpen(Text(m_folder.wstring()));
        held.where = TruePath(folder.get());
        if (held.where.ends_with(L'\\')) held.where.pop_back();
        if (held.where.empty()) return Refuse(Is::kRefused, "Windows does not tell where the folder of the project is");
        held.folders.push_back(std::move(folder));
    }
    for (size_t at = 1; at < held.folders.size(); ++at)
        if (IsLink(About(held.folders[at].get()))) return Refuse(Is::kRefused, std::format("The folder {} is a link to somewhere else", Text(m_names[at - 1])));
    while (held.folders.size() < m_names.size()) {
        const std::wstring& name = m_names[held.folders.size() - 1];
        const std::wstring path = held.Of(name);
        if (makes && !CreateDirectoryW(path.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return Refuse(Is::kRefused, WithCode(std::format("The folder {} cannot be made", Text(name))));
        Handle folder = Open(path, kAccess, kShare);
        if (!folder && !makes && GetLastError() == ERROR_FILE_NOT_FOUND) return true;
        if (!folder) return cannotOpen(Text(name));
        const FILE_ATTRIBUTE_TAG_INFO about = About(folder.get());
        if (IsLink(about)) return Refuse(Is::kRefused, std::format("The folder {} is a link to somewhere else", Text(name)));
        if (!(about.FileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return Refuse(Is::kRefused, std::format("{} is a file, and a folder is needed there", Text(name)));
        held.folders.push_back(std::move(folder));
        held.where = path;
    }
    return true;
}

Place::Is Place::Hold() {
    Let();
    m_problem.clear();
    if (!HoldFolders(false)) return m_is;
    Handles& held = *m_handles;
    if (held.folders.size() < m_names.size()) return m_is = Is::kFree;
    held.file = Open(held.Of(m_names.back()), GENERIC_READ | DELETE, FILE_SHARE_READ | FILE_SHARE_DELETE);
    if (!held.file) {
        const DWORD code = GetLastError();
        if (code == ERROR_FILE_NOT_FOUND) return m_is = Is::kFree;
        Refuse(code == ERROR_SHARING_VIOLATION ? Is::kOpen : Is::kRefused, WithCode("The file there cannot be held", code));
        return m_is;
    }
    const FILE_ATTRIBUTE_TAG_INFO about = About(held.file.get());
    if (IsLink(about)) return Refuse(Is::kRefused, "There is a link to somewhere else"), m_is;
    if (about.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) return Refuse(Is::kRefused, "There is a folder with this name"), m_is;
    // Two that hold one file would both find it unchanged, and the second would take away what the first put. This byte is behind the
    // end of every file, so nobody who reads is stopped.
    OVERLAPPED last{};
    last.Offset = MAXDWORD;
    last.OffsetHigh = MAXLONG;
    if (!LockFileEx(held.file.get(), LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &last) && GetLastError() == ERROR_LOCK_VIOLATION)
        return Refuse(Is::kOpen, "Another window puts a file there now"), m_is;
    return m_is = Is::kFile;
}

bool Place::IsStillThere() const {
    const Handle now = Open(m_handles->Of(m_names.back()), FILE_READ_ATTRIBUTES, kShareAll);
    BY_HANDLE_FILE_INFORMATION there{}, held{};
    if (!now || !GetFileInformationByHandle(now.get(), &there) || !GetFileInformationByHandle(m_handles->file.get(), &held)) return false;
    return there.dwVolumeSerialNumber == held.dwVolumeSerialNumber && there.nFileIndexHigh == held.nFileIndexHigh && there.nFileIndexLow == held.nFileIndexLow;
}

std::string Place::GiveToBin(const ToBin& toBin) const {
    const std::filesystem::path name = m_names.back();
    const std::wstring file = m_handles->Of(name.wstring());
    std::wstring second;
    for (int count = 1;; ++count) { // somebody who takes it out of the bin has it beside the new one
        second = m_handles->Of(name.stem().wstring() + (count == 1 ? L" (mine)" : L" (mine " + std::to_wstring(count) + L")") + name.extension().wstring());
        if (CreateHardLinkW(second.c_str(), file.c_str(), nullptr)) break;
        if (GetLastError() != ERROR_ALREADY_EXISTS && CopyFileW(file.c_str(), second.c_str(), TRUE)) break; // a disk without second names
        const DWORD code = GetLastError();
        if (code != ERROR_ALREADY_EXISTS && code != ERROR_FILE_EXISTS) return WithCode("The file there cannot be kept for the bin", code);
    }
    AtStep("second name");
    std::string problem = toBin(second);
    if (problem.empty() && GetFileAttributesW(second.c_str()) != INVALID_FILE_ATTRIBUTES) problem = "The bin did not take the file";
    if (!problem.empty()) DeleteName(second);
    return problem;
}

std::string Place::Rename(const std::filesystem::path& file, void* finished) {
    const std::wstring place = m_handles->Of(m_names.back());
    const bool replaces = m_is == Is::kFile;
    std::vector<char> buffer(sizeof(FILE_RENAME_INFO) + place.size() * sizeof(wchar_t)); // with the zero at the end
    auto& rename = *reinterpret_cast<FILE_RENAME_INFO*>(buffer.data());
    rename.Flags = FILE_RENAME_FLAG_POSIX_SEMANTICS | (replaces ? FILE_RENAME_FLAG_REPLACE_IF_EXISTS | kOverReadOnly : 0);
    rename.FileNameLength = static_cast<DWORD>(place.size() * sizeof(wchar_t)); // the whole path: with a RootDirectory Windows refuses
    std::memcpy(rename.FileName, place.data(), rename.FileNameLength);
    if (SetFileInformationByHandle(finished, FileRenameInfoEx, &rename, static_cast<DWORD>(buffer.size()))) return "";
    DWORD code = GetLastError();
    if (code == ERROR_INVALID_PARAMETER || code == ERROR_NOT_SUPPORTED || code == ERROR_INVALID_FUNCTION) {
        // A disk that does not know this rename, such as a USB stick: there the old file must not be open, also not here
        m_handles->file.reset();
        if (replaces) SetFileAttributesW(place.c_str(), FILE_ATTRIBUTE_NORMAL);
        if (MoveFileExW(file.c_str(), place.c_str(), replaces ? MOVEFILE_REPLACE_EXISTING : 0)) return "";
        code = GetLastError();
        Let();
    }
    if (code == ERROR_ALREADY_EXISTS || code == ERROR_FILE_EXISTS) return kChanged;
    return WithCode("The new file cannot take its place", code);
}

std::string Place::Put(const std::filesystem::path& file, const ToBin& toBin) {
    if (m_is != Is::kFree && m_is != Is::kFile) return m_problem = "The place is not held";
    const Handle finished = Open(file.wstring(), DELETE | FILE_READ_ATTRIBUTES, kShareAll);
    if (!finished) return m_problem = WithCode("The finished file cannot be opened");
    if (const FILE_ATTRIBUTE_TAG_INFO about = About(finished.get()); IsLink(about) || (about.FileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return m_problem = "The finished file is not a file";
    AtStep("begun");
    if (!HoldFolders(true)) return m_problem;
    AtStep("folders");
    if (m_is == Is::kFile && !IsStillThere()) return m_problem = kChanged;
    if (m_is == Is::kFile && toBin) {
        if (m_problem = GiveToBin(toBin); !m_problem.empty()) return m_problem;
        AtStep("bin");
        if (!IsStillThere()) return m_problem = kChanged; // the bin takes its time
    }
    if (m_problem = Rename(file, finished.get()); !m_problem.empty()) return m_problem;
    AtStep("renamed");
    Let();
    return "";
}

std::string Place::Delete() {
    // By the handle: the name is free at once, also while others read the file
    FILE_DISPOSITION_INFO_EX gone{};
    gone.Flags = FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS | FILE_DISPOSITION_FLAG_IGNORE_READONLY_ATTRIBUTE;
    if (SetFileInformationByHandle(m_handles->file.get(), FileDispositionInfoEx, &gone, sizeof(gone))) return "";
    DWORD code = GetLastError();
    if (code == ERROR_INVALID_PARAMETER || code == ERROR_NOT_SUPPORTED || code == ERROR_INVALID_FUNCTION) { // such as a USB stick
        if (DeleteName(m_handles->Of(m_names.back()))) return "";
        code = GetLastError();
    }
    return WithCode("The file there cannot be deleted", code);
}

std::string Place::Remove(const ToBin& toBin) {
    if (m_is != Is::kFile) return m_problem = "The place is not held";
    if (!HoldFolders(false)) return m_problem;
    if (!IsStillThere()) return m_problem = kChanged;
    if (m_problem = GiveToBin(toBin); !m_problem.empty()) return m_problem;
    AtStep("bin");
    if (!IsStillThere()) return m_problem = kChanged; // saved while the bin worked
    if (m_problem = Delete(); !m_problem.empty()) return m_problem;
    AtStep("deleted");
    Let();
    return "";
}

std::string Place::Programs() const {
    DWORD session = 0;
    wchar_t key[CCH_RM_SESSION_KEY + 1]{};
    if (RmStartSession(&session, 0, key)) return "";
    const std::wstring file = std::filesystem::absolute(m_file).wstring();
    const wchar_t* files[] = {file.c_str()};
    std::vector<RM_PROCESS_INFO> programs(16);
    UINT needed = 0, count = static_cast<UINT>(programs.size());
    DWORD reasons = 0;
    DWORD code = RmRegisterResources(session, 1, files, 0, nullptr, 0, nullptr);
    if (!code) code = RmGetList(session, &needed, &count, programs.data(), &reasons);
    RmEndSession(session);
    if (code && code != ERROR_MORE_DATA) return ""; // with more than 16 programs the first ones are enough
    std::vector<std::string> names;
    for (UINT at = 0; at < count; ++at) {
        std::wstring name = programs[at].strAppName;
        const Handle program(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, programs[at].Process.dwProcessId));
        std::wstring path(32768, L'\0');
        DWORD size = static_cast<DWORD>(path.size());
        if (program && QueryFullProcessImageNameW(program.get(), 0, path.data(), &size)) name = std::filesystem::path(path.substr(0, size)).filename().wstring();
        if (std::string text = Text(name); std::ranges::find(names, text) == names.end()) names.push_back(std::move(text));
    }
    std::string all;
    for (const std::string& name : names) all += (all.empty() ? "" : ", ") + name;
    return all;
}

} // namespace next::team
