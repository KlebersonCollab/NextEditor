#pragma once
#include <imgui.h>
#include <string>
#include <string_view>

namespace next {

/// The keys as a person reads them on the keyboard: "Ctrl+`", "Ctrl+Shift+E".
std::string NameOfKeys(ImGuiKeyChord keys);
/// The same with the sign that the key has on the keyboard in use. A key is the same place on every keyboard: the one left of 1
/// is ` in the United States and ' in Brazil, where ` needs two keys and could not be a shortcut.
std::string LabelOfKeys(ImGuiKeyChord keys);
/// One key or modifier by that name, or by the longer one of ImGui, such as "GraveAccent". Large and small letters are the
/// same. ImGuiKey_None when it is not a key.
ImGuiKey KeyNamed(std::string_view name);

} // namespace next
