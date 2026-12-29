#pragma once
#include <string>

namespace next {

class App;
class Assistant;
class Conversation;

/// The part of a menu with the models of OpenRouter, for the active conversation. `typed` is the name that the person types there.
void DrawOtherModels(App& app, Assistant& assistant, std::string& typed);
/// The same for Grok and Kimi of the router of the person. Draws nothing while the router does not answer.
void DrawRouterModels(App& app, Assistant& assistant, std::string& typed);
/// What the conversation cost, empty when nothing is paid for its answers one by one.
std::string CostToShow(const Conversation& tab);
/// "OpenRouter · MiniMax M3 · $0.0123" or "Your router · Grok 4.7", for a conversation with one of them.
std::string OtherModelText(const Conversation& tab);
/// The same with what the person has to know about it.
std::string OtherModelTip(const Assistant& assistant, const Conversation& tab);

} // namespace next
