#include "team_page/page_parts.h"
#include "ui/item_names.h"
#include "ui/widgets.h"
#include <algorithm>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

namespace next {
namespace {

constexpr float kField = 320, kLabel = 110;

/// The name of a field, and the place of what comes next.
void BeginField(const char* label) {
    ImGui::AlignTextToFramePadding();
    Muted(label);
    ImGui::SameLine(Px(kLabel));
    ImGui::SetNextItemWidth(std::min(Px(kField), ImGui::GetContentRegionAvail().x));
}

} // namespace

void AlignToButton() {
    const FieldRow field;
    ImGui::AlignTextToFramePadding();
}

void StayInRow(const char* image, const char* label) {
    const float end = ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + TextButtonWidth(image, label);
    if (end < ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x) ImGui::SameLine();
}

void TextField(const char* label, const char* hint, std::string& text, const char* tooltip) {
    const FieldRow field;
    BeginField(label);
    ImGui::InputTextWithHint((std::string("##") + label).c_str(), hint, &text);
    NameItem(label);
    Tooltip(tooltip);
}

bool IsEmpty(const std::string& text) { return text.find_first_not_of(" \t") == std::string::npos; }

void ChoiceField(const char* label, int& current, std::initializer_list<const char*> names) {
    const FieldRow field;
    BeginField(label);
    if (!BeginSelect((std::string("##") + label).c_str(), names.begin()[current])) return NameItem(label);
    for (int i = 0; i < static_cast<int>(names.size()); ++i)
        if (MenuEntry(names.begin()[i], nullptr, nullptr, i == current)) current = i;
    ImGui::EndCombo();
}

} // namespace next
