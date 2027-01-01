#pragma once
#include <initializer_list>
#include <string>

namespace next {

/// The text that comes next is as high as a button beside it.
void AlignToButton();
/// The next button goes beside the last one, or under it when it does not fit.
void StayInRow(const char* image, const char* label);
/// A field with its name at the left. Without a tooltip when that is empty.
void TextField(const char* label, const char* hint, std::string& text, const char* tooltip);
/// The same with a list of choices. Changes `current` to the chosen one.
void ChoiceField(const char* label, int& current, std::initializer_list<const char*> names);
bool IsEmpty(const std::string& text);

} // namespace next
