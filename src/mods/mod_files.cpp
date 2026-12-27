#include "mods/mod_files.h"
#include "platform/files.h"
#include "plugins/plugin_files.h"
#include <algorithm>

namespace next {

namespace fs = std::filesystem;

std::vector<ModFile> ReadMods(const fs::path& folder) {
    std::vector<ModFile> mods;
    std::error_code problem;
    for (const auto& entry : fs::directory_iterator(folder, problem)) {
        const fs::path& path = entry.path();
        const std::string name = PathText(path.stem());
        const bool isFolder = entry.is_directory(problem);
        if (name.starts_with('_') || name.starts_with('.') || (!isFolder && path.extension() != ".py")) continue;
        const fs::path code = isFolder ? path / "__init__.py" : path;
        if (fs::is_regular_file(code, problem)) mods.push_back({name, path, code, VersionOfCode(path)});
    }
    std::ranges::sort(mods, {}, &ModFile::name);
    return mods;
}

std::string WriteNewMod(const fs::path& folder, const fs::path& example, fs::path& file) {
    const std::string code = ReadFile(example);
    if (code.empty()) return PathText(example) + " did not come with the editor";
    std::error_code problem;
    file = folder / "new_mod.py";
    for (int number = 2; fs::exists(file, problem); ++number) file = folder / ("new_mod_" + std::to_string(number) + ".py");
    return WriteWhole(file, code);
}

} // namespace next
