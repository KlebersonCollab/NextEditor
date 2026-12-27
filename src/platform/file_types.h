#pragma once
#include <filesystem>
#include <string>

namespace next {

/// Where Windows keeps what each kind of file opens with, for the current user only.
inline constexpr const wchar_t* kUserClasses = L"Software\\Classes";

/// Makes a double click on a .uzproject open this program. Needs no administrator. Returns what went wrong, or nothing.
std::string RegisterProjectFiles(const std::filesystem::path& icon, const std::wstring& classes = kUserClasses);
/// Takes back what RegisterProjectFiles did.
std::string UnregisterProjectFiles(const std::wstring& classes = kUserClasses);
/// If a double click opens this program, and not a copy of it in another folder.
bool OpensProjectFiles(const std::wstring& classes = kUserClasses);

} // namespace next
