#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace next {

/// Something that the project learned: a lesson, a result to start from, or a page of its memory.
struct Lesson {
    enum class Kind { Lesson, Reference, Memory };
    Kind kind = Kind::Lesson;
    std::string title;
    /// Path of its text from the folder, or whole when it is outside of it.
    std::string path;
    /// Kinds of work that it belongs to, or where a page of the memory comes from.
    std::vector<std::string> subjects;
    /// How many times it happened.
    int seen = 1;
    /// It happened again after its skill already taught it.
    bool cameBack = false;
    bool isProven = false;
    /// Its skill teaches it.
    bool isPromoted = false;
    /// It no longer holds.
    bool isRetired = false;
    /// As ISO, so that it can be compared as text.
    std::string date;
};

/// Reads what the rulebook and the project wrote down in this folder: .rulebook/learnings, the folders under
/// "learning.lessons" in rulebook.json, the knowledge, the decisions and the rules of the person for every project. Those
/// that came back most are first, and those that no longer hold last.
std::vector<Lesson> ReadLessons(const std::filesystem::path& folder);

} // namespace next
