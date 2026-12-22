// The arrows to team mates: the drawing (ImGui; team_arrows.hpp).
#include "team_arrows.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace dw4::game {
namespace {

constexpr float kAlpha = 0.95f;
// A defeated member's mark: once down to this share and back in kPulse seconds.
constexpr float kPulseLow = 0.5f;
constexpr double kPulse = 1.2;

// An arrow round (x, y) within `radius`, its tip along (dx, dy), with a dark
// edge of `edge` inside the radius.
void arrow(ImDrawList* list, float x, float y, float dx, float dy, float radius, float edge, std::array<float, 3> fill, float alpha) {
    const auto shape = [&](float r, ImU32 colour) {
        const auto at = [&](float along, float across) {
            return ImVec2(x + (dx * along - dy * across) * r, y + (dy * along + dx * across) * r);
        };
        // (Clockwise on the screen, as ImGui's smooth edges want it.)
        const ImVec2 points[] = {at(1.0f, 0.0f), at(-0.62f, 0.78f), at(-0.25f, 0.0f), at(-0.62f, -0.78f)};
        list->AddConcavePolyFilled(points, 4, colour);
    };
    shape(radius, ImGui::ColorConvertFloat4ToU32(ImVec4(0, 0, 0, 0.8f * alpha)));
    shape(std::max(radius - edge, 1.0f), ImGui::ColorConvertFloat4ToU32(ImVec4(fill[0], fill[1], fill[2], alpha)));
}

std::string hp_text(const TeamMark& mark) {
    char text[32];
    std::snprintf(text, sizeof text, "%d/%d", mark.hp, mark.max_hp);
    return text;
}

} // namespace

void TeamArrows::draw(ImDrawList* list, const Input& input) {
    if (!list || !input.view) return;
    ImFont* font = input.font ? input.font : ImGui::GetFont();
    const float scale = std::max(input.scale, 0.25f);
    // Smaller than the name tags (17 and 13, a bar of 70): a mark is a hint.
    const float name_size = 15.0f * scale, number_size = 12.0f * scale;
    const float bar_width = 48.0f * scale, bar_height = std::max(3.0f, 5.0f * scale);
    const float line_gap = 2.0f * scale, gap = 3.0f * scale;
    const float arrow_size = 18.0f * scale, margin = 4.0f * scale; // (the margin: to the picture's border)
    const float ring = margin + arrow_size + gap;                  // round the text on every side
    const auto extent = [&](float size, const std::string& text) { return font->CalcTextSizeA(size, 1e9f, 0.0f, text.c_str()); };
    // The lower line: the bar, with the tags' numbers beside it when they show.
    const auto lower_width = [&](const TeamMark& mark) {
        return bar_width + (input.numbers ? gap + extent(number_size, hp_text(mark)).x : 0.0f);
    };
    const float name_height = extent(name_size, "A").y;
    const float lower_height = input.numbers ? std::max(bar_height, extent(number_size, "0").y) : bar_height;
    const float text_height = name_height + line_gap + lower_height;

    Sizes sizes;
    sizes.width = [&](const TeamMark& mark) { return std::max(extent(name_size, mark.name).x, lower_width(mark)) + 2.0f * ring; };
    sizes.height = text_height + 2.0f * ring;
    sizes.arrow = {arrow_size + 2.0f * margin, arrow_size + 2.0f * margin};
    sizes.lift = text_height * 0.5f; // (the text's foot at the member's point, as the name tag's)
    const Placing placing = place(input, sizes);

    const double phase = std::fmod(input.now, kPulse) / kPulse;
    const float pulse = kPulseLow + (1.0f - kPulseLow) * (0.5f + 0.5f * float(std::cos(phase * 2.0 * 3.14159265358979)));
    for (std::size_t i = 0; i < placing.placed.size(); ++i) {
        const auto& placed = placing.placed[i];
        if (placed.size == MarkSize::none) continue;
        const TeamMark& mark = placing.marks[placed.mark];
        const float alpha = kAlpha * placing.alpha[i] * (mark.defeated ? pulse : 1.0f);
        if (alpha <= 0.01f) continue;
        const float x = placed.at.x, y = placed.at.y;
        float arrow_x = x, arrow_y = y;
        if (placed.size == MarkSize::full) {
            const float text_width = placed.box.width() - 2.0f * ring;
            const float top = y - text_height * 0.5f;
            draw_label_text(list, font, name_size, x - extent(name_size, mark.name).x * 0.5f, top, mark.name_colour, alpha, mark.name.c_str());
            const float lower_x = x - lower_width(mark) * 0.5f, lower_y = top + name_height + line_gap;
            const float ratio = mark.max_hp > 0 ? float(mark.hp) / float(mark.max_hp) : 0.0f;
            draw_label_bar(list, lower_x, lower_y + (lower_height - bar_height) * 0.5f, bar_width, bar_height, ratio, label_hp_colour(ratio), alpha);
            if (input.numbers) draw_label_text(list, font, number_size, lower_x + bar_width + gap, lower_y, {1, 1, 1}, alpha, hp_text(mark).c_str());
            // The arrow runs round the text on a rectangle.
            const float reach_x = text_width * 0.5f + gap + arrow_size * 0.5f, reach_y = text_height * 0.5f + gap + arrow_size * 0.5f;
            const float across = std::fabs(placed.at.dx), down = std::fabs(placed.at.dy);
            const float reach = std::min(across > 1e-4f ? reach_x / across : 1e9f, down > 1e-4f ? reach_y / down : 1e9f);
            arrow_x += placed.at.dx * reach;
            arrow_y += placed.at.dy * reach;
        }
        // The player's own colour in a stage group (its HUD ring's), a lobby
        // figure's name colour.
        if (placed.at.outside)
            arrow(list, arrow_x, arrow_y, placed.at.dx, placed.at.dy, arrow_size * 0.5f, std::max(1.0f, 1.5f * scale),
                  mark.slot >= 0 ? label_slot_colour(mark.slot) : mark.name_colour, alpha);
    }
}

} // namespace dw4::game
