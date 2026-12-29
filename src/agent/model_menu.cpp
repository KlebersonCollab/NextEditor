#include "agent/model_menu.h"
#include "agent/assistant.h"
#include "app/app.h"
#include "services_page/services_page.h"
#include "ui/icons.h"
#include "ui/widgets.h"

#include <imgui.h>
#include <algorithm>
#include <misc/cpp/imgui_stdlib.h>

namespace next {
namespace {

constexpr float kFieldWidth = 230;

bool IsOf(const Conversation& tab, const char* service) { return tab.HasOtherModel() && tab.GoesOnWith().service == service; }

} // namespace

void DrawOtherModels(App& app, Assistant& assistant, std::string& typed) {
    const Conversation& tab = assistant.Active();
    ModelService& others = assistant.shared.others;
    others.Want(); // to know if there is a key
    ImGui::SeparatorText("OpenRouter, an experiment");
    if (!others.HasKey() && !others.IsStarting()) {
        if (MenuEntry("Type the key of OpenRouter...", icon::kKey)) {
            app.OpenDocument(kServicesDocument);
            app.serviceKey.Ask(kOpenRouterAccount, "OpenRouter");
        }
        Tooltip("It pays for each answer, from the credit that you have there");
    }
    std::string chosen;
    ImGui::BeginDisabled(!others.HasKey());
    for (const OtherModel& model : OtherModels()) {
        const bool isUsed = IsOf(tab, kOpenRouterAccount) && NameOfOtherModel(tab.ModelOfOthers()) == model.name;
        if (MenuEntry(model.name, isUsed ? icon::kCheck : icon::kSparkles) && !isUsed) chosen = model.id;
        Tooltip("Claude Code works with this model in the place of Claude. OpenRouter promises only the models of Anthropic there, so some things may not work");
    }
    ImGui::SetNextItemWidth(Px(kFieldWidth));
    if (ImGui::InputTextWithHint("##other-model", "Another name, as company/model", &typed, ImGuiInputTextFlags_EnterReturnsTrue) && typed.contains('/') && !typed.contains(' ')) {
        chosen = std::exchange(typed, {});
        ImGui::CloseCurrentPopup();
    }
    Tooltip("As in openrouter.ai/models. With [1m] at its end, the model has room for a million tokens and not for 200 thousand");
    ImGui::EndDisabled();
    if (!chosen.empty()) assistant.UseOtherModel(app, kOpenRouterAccount, chosen), assistant.wantsFocus = true;
}

void DrawRouterModels(App& app, Assistant& assistant, std::string& typed) {
    const Conversation& tab = assistant.Active();
    ModelService& others = assistant.shared.others;
    others.LookAtRouter();
    if (std::ranges::none_of(others.RouterModels(), &RouterModel::isOffered)) return;
    ImGui::PushID("router"); // OpenRouter has models with the same names
    ImGui::SeparatorText("Your router");
    std::string chosen;
    if (!others.HasKey(kRouterAccount)) {
        ImGui::PushStyleColor(ImGuiCol_Text, color::kMuted);
        if (MenuEntry("Type its key in the page AI Services", icon::kKey)) {
            app.OpenDocument(kServicesDocument);
            app.serviceKey.Ask(kRouterAccount, "Local router");
        }
        ImGui::PopStyleColor();
        Tooltip("Your router has Grok and Kimi, and answers only with a key of its own. You find it in the page of the router");
    } else {
        for (const RouterModel& model : others.RouterModels()) {
            if (!model.isOffered) continue;
            const bool isUsed = IsOf(tab, kRouterAccount) && tab.ModelOfOthers() == model.id;
            if (MenuEntry(NameOfOtherModel(model.id).c_str(), isUsed ? icon::kCheck : icon::kSparkles) && !isUsed) chosen = model.id;
            Tooltip("Claude Code works with this model in the place of Claude, by your plan in the router. It is made for the models of Anthropic, so some things may not work");
        }
        ImGui::SetNextItemWidth(Px(kFieldWidth));
        if (ImGui::InputTextWithHint("##router-model", "Another one, as xai/model", &typed, ImGuiInputTextFlags_EnterReturnsTrue) && IsRouterModel(typed) && !typed.contains(' ')) {
            chosen = std::exchange(typed, {});
            ImGui::CloseCurrentPopup();
        }
        Tooltip("As your router names it. Only Grok and Kimi go through it here");
    }
    ImGui::PopID();
    if (!chosen.empty()) assistant.UseOtherModel(app, kRouterAccount, chosen), assistant.wantsFocus = true;
}

std::string CostToShow(const Conversation& tab) { return IsOf(tab, kRouterAccount) ? "" : CostText(tab.Cost()); }

std::string OtherModelText(const Conversation& tab) {
    const std::string cost = CostToShow(tab);
    return NameOfOtherService(tab.GoesOnWith().service) + " · " + NameOfOtherModel(tab.ModelOfOthers()) + (cost.empty() ? "" : " · " + cost);
}

std::string OtherModelTip(const Assistant& assistant, const Conversation& tab) {
    if (IsOf(tab, kRouterAccount)) {
        const ModelService& others = assistant.shared.others;
        const char* problem = !others.HasKey(kRouterAccount) ? "\nYour router has no key here yet" : others.IsRouterThere() || others.IsStarting(kRouterAccount) ? "" : "\nYour router does not answer now";
        return tab.ModelOfOthers() + " answers this conversation, by your plan in the router on this computer. It is an experiment: Claude Code is made for the models of Anthropic" + problem + "\n\nClick to go on with another account or model";
    }
    std::string tip = tab.ModelOfOthers() + " answers this conversation, by OpenRouter. It is an experiment: Claude Code is made for the models of Anthropic";
    const std::string cost = CostText(tab.Cost());
    tip += cost.empty() ? "\nOpenRouter did not say yet what it cost" : "\nThis conversation cost " + cost + " there";
    if (!assistant.shared.others.HasKey()) tip += "\nThere is no key of OpenRouter yet";
    return tip + "\n\nClick to go on with another account or model";
}

} // namespace next
