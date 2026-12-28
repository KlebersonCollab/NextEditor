#include "platform/shortcut.h"
#include "platform/process.h"
#include <iterator>
#include <memory>
#include <system_error>
#include <windows.h>

#include <objbase.h>
#include <propsys.h>
#include <shlobj.h>
#include <shobjidl.h>

namespace next {
namespace {

namespace fs = std::filesystem;

constexpr const wchar_t* kName = L"NextEditor";
constexpr const wchar_t* kFile = L"NextEditor.lnk";
constexpr int kLongestPath = 32768;
/// System.AppUserModel.ID, as Windows documents it.
constexpr PROPERTYKEY kProgramName{{0x9F4C2855, 0x9F79, 0x4B39, {0xA8, 0xD0, 0xE1, 0xD4, 0x2D, 0xE1, 0xD5, 0xF3}}, 5};

struct Releaser {
    void operator()(IUnknown* object) const { object->Release(); }
};
template <typename T>
using Owned = std::unique_ptr<T, Releaser>;

/// Another side of the same object, null when it has none.
template <typename T>
Owned<T> As(IUnknown& object) {
    T* side = nullptr;
    return Owned<T>(SUCCEEDED(object.QueryInterface(IID_PPV_ARGS(&side))) ? side : nullptr);
}

bool IsSame(const fs::path& one, const fs::path& other) { return _wcsicmp(one.c_str(), other.c_str()) == 0; }

bool HasName(IPropertyStore& properties) {
    PROPVARIANT value{};
    const bool isSame = SUCCEEDED(properties.GetValue(kProgramName, &value)) && value.vt == VT_LPWSTR && std::wstring_view(value.pwszVal) == kName;
    PropVariantClear(&value);
    return isSame;
}

HRESULT WriteName(IPropertyStore& properties) {
    std::wstring name = kName;
    PROPVARIANT value{};
    value.vt = VT_LPWSTR;
    value.pwszVal = name.data(); // Windows copies it
    const HRESULT result = properties.SetValue(kProgramName, value);
    return SUCCEEDED(result) ? properties.Commit() : result;
}

/// The icon is the one in the program.
bool IsRight(IShellLinkW& link, IPropertyStore& properties, const fs::path& program, const fs::path& folder) {
    std::wstring path(kLongestPath, L'\0'), start = path, icon = path;
    int number = 0;
    return SUCCEEDED(link.GetPath(path.data(), kLongestPath, nullptr, SLGP_RAWPATH)) && IsSame(path.c_str(), program) && SUCCEEDED(link.GetWorkingDirectory(start.data(), kLongestPath)) &&
           IsSame(start.c_str(), folder) && SUCCEEDED(link.GetIconLocation(icon.data(), kLongestPath, &number)) && IsSame(icon.c_str(), program) && number == 0 && HasName(properties);
}

HRESULT Keep(const fs::path& file, const fs::path& program, const fs::path& folder) {
    IShellLinkW* created = nullptr;
    HRESULT result = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&created));
    if (FAILED(result)) return result;
    const Owned<IShellLinkW> link(created);
    const Owned<IPersistFile> disk = As<IPersistFile>(*link);
    const Owned<IPropertyStore> properties = As<IPropertyStore>(*link);
    if (!disk || !properties) return E_NOINTERFACE;
    // What the person added to the one that is there, such as arguments or keys, stays. With STGM_READ Windows refuses to change it.
    if (SUCCEEDED(disk->Load(file.c_str(), STGM_READWRITE)) && IsRight(*link, *properties, program, folder)) return S_OK;
    result = link->SetPath(program.c_str());
    if (SUCCEEDED(result)) result = link->SetWorkingDirectory(folder.c_str());
    if (SUCCEEDED(result)) result = link->SetIconLocation(program.c_str(), 0);
    if (SUCCEEDED(result)) result = WriteName(*properties);
    if (SUCCEEDED(result)) result = disk->Save(file.c_str(), TRUE);
    return result;
}

} // namespace

void NameProgramForWindows() { SetCurrentProcessExplicitAppUserModelID(kName); }

fs::path StartMenuOfUser() {
    wchar_t* path = nullptr;
    const HRESULT result = SHGetKnownFolderPath(FOLDERID_Programs, 0, nullptr, &path);
    const fs::path menu = SUCCEEDED(result) ? fs::path(path) : fs::path();
    CoTaskMemFree(path);
    return menu;
}

std::string KeepShortcut(const fs::path& menu, const fs::path& folder) {
    std::error_code problem;
    fs::create_directories(menu, problem);
    if (problem) return problem.message();
    HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(result)) {
        result = Keep((menu / kFile).make_preferred(), OwnProgram(), fs::path(folder).make_preferred());
        CoUninitialize();
    }
    return SUCCEEDED(result) ? "" : std::system_category().message(result);
}

} // namespace next
