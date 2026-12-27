#include "platform/file_types.h"
#include "platform/process.h"
#include <system_error>
#include <windows.h>

#include <shlobj.h>

namespace next {
namespace {

constexpr const wchar_t* kExtension = L"\\.uzproject";
constexpr const wchar_t* kKind = L"UzEngine.Project";

std::wstring OpenCommand() { return L"\"" + OwnProgram().wstring() + L"\" \"%1\""; }

LSTATUS SetDefault(const std::wstring& key, const std::wstring& value) {
    return RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), nullptr, REG_SZ, value.c_str(), static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
}

std::wstring Default(const std::wstring& key) {
    wchar_t value[1024] = {};
    DWORD size = sizeof value;
    return RegGetValueW(HKEY_CURRENT_USER, key.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, value, &size) == ERROR_SUCCESS ? value : L"";
}

std::string Finish(LSTATUS result) {
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr); // the Explorer draws the icons again
    return result == ERROR_SUCCESS ? "" : std::system_category().message(static_cast<int>(result));
}

} // namespace

std::string RegisterProjectFiles(const std::filesystem::path& icon, const std::wstring& classes) {
    const std::wstring kind = classes + L"\\" + kKind;
    const std::pair<std::wstring, std::wstring> values[] = {
        {kind, L"UzEngine project"}, {kind + L"\\DefaultIcon", icon.wstring()}, {kind + L"\\shell\\open\\command", OpenCommand()}, {classes + kExtension, kKind}};
    LSTATUS result = ERROR_SUCCESS;
    for (const auto& [key, value] : values)
        if (result == ERROR_SUCCESS) result = SetDefault(key, value);
    return Finish(result);
}

std::string UnregisterProjectFiles(const std::wstring& classes) {
    LSTATUS result = RegDeleteTreeW(HKEY_CURRENT_USER, (classes + L"\\" + kKind).c_str());
    // Another program may have taken the extension since then.
    if (Default(classes + kExtension) == kKind) result = RegDeleteTreeW(HKEY_CURRENT_USER, (classes + kExtension).c_str());
    return Finish(result == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : result);
}

bool OpensProjectFiles(const std::wstring& classes) { return Default(classes + kExtension) == kKind && Default(classes + L"\\" + kKind + L"\\shell\\open\\command") == OpenCommand(); }

} // namespace next
