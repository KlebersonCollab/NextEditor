#include "settings/editor_settings.h"
#include "app/app.h"
#include "app/studies.h"
#include "ui/blocks.h"
#include "app/commands.h"
#include "platform/files.h"
#include "platform/host.h"
#include "project/project_pictures.h"
#include "ui/icons.h"
#include "ui/item_names.h"
#include "ui/widgets.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <imgui_stdlib.h>
#include <imgui_internal.h>

namespace next {
namespace {

constexpr float kControlWidth = 220;
constexpr float kResetWidth = metric::kAction + metric::kMargin;
constexpr float kWidestList = 900;
constexpr float kPictureHeight = 110;
constexpr const wchar_t* kPictureFiles = L"*.png;*.jpg;*.jpeg";
constexpr const wchar_t* kIconFiles = L"*.png;*.jpg;*.jpeg;*.ico";

std::string TextOf(const Setting& setting, const SettingValue& value) {
    if (const bool* isOn = std::get_if<bool>(&value)) return *isOn ? "on" : "off";
    if (const double* number = std::get_if<double>(&value)) return std::format("{:.10g} {}", *number, setting.unit);
    const std::string& text = std::get<std::string>(value);
    if (setting.type == SettingType::Picture && text == kStudioPicture) return "the one of UzmiGames";
    return text.empty() ? "none" : text;
}

/// Other shortcuts with the same keys.
std::string SameKeys(const Setting& setting, const std::string& keys) {
    std::string names;
    for (const SettingSection& section : GetSettings().Sections())
        for (const Setting& other : section.settings)
            if (other.type == SettingType::Keys && other.id != setting.id && !keys.empty() && GetSettings().Text(other.id) == keys) names += (names.empty() ? "" : ", ") + other.title;
    return names;
}

} // namespace

SettingsEditor::SettingsEditor(App&) : m_reloads(GetSettings().Reloads()) { m_history.emplace(GetSettings().layers); }

const char* SettingsEditor::SideIcon() const { return icon::kList; }

void SettingsEditor::BuildLayout(ImGuiID space, ImVec2 size) {
    const Blocks blocks = SplitBlocks(space, size, Kind(), {.left = 260});
    ImGui::DockBuilderDockWindow("Sections###SettingSections", blocks.left);
    ImGui::DockBuilderDockWindow("###SettingList", blocks.center);
}

void SettingsEditor::BeginFrame(App&, float) {
    // The steps hold whole copies, so after another program changed a file they would undo that change too.
    if (m_reloads != GetSettings().Reloads()) m_history.emplace(GetSettings().layers), m_reloads = GetSettings().Reloads();
    m_history->BeginFrame();
}

std::string SettingsEditor::State() const {
    return std::format("\"layer\":\"{}\",\"shown\":{},\"recording\":{}", m_layer == SettingLayer::Project ? "project" : "editor", m_shown, Quoted(m_recording));
}

void SettingsEditor::Draw(App& app) {
    if (!app.settingSection.empty()) {
        const std::vector<SettingSection>& sections = GetSettings().Sections();
        const auto wanted = std::ranges::find(sections, app.settingSection, &SettingSection::title);
        if (wanted != sections.end()) m_section = static_cast<size_t>(wanted - sections.begin());
        m_layer = SettingLayer::Project, m_onlyChanged = false;
        m_filter.clear();
        app.settingSection.clear();
    }
    const std::vector<SettingSection>& sections = GetSettings().Sections();
    const auto hasSome = [&](const SettingSection& section) { return std::ranges::any_of(section.settings, [&](const Setting& setting) { return IsOffered(setting); }); };
    if (!hasSome(sections[m_section])) m_section = static_cast<size_t>(std::ranges::find_if(sections, hasSome) - sections.begin());
    TakePicture(app);
    if (app.ShowsOwnSide()) DrawSections();
    DrawList(app);
}

bool SettingsEditor::IsOffered(const Setting& setting) const {
    if (!setting.place.empty()) return m_layer == SettingLayer::Project && GetSettings().HasGame();
    return ShowsStudies() || !setting.isStudy;
}

bool SettingsEditor::IsShown(const Setting& setting) const {
    if (!IsOffered(setting) || (m_onlyChanged && !IsChanged(setting))) return false;
    return Matches(setting.title, m_filter) || Matches(setting.detail, m_filter) || Matches(setting.id, m_filter);
}

void SettingsEditor::Change(const Setting& setting, SettingValue value) {
    if (IsChanged(setting) && GetSettings().Of(m_layer).at(setting.id) == value) return;
    m_history->Edit("Change " + setting.title, [&](SettingLayers&) { GetSettings().Of(m_layer)[setting.id] = std::move(value); });
}

void SettingsEditor::Reset(const Setting& setting) {
    m_history->Edit("Reset " + setting.title, [&](SettingLayers&) { GetSettings().Of(m_layer).erase(setting.id); });
}

// ─── Panels ─────────────────────────────────────────────────────────────────

void SettingsEditor::DrawSections() {
    if (BeginPanel("Sections###SettingSections", nullptr)) {
        ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0, 0.5f));
        const std::vector<SettingSection>& sections = GetSettings().Sections();
        for (size_t i = 0; i < sections.size(); ++i) {
            if (std::ranges::none_of(sections[i].settings, [&](const Setting& setting) { return IsOffered(setting); })) continue;
            const auto changed = std::ranges::count_if(sections[i].settings, [&](const Setting& setting) { return IsOffered(setting) && IsChanged(setting); });
            if (ImGui::Selectable(sections[i].title.c_str(), i == m_section && m_filter.empty() && !m_onlyChanged)) m_section = i, m_filter.clear(), m_onlyChanged = false;
            if (changed == 0) continue;
            const std::string count = std::to_string(changed);
            ImGui::SameLine();
            AlignRight(ImGui::CalcTextSize(count.c_str()).x + Px(4));
            Tinted(count.c_str(), color::kBlue);
        }
        ImGui::PopStyleVar();
    }
    ImGui::End();
}

void SettingsEditor::DrawHeader(App& app) {
    const int chosen = TabRow("layers", m_layer == SettingLayer::Project ? 1 : 0, {"Editor", ("Project " + app.ProjectName()).c_str()});
    m_layer = chosen == 1 ? SettingLayer::Project : SettingLayer::Editor;
    ImGui::SameLine(0, Px(24));
    SearchField("filter", "Search settings", m_filter, Px(300));
    ImGui::SameLine(0, Px(16));
    Checkbox("Only what was changed", &m_onlyChanged);
    ImGui::SameLine();
    AlignRight(Px(30));
    const std::filesystem::path& path = GetSettings().Path(m_layer);
    if (IconButton("folder", icon::kFolderOpen, "Open the folder of this file", false, !path.empty())) app.host.OpenFolder(path.parent_path());
    ImGui::Spacing();
    Muted(m_layer == SettingLayer::Project ? "Only for this project, and the same for everyone who works on it. Wins over the editor." : "For every project on this computer. A project can change them.");
    if (const std::string& problem = GetSettings().Problem(m_layer); !problem.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, color::kRed);
        ImGui::TextWrapped("%s  %s cannot be read, so nothing can be changed here until it is corrected: %s", icon::kCircleAlert, path.filename().string().c_str(), problem.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Spacing();
}

void SettingsEditor::DrawList(App& app) {
    app.isRecordingKeys = !m_recording.empty();
    if (BeginPanel("###SettingList", nullptr)) {
        DrawHeader(app);
        ImGui::BeginChild("##list");
        ImGui::BeginDisabled(!GetSettings().Problem(m_layer).empty());
        m_shown = 0;
        const bool isSearching = !m_filter.empty() || m_onlyChanged;
        const std::vector<SettingSection>& sections = GetSettings().Sections();
        for (size_t i = 0; i < sections.size(); ++i) {
            if (!isSearching && i != m_section) continue;
            if (std::ranges::none_of(sections[i].settings, [&](const Setting& setting) { return IsShown(setting); })) continue;
            PushText(GetFonts().bold, metric::kHeading);
            ImGui::TextUnformatted(sections[i].title.c_str());
            ImGui::PopFont();
            ImGui::Spacing();
            for (const Setting& setting : sections[i].settings)
                if (IsShown(setting)) DrawSetting(app, setting), ++m_shown;
            ImGui::Spacing();
        }
        ImGui::EndDisabled();
        if (m_shown == 0) EmptyState(icon::kSearch, "No setting found", m_onlyChanged ? "Nothing was changed here" : "Try another word");
        ImGui::EndChild();
    }
    ImGui::End();
}

/// Name and explanation at the left, control and reset at the right, and a mark when this layer changes it.
void SettingsEditor::DrawSetting(App& app, const Setting& setting) {
    ImGui::PushID(setting.id.c_str());
    const ImVec2 from = ImGui::GetCursorPos();
    const float width = std::min(ImGui::GetContentRegionAvail().x, Px(kWidestList)), control = width - Px(kControlWidth + kResetWidth);
    ImGui::SetCursorPos({from.x + Px(12), from.y + Px(5)});
    ImGui::BeginGroup();
    ImGui::PushTextWrapPos(from.x + control - Px(16));
    NameRow(setting.title);
    ImGui::TextUnformatted(setting.title.c_str());
    Tooltip(setting.id.c_str());
    if (!setting.detail.empty()) Muted(setting.detail.c_str());
    DrawOrigin(setting);
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
    float height = std::max(ImGui::GetItemRectSize().y + Px(12), ImGui::GetFrameHeight() + Px(8));
    if (setting.type == SettingType::Picture) height = std::max(height, Px(kPictureHeight) + 2 * ImGui::GetFrameHeight());
    if (IsChanged(setting)) {
        const ImVec2 corner = ImGui::GetItemRectMin();
        ImGui::GetWindowDrawList()->AddRectFilled({corner.x - Px(12), corner.y - Px(2)}, {corner.x - Px(9), corner.y + height - Px(10)}, color::kBlue, Px(1));
    }

    ImGui::SetCursorPos({from.x + control, from.y + Px(2)});
    ImGui::SetNextItemWidth(Px(kControlWidth));
    DrawControl(app, setting);
    if (IsChanged(setting)) {
        ImGui::SetCursorPos({from.x + width - Px(metric::kAction), from.y + Px(2)});
        const std::string below = TextOf(setting, GetSettings().ValueIn(m_layer == SettingLayer::Project ? SettingLayer::Editor : SettingLayer::Default, setting));
        if (IconButton("reset", icon::kRotateCcw, std::format("Go back to {}: {}", m_layer == SettingLayer::Project ? "the editor" : "the default", below).c_str())) Reset(setting);
    }
    ImGui::SetCursorPos({from.x, from.y + height});
    ImGui::Dummy({1, 0});
    ImGui::PopID();
}

/// Says when the value in use is not the one of this list.
void SettingsEditor::DrawOrigin(const Setting& setting) {
    if (m_layer == SettingLayer::Editor && GetSettings().Origin(setting.id) == SettingLayer::Project)
        Tinted(("This project uses " + TextOf(setting, GetSettings().ValueIn(SettingLayer::Project, setting))).c_str(), color::kGold);
    if (setting.type != SettingType::Keys) return;
    const std::string others = SameKeys(setting, GetSettings().Text(setting.id));
    if (!others.empty()) Tinted(("Same keys as " + others).c_str(), color::kGold);
}

// ─── Controls ───────────────────────────────────────────────────────────────

void SettingsEditor::DrawControl(App& app, const Setting& setting) {
    const SettingValue& value = GetSettings().ValueIn(m_layer, setting);
    switch (setting.type) {
    case SettingType::Switch: {
        bool isOn = std::get<bool>(value);
        if (Checkbox("##value", &isOn)) Change(setting, isOn);
        break;
    }
    case SettingType::Number: DrawNumber(setting); break;
    case SettingType::Choice: {
        const std::string current = std::get<std::string>(value);
        if (!BeginSelect("##value", current.c_str())) break;
        for (const std::string& option : setting.options)
            if (ImGui::Selectable(option.c_str(), option == current)) Change(setting, option);
        ImGui::EndCombo();
        break;
    }
    case SettingType::Keys: DrawKeys(app, setting); break;
    case SettingType::Text: DrawText(setting); break;
    case SettingType::Picture: DrawPicture(app, setting); break;
    }
}

/// Counts when the typing ends, as a number does.
void SettingsEditor::DrawText(const Setting& setting) {
    if (m_typing != setting.id) m_typedText = std::get<std::string>(GetSettings().ValueIn(m_layer, setting));
    std::string shown = m_typedText;
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1);
    ImGui::InputText("##value", &shown);
    ImGui::PopStyleVar();
    if (ImGui::IsItemActive()) m_typing = setting.id, m_typedText = shown;
    if (!ImGui::IsItemDeactivated()) return;
    if (ImGui::IsItemDeactivatedAfterEdit()) Change(setting, shown);
    m_typing.clear();
}

/// The picture, and under it the buttons that change it.
void SettingsEditor::DrawPicture(App& app, const Setting& setting) {
    const std::string value = std::get<std::string>(GetSettings().ValueIn(m_layer, setting));
    const std::filesystem::path file = ProjectPicture(app, setting.id, value);
    ImGui::BeginGroup();
    const ImVec2 from = ImGui::GetCursorScreenPos(), size(Px(kControlWidth), Px(kPictureHeight)), to(from.x + size.x, from.y + size.y);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(from, to, IM_COL32(0, 0, 0, 90), Px(kTileRounding));
    ImGui::Dummy(size);
    if (const Picture* picture = file.empty() ? nullptr : app.host.Load(file)) {
        const float scale = std::min((size.x - Px(12)) / static_cast<float>(picture->width), (size.y - Px(12)) / static_cast<float>(picture->height));
        const float width = static_cast<float>(picture->width) * scale / 2, height = static_cast<float>(picture->height) * scale / 2;
        const ImVec2 middle((from.x + to.x) / 2, (from.y + to.y) / 2);
        draw->AddImage(reinterpret_cast<ImTextureID>(picture->view), {middle.x - width, middle.y - height}, {middle.x + width, middle.y + height});
        Tooltip(value == kStudioPicture ? "The one of UzmiGames" : value.c_str());
    } else {
        const std::string text = file.empty() ? "None" : "Not found: " + value;
        draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), {from.x + Px(10), from.y + Px(8)}, file.empty() ? color::kMuted : color::kRed, text.c_str(), nullptr, size.x - Px(20));
    }
    const bool isIcon = setting.id == "project.icon";
    if (TextButton(icon::kFolderOpen, "Choose", false, Px(setting.canBeNone ? kControlWidth - 74 : kControlWidth)) && !m_chosen.IsWorking())
        m_choosing = setting.id, app.host.PickFile(m_chosen, L"Pictures", isIcon ? kIconFiles : kPictureFiles);
    if (setting.canBeNone) {
        ImGui::SameLine(0, Px(6));
        const FieldRow field;
        if (ImGui::Button("None", {Px(68), 0})) Change(setting, std::string());
        Tooltip("The game opens without a picture");
    }
    ImGui::EndGroup();
}

void SettingsEditor::TakePicture(App& app) {
    const std::optional<std::filesystem::path> chosen = m_chosen.Take();
    if (!chosen || chosen->empty() || !app.info) return;
    std::string problem;
    const std::string name = BringPicture(app.info->folder, *chosen, problem);
    if (!problem.empty()) return app.Notify(LogLevel::Error, "Settings", PathText(chosen->filename()) + " was not taken to the project: " + problem);
    app.host.Forget(app.info->folder / PathFrom(name)); // another program may have changed it
    m_layer = SettingLayer::Project;
    Change(*GetSettings().Find(m_choosing), name);
}

/// Less, the number and more. A typed number counts when the typing ends, because "1" on the way to "16" is not a choice.
void SettingsEditor::DrawNumber(const Setting& setting) {
    const double value = std::get<double>(GetSettings().ValueIn(m_layer, setting));
    const auto change = [&](double wanted) { Change(setting, std::clamp(wanted, setting.minimum, setting.maximum)); };
    if (IconButton("less", icon::kMinus, "Less", false, value > setting.minimum)) change(value - setting.step);
    ImGui::SameLine(0, Px(metric::kGap));
    double shown = m_typing == setting.id ? m_typed : value;
    ImGui::SetNextItemWidth(Px(kControlWidth - 2 * (metric::kAction + metric::kGap)));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1);
    ImGui::InputDouble("##value", &shown, 0, 0, ("%.10g " + (setting.unit == "%" ? "%%" : setting.unit)).c_str(), ImGuiInputTextFlags_AutoSelectAll);
    ImGui::PopStyleVar();
    Tooltip(std::format("From {:.10g} to {:.10g} {}", setting.minimum, setting.maximum, setting.unit).c_str());
    if (ImGui::IsItemActive()) m_typing = setting.id, m_typed = shown;
    if (ImGui::IsItemDeactivated()) {
        if (ImGui::IsItemDeactivatedAfterEdit()) change(shown);
        m_typing.clear();
    }
    ImGui::SameLine(0, Px(4));
    if (IconButton("more", icon::kPlus, "More", false, value < setting.maximum)) change(value + setting.step);
}

/// A press starts to listen, and the next keys become the shortcut.
void SettingsEditor::DrawKeys(App& app, const Setting& setting) {
    const std::string keys = std::get<std::string>(GetSettings().ValueIn(m_layer, setting));
    const bool isRecording = m_recording == setting.id;
    if (ImGui::Button(((isRecording ? "Press the keys" : keys.empty() ? "None" : keys) + "###keys").c_str(), {Px(kControlWidth), 0})) m_recording = isRecording ? "" : setting.id;
    Tooltip("Press to change. Then Esc gives up and Backspace leaves it without keys");
    if (!isRecording) return;
    app.isRecordingKeys = true;
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsItemHovered()) return m_recording.clear();
    const ImGuiKeyChord pressed = PressedKeys();
    if (pressed == ImGuiKey_None) return;
    if (pressed == ImGuiKey_Backspace) Change(setting, std::string());
    else if (pressed != ImGuiKey_Escape) Change(setting, std::string(ImGui::GetKeyChordName(pressed)));
    m_recording.clear();
}

} // namespace next
