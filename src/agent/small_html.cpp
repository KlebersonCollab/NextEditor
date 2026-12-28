#include "agent/small_html.h"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <imgui_internal.h>
#include <utility>

namespace next {
namespace {

bool IsSpace(char letter) { return std::isspace(static_cast<unsigned char>(letter)); }
bool IsPartOfName(char letter) { return std::isalnum(static_cast<unsigned char>(letter)) || letter == '-' || letter == '_' || letter == ':'; }

std::string Small(std::string_view text) {
    std::string small(text);
    std::ranges::transform(small, small.begin(), [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
    return small;
}

} // namespace

std::string HtmlTag::ValueOf(const std::string& value) const {
    const auto found = values.find(value);
    return found == values.end() ? "" : found->second;
}

std::optional<HtmlTag> TagAt(std::string_view text) {
    if (!text.starts_with('<')) return {};
    HtmlTag tag;
    size_t at = 1;
    if (text.substr(at).starts_with('/')) tag.isEnd = true, ++at;
    const auto name = [&] {
        const size_t from = at;
        while (at < text.size() && IsPartOfName(text[at])) ++at;
        return Small(text.substr(from, at - from));
    };
    const auto skip = [&](auto isSkipped) {
        while (at < text.size() && isSkipped(text[at])) ++at;
    };
    if (at >= text.size() || !std::isalpha(static_cast<unsigned char>(text[at]))) return {};
    tag.name = name();
    while (true) {
        const size_t before = at;
        skip([](char letter) { return IsSpace(letter) || letter == '/'; });
        if (at >= text.size()) return {};
        if (text[at] == '>') return tag.length = at + 1, tag;
        if (at == before) return {}; // "<https://a.b>" and "<a.b>" are no tags
        std::string key = name();
        if (key.empty()) return {};
        std::string value;
        if (skip(IsSpace); at < text.size() && text[at] == '=') {
            ++at, skip(IsSpace);
            if (at >= text.size()) return {};
            const char quote = text[at];
            const bool isQuoted = quote == '"' || quote == '\'';
            const size_t from = at + (isQuoted ? 1 : 0), end = isQuoted ? text.find(quote, from) : std::min(text.find_first_of(" \t\n>", from), text.size());
            if (end == std::string_view::npos) return {};
            value = text.substr(from, end - from);
            at = end + (isQuoted ? 1 : 0);
        } else if (at < text.size() && text[at] != '>' && text[at] != '/') {
            --at; // the space that ends the name is before the next one too
        }
        tag.values.emplace(std::move(key), std::move(value));
    }
}

std::optional<HtmlLetter> LetterAt(std::string_view text) {
    constexpr std::pair<std::string_view, std::string_view> kNames[] = {{"amp", "&"}, {"lt", "<"}, {"gt", ">"}, {"quot", "\""}, {"apos", "'"}, {"nbsp", "\xC2\xA0"}, {"copy", "\u00A9"}, {"reg", "\u00AE"}, {"trade", "\u2122"},
        {"mdash", "\u2014"}, {"ndash", "\u2013"}, {"hellip", "\u2026"}, {"bull", "\u2022"}, {"middot", "\u00B7"}, {"rarr", "\u2192"}, {"larr", "\u2190"}, {"times", "\u00D7"}, {"check", "\u2713"}};
    constexpr size_t kLongest = 12;
    const size_t end = text.substr(0, kLongest).find(';');
    if (!text.starts_with('&') || end == std::string_view::npos || end < 2) return {};
    const std::string_view name = text.substr(1, end - 1);
    if (const auto known = std::ranges::find(kNames, name, &std::pair<std::string_view, std::string_view>::first); known != std::end(kNames)) return HtmlLetter{std::string(known->second), end + 1};
    if (name.front() != '#') return {};
    const bool isHex = name.substr(1).starts_with('x') || name.substr(1).starts_with('X');
    const std::string_view digits = name.substr(isHex ? 2 : 1);
    unsigned int number = 0;
    const auto [stop, problem] = std::from_chars(digits.data(), digits.data() + digits.size(), number, isHex ? 16 : 10);
    if (problem != std::errc() || stop != digits.data() + digits.size() || number < 32 || number > IM_UNICODE_CODEPOINT_MAX) return {};
    char letter[5] = {};
    ImTextCharToUtf8(letter, number);
    return HtmlLetter{letter, end + 1};
}

} // namespace next
