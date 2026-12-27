#include "ui/key_names.h"
#include <algorithm>
#include <cctype>
#include <imgui_internal.h>

namespace next {
namespace {

struct Sign {
    ImGuiKey key;
    std::string_view name;
};
/// Keys that ImGui names with a word and the keyboard with a sign.
constexpr Sign kSigns[] = {{ImGuiKey_GraveAccent, "`"}, {ImGuiKey_Comma, ","},        {ImGuiKey_Period, "."},     {ImGuiKey_Slash, "/"},      {ImGuiKey_Backslash, "\\"}, {ImGuiKey_Semicolon, ";"},
                           {ImGuiKey_Apostrophe, "'"},  {ImGuiKey_LeftBracket, "["}, {ImGuiKey_RightBracket, "]"}, {ImGuiKey_Minus, "-"}, {ImGuiKey_Equal, "="}};
constexpr Sign kModifiers[] = {{ImGuiMod_Ctrl, "Ctrl"}, {ImGuiMod_Shift, "Shift"}, {ImGuiMod_Alt, "Alt"}, {ImGuiMod_Super, "Super"}};

bool IsSame(std::string_view a, std::string_view b) {
    return std::ranges::equal(a, b, {}, [](unsigned char letter) { return std::tolower(letter); }, [](unsigned char letter) { return std::tolower(letter); });
}

} // namespace

std::string NameOfKeys(ImGuiKeyChord keys) {
    std::string text = ImGui::GetKeyChordName(keys);
    const auto sign = std::ranges::find(kSigns, static_cast<ImGuiKey>(keys & ~ImGuiMod_Mask_), &Sign::key);
    if (sign == std::end(kSigns)) return text;
    text.resize(text.size() - std::string_view(ImGui::GetKeyName(sign->key)).size());
    return text.append(sign->name);
}

ImGuiKey KeyNamed(std::string_view name) {
    for (const Sign& modifier : kModifiers)
        if (IsSame(modifier.name, name)) return modifier.key;
    if (const auto sign = std::ranges::find(kSigns, name, &Sign::name); sign != std::end(kSigns)) return sign->key;
    for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; ++key)
        if (IsSame(ImGui::GetKeyName(static_cast<ImGuiKey>(key)), name)) return static_cast<ImGuiKey>(key);
    return ImGuiKey_None;
}

} // namespace next
