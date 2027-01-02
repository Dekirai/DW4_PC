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
    const auto [id, rgba] = badge(c);
    const auto col = IM_COL32((rgba >> 24) & 255, (rgba >> 16) & 255, (rgba >> 8) & 255, a);
    if (id == 1) {
        const auto star = [&](float k, ImU32 fill) {
            for (float x : {-k, k})
                for (float y : {-k, k}) {
                    list->AddTriangleFilled(centre, point(x, 0), point(x * .30f, y * .30f), fill);
                    list->AddTriangleFilled(centre, point(0, y), point(x * .30f, y * .30f), fill);
                }
        };
        star(.50f, edge);
        star(.41f, col);
    } else if (id == 2) {
        const ImVec2 path[]{point(0, -.40f), point(.14f, -.32f), point(.27f, -.11f), point(.30f, .14f), point(.20f, .32f),
                            point(0, .39f), point(-.20f, .32f), point(-.30f, .14f), point(-.27f, -.11f), point(-.14f, -.32f)};
        for (int i = 0; i < 10; ++i) list->AddLine(path[i], path[(i + 1) % 10], edge, side * .19f);
        list->AddConvexPolyFilled(path, 10, col);
        for (int i = 0; i < 4; ++i)
            list->AddLine(point(-.30f + float(i) * .15f, i % 2 ? .11f : -.01f),
                          point(-.15f + float(i) * .15f, i % 2 ? -.01f : .11f), edge, side * .08f);
    } else if (id == 3) {
        // Three points, a broad band and one inset jewel, even at chat size.
        const auto crown = [&](float k, ImU32 fill) {
            const auto v = [&](float x, float y) { return point(x * k, y * k); };
            list->AddTriangleFilled(v(-.50f, -.34f), v(0, .04f), v(-.36f, .29f), fill);
            list->AddTriangleFilled(v(.50f, -.34f), v(.36f, .29f), v(0, .04f), fill);
            list->AddTriangleFilled(v(0, -.49f), v(.32f, .19f), v(-.32f, .19f), fill);
            list->AddQuadFilled(v(-.41f, .02f), v(.41f, .02f), v(.34f, .38f), v(-.34f, .38f), fill);
        };
        crown(1, edge);
        crown(.79f, col);
        list->AddLine(point(-.30f, .16f), point(.30f, .16f), edge, side * .07f);
        list->AddQuadFilled(point(0, -.16f), point(.10f, -.02f), point(0, .12f), point(-.10f, -.02f), IM_COL32(255, 255, 235, a));
    } else if (id == 4) {
        // Mirror the swept feathers, retaining clockwise winding for ImGui.
        for (const float sign : {-1.0f, 1.0f}) {
            const auto feather = [&](float tip, float y, float root, float width, ImU32 fill) {
                const auto top = point(.04f * sign, root);
                const auto outer = point(tip * sign, y);
                const auto end = point((tip - .12f) * sign, y + width);
                const auto bottom = point(.04f * sign, root + width);
                if (sign > 0) list->AddQuadFilled(top, outer, end, bottom, fill);
                else list->AddQuadFilled(bottom, end, outer, top, fill);
            };
            feather(.50f, -.45f, -.13f, .31f, edge);
            feather(.46f, -.14f, .06f, .30f, edge);
            feather(.45f, -.36f, -.063f, .17f, col);
            feather(.37f, -.055f, .16f, .13f, col);
        }
        list->AddQuadFilled(point(0, -.17f), point(.16f, .13f), point(0, .47f), point(-.16f, .13f), edge);
        list->AddQuadFilled(point(0, -.03f), point(.08f, .13f), point(0, .33f), point(-.08f, .13f), IM_COL32(237, 250, 255, a));
    } else if (id == 5) {
        const auto core = point(-.14f, .14f);
        for (const float spread : {-.13f, .13f}) {
            const auto tip = point(.42f + spread * .5f, -.42f + spread * .5f);
            list->AddLine(core, tip, edge, side * .20f);
            list->AddLine(core, tip, col, side * .09f);
        }
        list->AddCircleFilled(core, .34f * side, edge);
        list->AddCircleFilled(core, .26f * side, col);
        list->AddCircleFilled(core, .12f * side, IM_COL32(244, 252, 255, a));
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
