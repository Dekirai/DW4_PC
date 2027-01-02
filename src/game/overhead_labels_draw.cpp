// The overhead name tags' ImGui drawing (overhead_labels.hpp).
#include "overhead_labels.hpp"
#include "look_draw.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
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

// A head strap, cyan shell and dark visor with two lens highlights. Keep
// the outline inside the cell even when the name is against a split edge.
void headset(ImDrawList* list, ImVec2 centre, float side, float alpha) {
    const auto at = [&](float x, float y) { return ImVec2(centre.x + side * x, centre.y + side * y); };
    const auto dark = colour(.03f, .07f, .16f, alpha);
    const auto light = colour(.58f, .97f, 1.f, alpha);
    list->AddRectFilled(at(-.60f, -.15f), at(.60f, .19f), dark, side * .06f);
    list->AddRectFilled(at(-.34f, -.44f), at(.34f, .02f), dark, side * .16f);
    list->AddRectFilled(at(-.25f, -.35f), at(.25f, .02f), light, side * .10f);
    list->AddRectFilled(at(-.54f, -.30f), at(.54f, .39f), dark, side * .18f);
    list->AddRectFilled(at(-.47f, -.23f), at(.47f, .32f), light, side * .13f);
    list->AddRectFilled(at(-.39f, -.15f), at(.39f, .23f), dark, side * .12f);
    list->AddTriangleFilled(at(-.14f, .34f), at(0, .14f), at(.14f, .34f), dark);
    for (const float x : {-.21f, .21f})
        list->AddCircleFilled(at(x, .03f), side * .10f, colour(.15f, .79f, 1.f, alpha), 10);
}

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

void draw_battle_marks(ImDrawList* list, const LabelView& view, const std::vector<BattleMark>& marks) {
    if (!list || marks.empty() || view.wide_height <= 0 || view.wide_width <= 0) return;
    const ImVec2 min_corner(view.wide_x / view.scale_x, (view.window_height - view.wide_y - view.wide_height) / view.scale_y);
    list->PushClipRect(min_corner, {min_corner.x + view.wide_width / view.scale_x, min_corner.y + view.wide_height / view.scale_y}, true);
    const float weight = std::clamp(view.wide_height / view.scale_y / 560.f, 1.f, 3.f);
    for (const auto& mark : marks) {
        const auto& at = mark.origin;
        const bool plate = mark.kind == BattleMark::guard;
        const auto ink = plate ? IM_COL32(94, 225, 255, 215) : colour(1.f, .76f - mark.progress * .37f, .17f, .94f);
        const auto fill = colour(1.f, .22f, .06f, .10f + .18f * mark.progress);
        // Let the viewport clip a mark even when the centre is just off
        // screen. In third person one end can be well outside the frustum.
        const auto point = [&](float dx, float dz) { return project_label({at.x + dx, at.y + .5f, at.z + dz}, view, 1.f); };
        const auto shade = [&](const auto& a, const auto& b, const auto& c) {
            if (!a || !b || !c || a->distance > 650 || b->distance > 650 || c->distance > 650) return;
            list->AddTriangleFilled({a->x, a->y}, {b->x, b->y}, {c->x, c->y}, fill);
        };
        auto line = [&](const auto& a, const auto& b, float width) {
            if (!a || !b || a->distance > 650 || b->distance > 650) return;
            const ImVec2 p(a->x, a->y), q(b->x, b->y);
            list->AddLine(p, q, IM_COL32(12, 14, 35, 155), (width + 1.6f) * weight);
            list->AddLine(p, q, ink, width * weight);
        };
        // A cyan segmented plate faces each protected flank. A broken
        // side is an open gap, independent of the HP label's visibility.
        if (plate) {
            const auto wing = [&](float angle) {
                const float f = 13.f * std::cos(angle), s = 13.f * std::sin(angle);
                return point(mark.axis.x * f - mark.axis.z * s, mark.axis.z * f + mark.axis.x * s);
            };
            for (int i = -8; i < 8; ++i)
                line(wing(.135f * float(i)), wing(.135f * float(i) + .11f), 2.4f);
            continue;
        }
        // Fill the dangerous footprint with a single gradual tint as it
        // charges. Keep the centre of a ring open. Disable AA on internal
        // triangle edges to avoid visible seams between touching sectors.
        const auto flags = list->Flags;
        list->Flags &= ~ImDrawListFlags_AntiAliasedFill;
        if (mark.kind == BattleMark::cross) {
            const auto strip = [&](float x1, float z1, float x2, float z2) {
                auto a = point(x1, z1), b = point(x2, z1), c = point(x2, z2), d = point(x1, z2);
                shade(a, b, c);
                shade(a, c, d);
            };
            strip(-7, -7, 7, 7);
            for (const float side : {-1.f, 1.f}) {
                // Subdivide the four arms so a near-plane crossing at the
                // tip doesn't hide the part still in front of the camera.
                for (int i = 0; i < 4; ++i) {
                    constexpr float step = (60.f - 7.f) / 4.f;
                    const float from = (7.f + float(i) * step) * side, to = from + step * side;
                    strip(-7, from, 7, to);
                    strip(from, -7, to, 7);
                    for (const float edge : {-7.f, 7.f}) {
                        line(point(edge, from), point(edge, to), 1.6f);
                        line(point(from, edge), point(to, edge), 1.6f);
                    }
                }
                line(point(-7, 60 * side), point(7, 60 * side), 1.6f);
                line(point(60 * side, -7), point(60 * side, 7), 1.6f);
            }
            list->Flags = flags;
            continue;
        }
        const float outer = mark.kind == BattleMark::ring ? 64.f : mark.kind == BattleMark::pulse ? 28.f : 19.f;
        const float inner = mark.kind == BattleMark::ring ? 20.f : 0.f;
        auto prev = point(outer, 0), inside = point(inner, 0);
        for (int i = 1; i <= 56; ++i) {
            const float a = float(i) * (6.2831853f / 56.f);
            const float x = std::cos(a), z = std::sin(a);
            auto next = point(outer * x, outer * z), next_inside = point(inner * x, inner * z);
            shade(prev, next, inside);
            if (inner > 0) {
                shade(next, next_inside, inside);
                line(inside, next_inside, 1.6f);
            }
            line(prev, next, 1.6f);
            prev = next;
            inside = next_inside;
        }
        list->Flags = flags;
    }
    list->PopClipRect();
}

void draw_overhead_labels(ImDrawList* list, const std::vector<OverheadLabel>& labels, const LabelView& view, const LabelRule& rule,
                          int players, float scale, bool numbers, ImFont* font, double seconds, LabelStacking* stacking) {
    if (!list || view.wide_height <= 0 || view.wide_width <= 0 || view.scale_x <= 0 || view.scale_y <= 0) return;
    const ImVec2 corner(view.wide_x / view.scale_x, (view.window_height - view.wide_y - view.wide_height) / view.scale_y);
    list->PushClipRect(corner, {corner.x + view.wide_width / view.scale_x, corner.y + view.wide_height / view.scale_y}, true);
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
    const float trait_size = std::max(14.f, 16.f * scale);
    auto note_size = [&](const OverheadLabel& label) {
        return label.note.empty() ? ImVec2(0, 0) : font->CalcTextSizeA(label.enemy ? trait_size : small_size, 1e9f, 0.0f, label.note.c_str());
    };
    const float enemy_size = std::max(15.0f, 21.0f * scale);
    const float enemy_bar = std::max(5.0f, 8.0f * scale);
    const auto boxes = layout_overhead_labels(labels, view, rule, players, [&](const OverheadLabel& label) {
        if (label.enemy) {
            const auto extent = font->CalcTextSizeA(enemy_size, 1e9f, 0.0f, label.name.c_str());
            const auto note = note_size(label);
            return std::make_pair(std::max(90.0f * scale, std::max(extent.x, note.x) + 6.0f), note.y + extent.y + enemy_bar + 2.0f);
        }
        char level[24];
        const auto [name_size, level_size] = texts(label, level);
        const float name_width = name_size.x + level_size.x + label_badge_width(label, text_size) + (label.slot >= 0 ? stripe + 3.0f * scale : 0.0f);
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
            const auto note = note_size(label);
            if (!label.note.empty())
                outlined_text(list, font, trait_size, ImVec2(centre - note.x * .5f, box.y), colour(1, .84f, .42f, alpha), alpha, label.note.c_str());
            outlined_text(list, font, enemy_size, ImVec2(centre - extent.x * 0.5f, box.y + note.y), colour(1, 1, 1, alpha), alpha, label.name.c_str());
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
        const float total = mark + name_size.x + level_size.x + label_badge_width(label, text_size);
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
        if (label.vr) {
            const float width = kVrTagWidth * text_size;
            headset(list, {tx + width * .5f, y + name_size.y * .5f}, text_size, alpha);
            tx += width;
        }
        const auto mark_cell = [&](char32_t c) {
            online::look::draw_cell(list, c, {tx + text_size * .5f, y + name_size.y * .5f}, text_size, alpha);
            tx += text_size;
        };
        if (online::look::symbol(label.style)) mark_cell(online::look::symbol_cell(label.style));
        if (label.style & online::look::randomizer) mark_cell(online::look::mode_cell);
        outlined_text(list, font, small_size, ImVec2(tx, y + name_size.y - level_size.y), colour(0.8f, 0.9f, 1.0f, alpha), alpha,
                      level);
    }
    list->PopClipRect();
}

} // namespace dw4::game
