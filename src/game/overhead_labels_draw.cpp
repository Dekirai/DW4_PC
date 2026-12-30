// The overhead name tags' ImGui drawing (overhead_labels.hpp).
#include "overhead_labels.hpp"
#include "look_draw.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <numeric>

namespace dw4::game {
namespace {

ImU32 colour(float r, float g, float b, float a) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(r, g, b, std::clamp(a, 0.0f, 1.0f)));
}

// Text with a one-pixel dark outline, readable on any background.
void outlined_text(ImDrawList* list, ImFont* font, float size, ImVec2 at, ImU32 fill, float alpha, const char* text) {
    const ImU32 shadow = colour(0, 0, 0, 0.8f * alpha);
    for (const ImVec2 d : {ImVec2(-1, 0), ImVec2(1, 0), ImVec2(0, -1), ImVec2(0, 1)})
        list->AddText(font, size, ImVec2(at.x + d.x, at.y + d.y), shadow, text);
    list->AddText(font, size, at, fill, text);
}

void bar(ImDrawList* list, ImVec2 at, float width, float height, float ratio, ImU32 fill, float alpha) {
    list->AddRectFilled(at, ImVec2(at.x + width, at.y + height), colour(0.05f, 0.05f, 0.08f, 0.75f * alpha), height * 0.4f);
    if (ratio > 0.0f)
        list->AddRectFilled(at, ImVec2(at.x + width * std::clamp(ratio, 0.0f, 1.0f), at.y + height), fill, height * 0.4f);
    list->AddRect(at, ImVec2(at.x + width, at.y + height), colour(0, 0, 0, 0.9f * alpha), height * 0.4f);
}

ImU32 colour(std::array<float, 3> c, float a) { return colour(c[0], c[1], c[2], a); }

// The AFK mark (away_letters), `at` its box's bottom centre. A letter's outline
// fades ahead of it (its square), so the letter does not go out dark.
void away_mark(ImDrawList* list, ImFont* font, ImVec2 at, float scale, float alpha, double seconds) {
    for (const auto& letter : away_letters(seconds)) {
        const float seen = letter.alpha * alpha;
        if (seen <= 0.01f) continue;
        const char text[2] = {letter.letter, 0};
        const float size = letter.size * scale;
        const ImVec2 extent = font->CalcTextSizeA(size, 1e9f, 0.0f, text);
        outlined_text(list, font, size, ImVec2(at.x + letter.x * scale - extent.x * 0.5f, at.y + letter.y * scale - extent.y * 0.5f),
                      colour(0.80f, 0.92f, 1.0f, seen), seen * seen, text);
    }
}

} // namespace

void draw_label_text(ImDrawList* list, ImFont* font, float size, float x, float y, std::array<float, 3> fill, float alpha, const char* text) {
    outlined_text(list, font, size, ImVec2(x, y), colour(fill, alpha), alpha, text);
}

void draw_label_bar(ImDrawList* list, float x, float y, float width, float height, float ratio, std::array<float, 3> fill, float alpha) {
    bar(list, ImVec2(x, y), width, height, ratio, colour(fill, alpha), alpha);
}

void draw_overhead_labels(ImDrawList* list, const std::vector<OverheadLabel>& labels, const LabelView& view, const LabelRule& rule,
                          int players, float scale, bool numbers, ImFont* font, double seconds, LabelStacking* stacking) {
    if (!list) return;
    if (!font) font = ImGui::GetFont();
    const float text_size = 17.0f * scale;
    const float small_size = 13.0f * scale;
    const float bar_width = 70.0f * scale;
    const float hp_height = std::max(3.0f, 6.0f * scale), mp_height = std::max(2.0f, 4.0f * scale);
    const float stripe = std::max(3.0f, 4.0f * scale); // the player colour's mark before the name
    auto texts = [&](const OverheadLabel& label, char (&level)[24]) {
        std::snprintf(level, sizeof level, "  %s", level_label(label.level, label.own_level).c_str());
        return std::make_pair(font->CalcTextSizeA(text_size, 1e9f, 0.0f, label.name.c_str()), font->CalcTextSizeA(small_size, 1e9f, 0.0f, level));
    };
    // The box: the name line over the two bars. Reserve the actual number
    // extents separately for enemies so the bars stay centred on the player.
    // A note (seamless co-op: "Kim is in the menu") goes on its own line above.
    auto note_size = [&](const OverheadLabel& label) {
        return label.note.empty() ? ImVec2(0, 0) : font->CalcTextSizeA(small_size, 1e9f, 0.0f, label.note.c_str());
    };
    const float enemy_size = std::max(15.0f, 21.0f * scale);
    const float enemy_bar = std::max(5.0f, 8.0f * scale);
    const auto boxes = layout_overhead_labels(labels, view, rule, players, [&](const OverheadLabel& label) {
        if (label.enemy) {
            const auto extent = font->CalcTextSizeA(enemy_size, 1e9f, 0.0f, label.name.c_str());
            return std::make_pair(std::max(90.0f * scale, extent.x + 6.0f), extent.y + enemy_bar + 2.0f);
        }
        char level[24];
        const auto [name_size, level_size] = texts(label, level);
        const float name_width = name_size.x + level_size.x + float(online::look::marks(label.style)) * text_size + (label.slot >= 0 ? stripe + 3.0f * scale : 0.0f);
        const ImVec2 note = note_size(label);
        const float note_height = label.note.empty() ? 0.0f : note.y + 1.0f * scale;
        return std::make_pair(std::max({bar_width, name_width, note.x}), note_height + name_size.y + 2.0f * scale + hp_height + 1.0f + mp_height);
    }, {kAwayMarkWidth * scale, kAwayMarkHeight * scale}, stacking, [&](const OverheadLabel& label) {
        if (!numbers) return std::pair<float, float>{};
        const auto width = [&](int value, int limit) {
            char text[48];
            std::snprintf(text, sizeof text, "%d/%d", value, limit);
            return font->CalcTextSizeA(small_size, 1e9f, 0.0f, text).x;
        };
        const float digits = std::max(width(label.hp, label.max_hp), width(label.mp, label.max_mp));
        return std::make_pair(bar_width * 0.5f + 4.0f * scale + digits + 2.0f,
                              std::max(0.0f, small_size - mp_height - 2.0f * scale));
    });
    // Farthest first, so the nearer tags are drawn over the farther ones.
    std::vector<std::size_t> order(labels.size());
    std::iota(order.begin(), order.end(), std::size_t(0));
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return boxes[a].y < boxes[b].y; });
    for (const std::size_t i : order) {
        const auto& box = boxes[i];
        if (!box.shown) continue;
        const auto& label = labels[i];
        const float alpha = box.alpha;
        const float centre = box.x + box.width * 0.5f;
        // A tag or a mark moved up off its player: a thin line down to the head.
        const float bottom = box.y + box.height;
        if (box.anchor_y - bottom > 4.0f * scale)
            list->AddLine(ImVec2(centre, bottom + 1.0f), ImVec2(box.anchor_x, box.anchor_y), colour(1, 1, 1, 0.45f * alpha), std::max(1.0f, scale));
        if (box.mark_height > 0.0f) away_mark(list, font, ImVec2(centre, box.y + box.mark_height), scale, alpha, seconds);
        if (!box.tag) continue;
        if (label.enemy) {
            const auto extent = font->CalcTextSizeA(enemy_size, 1e9f, 0.0f, label.name.c_str());
            outlined_text(list, font, enemy_size, ImVec2(centre - extent.x * 0.5f, box.y), colour(1, 1, 1, alpha), alpha, label.name.c_str());
            const float hp = std::clamp(float(label.hp) / float(label.max_hp), 0.0f, 1.0f);
            bar(list, ImVec2(box.x, bottom - enemy_bar), box.width, enemy_bar, hp, colour(1.0f, 0.23f, 0.18f, alpha), alpha);
            continue;
        }
        const float x = centre - bar_width * 0.5f;
        float y = bottom - hp_height - 1.0f - mp_height;
        const float hp_ratio = label.max_hp > 0 ? float(label.hp) / float(label.max_hp) : 0.0f;
        const float mp_ratio = label.max_mp > 0 ? float(label.mp) / float(label.max_mp) : 0.0f;
        bar(list, ImVec2(x, y), bar_width, hp_height, hp_ratio, colour(label_hp_colour(hp_ratio), alpha), alpha);
        bar(list, ImVec2(x, y + hp_height + 1.0f), bar_width, mp_height, mp_ratio, colour(0.30f, 0.55f, 1.0f, alpha), alpha);
        if (numbers) {
            char text[48];
            std::snprintf(text, sizeof text, "%d/%d", label.hp, label.max_hp);
            outlined_text(list, font, small_size, ImVec2(x + bar_width + 4.0f * scale, y - 3.0f * scale), colour(1, 1, 1, alpha), alpha,
                          text);
            std::snprintf(text, sizeof text, "%d/%d", label.mp, label.max_mp);
            outlined_text(list, font, small_size, ImVec2(x + bar_width + 4.0f * scale, y + hp_height - 2.0f * scale),
                          colour(0.75f, 0.85f, 1.0f, alpha), alpha, text);
        }
        // "Name  Lv 23", centred over the bars, a local player's colour mark first.
        char level[24];
        const auto [name_size, level_size] = texts(label, level);
        const float mark = label.slot >= 0 ? stripe + 3.0f * scale : 0.0f;
        const float total = mark + name_size.x + level_size.x + float(online::look::marks(label.style)) * text_size;
        y = box.y + box.mark_height;
        if (!label.note.empty()) {
            const ImVec2 note = note_size(label);
            outlined_text(list, font, small_size, ImVec2(centre - note.x * 0.5f, y), colour(0.75f, 0.95f, 1.0f, alpha), alpha, label.note.c_str());
            y += note.y + 1.0f * scale;
        }
        float tx = centre - total * 0.5f;
        if (label.slot >= 0) {
            const float top = y + name_size.y * 0.2f, low = y + name_size.y * 0.85f;
            list->AddRectFilled(ImVec2(tx - 1.0f, top - 1.0f), ImVec2(tx + stripe + 1.0f, low + 1.0f), colour(0, 0, 0, 0.8f * alpha), 1.0f);
            list->AddRectFilled(ImVec2(tx, top), ImVec2(tx + stripe, low), colour(label_slot_colour(label.slot), alpha), 1.0f);
            tx += mark;
        }
        const auto [red, green, blue] = label_name_colour(label);
        outlined_text(list, font, text_size, ImVec2(tx, y), colour(red, green, blue, alpha), alpha, label.name.c_str());
        tx += name_size.x;
        const auto mark_cell = [&](char32_t c) {
            online::look::draw_cell(list, c, {tx + text_size * .5f, y + name_size.y * .5f}, text_size, alpha);
            tx += text_size;
        };
        if (online::look::symbol(label.style)) mark_cell(online::look::symbol_cell(label.style));
        if (label.style & online::look::randomizer) mark_cell(online::look::mode_cell);
        outlined_text(list, font, small_size, ImVec2(tx, y + name_size.y - level_size.y), colour(0.8f, 0.9f, 1.0f, alpha), alpha,
                      level);
    }
}

} // namespace dw4::game
