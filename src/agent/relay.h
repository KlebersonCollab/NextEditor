#pragma once
#include <string>

namespace next {

/// How a message from the window of another project begins. The name of the project comes after it.
inline constexpr const char* kFromWindow = "Another Claude session sent this, from the window of the project ";

/// What Claude gets from another window: a line of the editor, and the text between two tags. The text and the name come from
/// outside, so neither can end the frame, open another one or speak as the editor. Its beginning tells the timeline, also in the
/// file, that the person did not write it.
std::string RelayText(const std::string& from, const std::string& text);
/// The text as the other window sent it, for people. Also of a message from before its lines had a mark. What is not such a
/// message comes back as it is.
std::string SentText(const std::string& relayed);
/// The name of a project that another window gave, as one short line without quotes and tags.
std::string NameFromOutside(const std::string& name);

} // namespace next
