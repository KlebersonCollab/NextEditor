#include "platform/files.h"
#include <fstream>
#include <iterator>
#include <string>
#include <windows.h>

namespace next {
namespace {

constexpr int kTries = 10;
constexpr unsigned long kBetweenTries = 10;

} // namespace

std::string ReadFile(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), {}};
}

std::string WriteWhole(const std::filesystem::path& file, const std::string& text) {
    std::error_code problem;
    std::filesystem::create_directories(file.parent_path(), problem);
    std::filesystem::path unfinished = file;
    unfinished += "." + std::to_string(GetCurrentProcessId()) + ".new"; // another editor may be writing the same file
    {
        std::ofstream stream(unfinished, std::ios::binary);
        stream << text;
        stream.close();
        if (!stream) return "the file cannot be written";
    }
    for (int i = 0; i < kTries; ++i) {
        std::filesystem::rename(unfinished, file, problem);
        if (!problem) return "";
        Sleep(kBetweenTries); // somebody is reading it, such as another editor or an antivirus
    }
    std::error_code ignored;
    std::filesystem::remove(unfinished, ignored);
    return problem.message();
}

std::string PathText(const std::filesystem::path& path) {
    const std::u8string text = path.generic_u8string();
    return {text.begin(), text.end()};
}

std::filesystem::path PathFrom(const std::string& text) { return std::u8string(text.begin(), text.end()); }

} // namespace next
