#pragma once
#include "platform/json_text.h"
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// The script of the person that makes 3D models on this computer: what they wrote about it, and the arguments of one run.
/// See docs/specs/remote-machines.md.
namespace next::services::own {

inline constexpr const char* kService = "own-script";
/// The most pictures of one object: front, left, back and right.
inline constexpr size_t kMostPictures = 4;

/// What the person wrote. What the script takes follows from the places in its arguments, such as `{front}`.
struct Entry {
    std::string name = {};
    /// A whole path to an .exe, and the folder that it starts in.
    std::filesystem::path program = {}, folder = {};
    std::vector<std::string> arguments = {};
    /// The ends of the files that are kept, such as ".glb".
    std::vector<std::string> gives = {};
    /// The smallest and the largest `{number}`, for the same thing made in another way.
    int from = 0, to = 0;
    double minutes = 60;

    bool Has(std::string_view place) const;
};

/// Throws with what is wrong with it, without a look at the disk.
Entry EntryFrom(const Json& json);
Json ToJson(const Entry& entry);
/// Throws when its program or its folder is not there.
void CheckThere(const Entry& entry);

/// If a script can give files with this end, such as ".glb".
bool CanGive(std::string_view end);

/// Why the script cannot make this, in one sentence for who asked. Empty when it can.
std::string WhyNot(const Entry& entry, size_t pictures);

/// What the places stand for in one run.
struct Given {
    /// Front, left, back and right, as many as there are.
    std::vector<std::filesystem::path> pictures = {};
    std::optional<std::filesystem::path> words = {};
    int number = 0;
    std::filesystem::path out = {};
};
/// A place that has nothing goes away with the whole argument, and so does the option before it, such as `--left` of `{left}`.
std::vector<std::string> ArgumentsOf(const Entry& entry, const Given& given);

} // namespace next::services::own
