#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace next {

/// A mod in a folder of mods: a file "name.py", or a folder "name" with an __init__.py.
struct ModFile {
    std::string name;
    /// The file or the folder.
    std::filesystem::path path;
    /// The file that runs.
    std::filesystem::path code;
    /// Changes when one of its files in Python does.
    uint64_t version = 0;
};

/// The mods of a folder, by name. What begins with "_" or "." is left out.
std::vector<ModFile> ReadMods(const std::filesystem::path& folder);
/// Writes the example as a file with a name that is free: new_mod.py, new_mod_2.py. Returns what went wrong.
std::string WriteNewMod(const std::filesystem::path& folder, const std::filesystem::path& example, std::filesystem::path& file);

} // namespace next
