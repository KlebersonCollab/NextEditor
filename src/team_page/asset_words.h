#pragma once
#include "team_page/asset_list.h"
#include <cstdint>
#include <string>

namespace next {

class App;

/// The words of the view Assets: sizes, times and names, and what is said of one asset.
std::string SizeText(int64_t size);
/// "today 05:36", "yesterday", "28 Dec", and with its year when that would be read as another one.
std::string ShortTime(int64_t time);
std::string WholeTime(int64_t time);
std::string CountText(int64_t count, const char* one, const char* more);
/// The path without its folders.
std::string NameOf(const std::string& path);
/// The first name, and the whole one when somebody else of the team has the same.
std::string ShortName(const App& app, const std::string& name);
/// Whose version it is, for a button: the PC when the name alone does not say it, as with one's own or with two of the same person.
std::string WhoseOf(const App& app, const AssetLine& line, const AssetVersion& version);

/// What the person has to know first, in so few words that the view has place for all of it. The rest is in HintOf.
std::string DetailOf(const App& app, const AssetLine& line);
/// How far its download is, or why it waits.
std::string GetText(const AssetLine& line);
/// All that is known of it.
std::string HintOf(const AssetLine& line);

} // namespace next
