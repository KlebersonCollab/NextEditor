#include "nexthost/sign_in.h"
#include "platform/process.h"
#include <system_error>
#include <windows.h>

namespace next {
namespace {

constexpr const wchar_t* kName = L"NextEditor";

std::wstring ValueOf(const std::wstring& place) {
    std::wstring value(32767, L'\0');
    DWORD size = static_cast<DWORD>(value.size() * sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, place.c_str(), kName, RRF_RT_REG_SZ, nullptr, value.data(), &size) != ERROR_SUCCESS) return {};
    return value.c_str(); // up to its zero
}

} // namespace

std::string StartWithWindows(bool starts, const std::filesystem::path& program, const std::vector<std::string>& arguments, const std::wstring& place) {
    const std::wstring wanted = starts ? CommandLineOf(program, arguments) : L"";
    if (ValueOf(place) == wanted) return "";
    const LSTATUS status = starts ? RegSetKeyValueW(HKEY_CURRENT_USER, place.c_str(), kName, REG_SZ, wanted.c_str(), static_cast<DWORD>((wanted.size() + 1) * sizeof(wchar_t)))
                                  : RegDeleteKeyValueW(HKEY_CURRENT_USER, place.c_str(), kName);
    return status == ERROR_SUCCESS ? "" : std::system_category().message(status);
}

} // namespace next
