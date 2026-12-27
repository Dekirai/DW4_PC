#pragma once

#include "online/look.hpp"

#include <imgui.h>

namespace dw4::game::online::look {

// One font cell. Use the same outlines against a bright sky and a dark chat box.
inline void draw_cell(ImDrawList* list, char32_t c, ImVec2 centre, float side, float alpha) {
    const auto point = [=](float x, float y) { return ImVec2(centre.x + x * side, centre.y + y * side); };
    const int a = int(alpha * 255);
    const auto edge = IM_COL32(15, 16, 29, a);
    if (c == mode_cell) {
        list->AddRectFilled(point(-.44f, -.44f), point(.44f, .44f), IM_COL32(113, 62, 172, a), side * .14f);
        list->AddRect(point(-.44f, -.44f), point(.44f, .44f), edge, side * .14f);
        const auto white = IM_COL32(255, 255, 255, a);
        const ImVec2 path[]{point(-.16f, .26f), point(-.16f, -.24f), point(.10f, -.24f), point(.19f, -.16f),
                            point(.19f, -.05f), point(.10f, .04f), point(-.16f, .04f)};
        for (int i = 1; i < 7; ++i) list->AddLine(path[i - 1], path[i], white, side * .11f);
        list->AddLine(point(.02f, .03f), point(.20f, .26f), white, side * .11f);
        return;
    }
    const auto s = std::uint32_t(c - glyph);
    const auto rgba = ink(s);
    const auto col = IM_COL32((rgba >> 24) & 255, (rgba >> 16) & 255, (rgba >> 8) & 255, a);
    if (symbol(s) == 1) {
        const auto star = [&](float k, ImU32 fill) {
            for (float x : {-k, k})
                for (float y : {-k, k}) {
                    list->AddTriangleFilled(centre, point(x, 0), point(x * .30f, y * .30f), fill);
                    list->AddTriangleFilled(centre, point(0, y), point(x * .30f, y * .30f), fill);
                }
        };
        star(.50f, edge);
        star(.41f, col);
    } else if (symbol(s) == 2) {
        const ImVec2 path[]{point(0, -.40f), point(.14f, -.32f), point(.27f, -.11f), point(.30f, .14f), point(.20f, .32f),
                            point(0, .39f), point(-.20f, .32f), point(-.30f, .14f), point(-.27f, -.11f), point(-.14f, -.32f)};
        for (int i = 0; i < 10; ++i) list->AddLine(path[i], path[(i + 1) % 10], edge, side * .19f);
        list->AddConvexPolyFilled(path, 10, col);
        for (int i = 0; i < 4; ++i)
            list->AddLine(point(-.30f + float(i) * .15f, i % 2 ? .11f : -.01f),
                          point(-.15f + float(i) * .15f, i % 2 ? -.01f : .11f), edge, side * .08f);
    }
}

inline ImU32 name_colour(std::uint32_t s, ImU32 fallback) {
    const auto c = name_ink(s);
    return c ? IM_COL32(c >> 24, (c >> 16) & 255, (c >> 8) & 255, fallback >> IM_COL32_A_SHIFT) : fallback;
}

inline void badges(ImDrawList* list, std::uint32_t s, ImVec2 origin, float size) {
    const auto mark = [&](char32_t c) {
        draw_cell(list, c, {origin.x + size * .5f, origin.y + size * .5f}, size, 1);
        origin.x += size;
    };
    if (symbol(s)) mark(symbol_cell(s));
    if (s & randomizer) mark(mode_cell);
}

// Prefix for native ImGui rows. Do not put marks into the selectable ID or
// the account name used by actions such as whisper, remove or report.
struct Name {
    explicit Name(std::uint32_t s) {
        if (marks(s)) {
            const auto size = ImGui::GetFontSize();
            badges(ImGui::GetWindowDrawList(), s, ImGui::GetCursorScreenPos(), size);
            ImGui::Dummy({size * float(marks(s)), size});
            ImGui::SameLine(0, 2);
        }
        ImGui::PushStyleColor(ImGuiCol_Text, name_colour(s, ImGui::GetColorU32(ImGuiCol_Text)));
    }
    ~Name() { ImGui::PopStyleColor(); }
};

} // namespace dw4::game::online::look
