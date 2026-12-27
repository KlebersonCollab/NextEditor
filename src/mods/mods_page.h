#pragma once
#include <string>

namespace next {

class App;
struct Mod;

/// The rows of the mods in the page of the plugins. A click changes `selected`, which is the path of a mod.
void DrawModRows(App& app, const std::string& filter, std::string& selected);
/// The chosen mod: what it does now, what it adds and its error.
void DrawModDetails(App& app, Mod& mod);

} // namespace next
