#pragma once

// Shared by the PC box, both versions of the F1 chat and the lower screen.
// The UI font handles ordinary text. A packed emote takes one square cell
// in layout and is painted with the same opacity as the surrounding text.
#include "online/chat_ui.hpp"

#include <imgui.h>

namespace dw4::game {

void draw_chat_emote(ImDrawList* draw, online::chat::Face face, ImVec2 centre, float side, float alpha);

struct ChatInk {
    ImFont* font;
    float px;
    float width(std::u32string_view text) const;
    void row(ImDrawList* draw, std::u32string_view text, ImVec2 at, ImU32 colour, bool shadow = false) const;
    // Measure (null draw list) or draw a wrapped block. Returns its height.
    float block(std::u32string_view text, float width, ImDrawList* draw = nullptr, ImVec2 at = {}, ImU32 colour = 0,
                std::size_t name_chars = 0, std::uint32_t sender_colour = 0) const;
};

} // namespace dw4::game
