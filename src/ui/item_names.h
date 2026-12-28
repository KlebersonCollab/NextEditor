#pragma once
#include <imgui.h>
#include <optional>
#include <string>
#include <string_view>

namespace next {

/// Where the things on the window are, by the name that a person reads on them, so that the checks of the editor do not
/// depend on positions. Nothing is noted, and nothing is paid, until NoteItems.

/// Starts to note every item from the next frame on.
void NoteItems();
/// Forgets the items of the last frame. Call it before drawing one.
void ForgetItems();
/// Names the block of the workbench that is open now, such as "center2". It counts until the items are forgotten.
void NameBlock(std::string_view name);
/// Gives the last item another name, for one that draws its own text or has only an icon.
void NameItem(std::string_view name);
/// Gives the fields that come next the label of their row: "Location", and "Location:2" for its second number.
void NameRow(std::string_view label);
/// Middle of an item that can be seen: "Save", "Details/Location" inside of a panel, "##scale" for its id, and "Save:2" for
/// the second one from the top of the drawing.
std::optional<ImVec2> FindItem(std::string_view name);
/// All that can be seen, as JSON: [["Details", "Location", 1700, 193], …].
std::string ItemNames();

} // namespace next
