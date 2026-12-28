#pragma once
#include <string>
#include <string_view>

namespace next {

/// The text with *** in the place of what looks like a password, a token or a key, for what is written in a report: the values of
/// names such as token, --password and Authorization, what is before the @ of an address, words that begin as the keys of known
/// services do, private keys, and long words of random letters. It hides too much rather than too little, and it cannot know a
/// password that stands alone, such as in "login anna blue42".
std::string HideSecrets(std::string_view text);

} // namespace next
