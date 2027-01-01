#include "nexthost/services/own_script.h"
#include "platform/files.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <format>
#include <map>
#include <stdexcept>

namespace next::services::own {
namespace {

namespace fs = std::filesystem;

constexpr std::array<std::string_view, kMostPictures> kPictures{"front", "left", "back", "right"};
constexpr std::string_view kWords = "words-file", kNumber = "number", kOut = "out";
constexpr std::array<std::string_view, 6> kGives{".glb", ".obj", ".ply", ".stl", ".fbx", ".usdz"};
constexpr size_t kMostArguments = 64, kLongestArgument = 1000, kLongestName = 60;
constexpr int kLargestNumber = 1'000'000'000;
constexpr double kMostMinutes = 600;

bool IsPlace(std::string_view name) { return std::ranges::contains(kPictures, name) || name == kWords || name == kNumber || name == kOut; }

/// Calls `place` with the name of each `{name}` of an argument, and `text` with what is between them. Other braces are text.
template <typename Place, typename Text>
void TakeApart(std::string_view argument, Place place, Text text) {
    while (!argument.empty()) {
        const size_t open = argument.find('{'), close = open == std::string_view::npos ? open : argument.find_first_not_of("abcdefghijklmnopqrstuvwxyz-", open + 1);
        const bool isPlace = close != std::string_view::npos && argument[close] == '}' && close > open + 1;
        text(argument.substr(0, isPlace || open == std::string_view::npos ? open : open + 1));
        if (open == std::string_view::npos) return;
        if (isPlace) place(argument.substr(open + 1, close - open - 1));
        argument.remove_prefix(isPlace ? close + 1 : open + 1);
    }
}

std::vector<std::string> PlacesOf(std::string_view argument) {
    std::vector<std::string> places;
    TakeApart(argument, [&](std::string_view name) { places.emplace_back(name); }, [](std::string_view) {});
    return places;
}

/// A line that the person typed.
std::string Line(const Json& json, const char* name, size_t longest) {
    const auto found = json.find(name);
    if (found == json.end() || !found->is_string() || found->get<std::string>().empty()) throw std::runtime_error(std::format("The {} is empty", name));
    const std::string text = *found;
    if (text.size() > longest || std::ranges::any_of(text, [](char letter) { return static_cast<unsigned char>(letter) < ' '; })) throw std::runtime_error(std::format("The {} is one line of at most {} letters", name, longest));
    return text;
}

} // namespace

bool Entry::Has(std::string_view place) const {
    return std::ranges::any_of(arguments, [&](const std::string& argument) { return std::ranges::contains(PlacesOf(argument), place); });
}

bool CanGive(std::string_view end) { return std::ranges::contains(kGives, end); }

Entry EntryFrom(const Json& json) {
    if (!json.is_object()) throw std::runtime_error("The script has to be an object with a name, a program, a folder, arguments and what it gives");
    Entry entry{.name = Line(json, "name", kLongestName), .program = PathFrom(Line(json, "program", kLongestArgument)).lexically_normal(), .folder = PathFrom(Line(json, "folder", kLongestArgument)).lexically_normal()};
    if (std::string end = PathText(entry.program.extension()); !entry.program.is_absolute() || (std::ranges::transform(end, end.begin(), [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); }), end != ".exe"))
        throw std::runtime_error("The program has to be the whole path of an .exe, such as D:/Tools/python/python.exe. A script goes in the arguments");
    if (!entry.folder.is_absolute()) throw std::runtime_error("The folder has to be a whole path, such as D:/Tools/generator");

    const Json arguments = json.value("arguments", Json::array()), gives = json.value("gives", Json::array());
    if (!arguments.is_array() || arguments.size() > kMostArguments) throw std::runtime_error(std::format("The arguments are a list of at most {}", kMostArguments));
    for (const Json& each : arguments) {
        if (!each.is_string() || each.get<std::string>().size() > kLongestArgument || each.get<std::string>().find_first_of(std::string_view("\0\r\n", 3)) != std::string::npos) throw std::runtime_error(std::format("Each argument is one line of at most {} letters", kLongestArgument));
        entry.arguments.push_back(each);
        for (const std::string& place : PlacesOf(entry.arguments.back()))
            if (!IsPlace(place)) throw std::runtime_error(std::format("There is no place {{{}}}. The places are {{front}}, {{left}}, {{back}}, {{right}}, {{words-file}}, {{number}} and {{out}}", place));
    }
    if (!entry.Has(kOut)) throw std::runtime_error("One argument needs {out}, the folder where the script puts its files");
    if (!entry.Has(kPictures[0]) && !entry.Has(kWords)) throw std::runtime_error("One argument needs {front}, a picture, or {words-file}, a file with the text");
    if (!entry.Has(kPictures[0]) && std::ranges::any_of(kPictures, [&](std::string_view place) { return entry.Has(place); })) throw std::runtime_error("{left}, {back} and {right} go only together with {front}");

    if (!gives.is_array() || gives.empty()) throw std::runtime_error("Say what the script gives, such as .glb");
    for (const Json& each : gives) {
        if (!each.is_string() || !CanGive(each.get_ref<const std::string&>())) throw std::runtime_error("The script can give .glb, .obj, .ply, .stl, .fbx and .usdz");
        if (!std::ranges::contains(entry.gives, each.get<std::string>())) entry.gives.push_back(each);
    }
    if (const auto number = json.find("number"); number != json.end() && !number->is_null()) {
        const auto isGood = [](const Json& each) { return each.is_number_integer() && each.get<long long>() >= 0 && each.get<long long>() <= kLargestNumber; };
        if (!number->is_array() || number->size() != 2 || !isGood((*number)[0]) || !isGood((*number)[1]) || (*number)[0] > (*number)[1]) throw std::runtime_error("The number goes from a smaller one to a larger one, such as 0 to 99");
        if (!entry.Has(kNumber)) throw std::runtime_error("A number has no use without {number} in an argument");
        entry.from = (*number)[0], entry.to = (*number)[1];
    } else if (entry.Has(kNumber)) throw std::runtime_error("Say from where to where {number} goes, such as 0 to 99");
    const Json minutes = json.value("minutes", Json(entry.minutes));
    if (!minutes.is_number() || !(minutes.get<double>() > 0 && minutes.get<double>() <= kMostMinutes)) throw std::runtime_error(std::format("The minutes go from 1 to {}", kMostMinutes));
    entry.minutes = minutes;
    return entry;
}

Json ToJson(const Entry& entry) {
    Json json = {{"name", entry.name}, {"program", PathText(entry.program)}, {"folder", PathText(entry.folder)}, {"arguments", entry.arguments}, {"gives", entry.gives}, {"minutes", entry.minutes}};
    if (entry.Has(kNumber)) json["number"] = {entry.from, entry.to};
    return json;
}

void CheckThere(const Entry& entry) {
    std::error_code problem;
    if (!fs::is_regular_file(entry.program, problem)) throw std::runtime_error(std::format("The program {} is not there", PathText(entry.program)));
    if (!fs::is_directory(entry.folder, problem)) throw std::runtime_error(std::format("The folder {} is not there", PathText(entry.folder)));
}

std::string WhyNot(const Entry& entry, size_t pictures) {
    if (!pictures && !entry.Has(kWords)) return "Our 3D takes only pictures, 1 to 4 of one object: make a picture first and let the person approve it";
    if (pictures && !entry.Has(kPictures[0])) return "Our 3D takes only words, and no pictures";
    for (size_t i = 0; i < pictures; ++i)
        if (i >= kPictures.size() || !entry.Has(kPictures[i])) return std::format("Our 3D does not take {} pictures", pictures);
    return {};
}

std::vector<std::string> ArgumentsOf(const Entry& entry, const Given& given) {
    std::map<std::string, std::string, std::less<>> values{{std::string(kNumber), std::to_string(given.number)}, {std::string(kOut), PathText(given.out)}};
    for (size_t i = 0; i < given.pictures.size() && i < kPictures.size(); ++i) values.emplace(kPictures[i], PathText(given.pictures[i]));
    if (given.words) values.emplace(kWords, PathText(*given.words));
    std::vector<std::string> made;
    bool isOptionBefore = false;
    for (const std::string& argument : entry.arguments) {
        const std::vector<std::string> places = PlacesOf(argument);
        if (std::ranges::any_of(places, [&](const std::string& place) { return !values.contains(place); })) {
            if (isOptionBefore) made.pop_back();
            isOptionBefore = false;
            continue;
        }
        std::string& text = made.emplace_back();
        TakeApart(argument, [&](std::string_view place) { text += values.find(place)->second; }, [&](std::string_view part) { text += part; });
        isOptionBefore = places.empty() && argument.starts_with('-');
    }
    return made;
}

} // namespace next::services::own
