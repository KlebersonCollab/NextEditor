#pragma once
#include <imgui.h>
#include <string>
#include <string_view>

namespace next {

/// The keys as a person reads them on the keyboard: "Ctrl+`", "Ctrl+Shift+E".
std::string NameOfKeys(ImGuiKeyChord keys);
/// One key or modifier by that name, or by the longer one of ImGui, such as "GraveAccent". Large and small letters are the
/// same. ImGuiKey_None when it is not a key.
ImGuiKey KeyNamed(std::string_view name);

} // namespace next
