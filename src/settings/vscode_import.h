#pragma once

namespace next {

class App;

/// Reads the settings of VS Code of this user of Windows and gives their equivalents to the settings of the user here. Its
/// colour theme becomes a mod of the user, which Plugins turns off. A notice says what came, and the output what has no
/// equivalent.
void ImportFromVsCode(App& app);

} // namespace next
