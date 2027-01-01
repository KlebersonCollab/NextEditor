/// Puts a file in the place of an asset, for test_team_replace.py: team_replace_probe <folder> <path of the asset>. Each line that it reads is
/// one command with its parts divided by tabs, and each gets one line as answer:
///   hold                 free, file, "open: programs" or "refused: problem"
///   put <file> [<bin>]   ok, or the problem. The bin is a folder, or "recycle", "refuses", "forgets".
///   remove <bin>         as put, and nothing comes
///   let
///   die <step>           the next put ends the program there, as the Task Manager does
///   stop <step>          the next put says "at <step>" there and waits for a line
#include "nexthost/team/replace.h"
#include <windows.h>
#include <shellapi.h>
#include <iostream>
#include <string>

namespace {

std::string g_dies, g_stops;

std::filesystem::path PathOf(const std::string& text) { return std::u8string(text.begin(), text.end()); }

next::team::ToBin BinOf(const std::string& bin) {
    if (bin.empty()) return {};
    if (bin == "recycle") return next::team::ToRecycleBin;
    return [bin](const std::filesystem::path& name) -> std::string {
        if (bin == "refuses") return "the bin is full";
        if (bin == "forgets") return "";
        return MoveFileExW(name.c_str(), (PathOf(bin) / name.filename()).c_str(), 0) ? "" : "the test could not move it";
    };
}

std::string Hold(next::team::Place& place) {
    using Is = next::team::Place::Is;
    switch (place.Hold()) {
    case Is::kFree: return "free";
    case Is::kFile: return "file";
    case Is::kOpen: return "open: " + place.Programs();
    case Is::kRefused: break;
    }
    return "refused: " + place.Problem();
}

std::string Take(std::string& line) {
    const size_t end = line.find('\t');
    std::string part = line.substr(0, end);
    line = end == std::string::npos ? "" : line.substr(end + 1);
    return part;
}

} // namespace

namespace next::team {
void AtStep(const char* step);
}

void next::team::AtStep(const char* step) {
    if (g_dies == step) TerminateProcess(GetCurrentProcess(), 9);
    if (g_stops != step) return;
    std::cout << "at " << step << std::endl;
    std::string line;
    std::getline(std::cin, line);
}

int main() {
    int count = 0;
    wchar_t** words = CommandLineToArgvW(GetCommandLineW(), &count);
    if (count != 3) return 2;
    const std::u8string path = std::filesystem::path(words[2]).u8string();
    next::team::Place place(words[1], std::string(path.begin(), path.end()));
    for (std::string line; std::getline(std::cin, line);) {
        const std::string what = Take(line);
        std::string said = "ok";
        if (what == "hold") said = Hold(place);
        else if (what == "let") place.Let();
        else if (what == "die") g_dies = line;
        else if (what == "stop") g_stops = line;
        else if (what == "put") {
            const std::string file = Take(line), problem = place.Put(PathOf(file), BinOf(line));
            if (!problem.empty()) said = problem;
        } else if (what == "remove") {
            if (const std::string problem = place.Remove(BinOf(line)); !problem.empty()) said = problem;
        } else return 2;
        std::cout << said << std::endl;
    }
    return 0;
}
