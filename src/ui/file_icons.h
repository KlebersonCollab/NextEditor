#pragma once
#include <imgui.h>
#include <string_view>

namespace next {

/// Icon of a file by its name, with the color of its language.
struct FileIcon {
    const char* image;
    ImU32 tint;
};
FileIcon IconOf(std::string_view path);

} // namespace next
