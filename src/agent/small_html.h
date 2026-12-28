#pragma once
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace next {

/// A tag of the little HTML that a README has between its Markdown, such as <img src="a.png" width="60%">.
struct HtmlTag {
    /// In small letters.
    std::string name;
    /// "</p>".
    bool isEnd = false;
    /// Names in small letters. One without a value has an empty one.
    std::map<std::string, std::string> values;
    /// Letters of all of it.
    size_t length = 0;

    std::string ValueOf(const std::string& value) const;
};

/// The tag that the text begins with, none when it is only a "<".
std::optional<HtmlTag> TagAt(std::string_view text);

/// A letter written with its name, such as "&nbsp;" or "&#8212;".
struct HtmlLetter {
    std::string text;
    size_t length = 0;
};
/// The one that the text begins with, none when it is only a "&" or a name that is rare.
std::optional<HtmlLetter> LetterAt(std::string_view text);

} // namespace next
