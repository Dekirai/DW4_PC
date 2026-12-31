#include "hud_item_values.hpp"
#include "hud_value_line.hpp"

#include <algorithm>
#include <cmath>

namespace dw4::game {

std::u16string drop_mod_label(const engine::ItemDevice& device, int minimum) {
    // Same two types and unknown records as the folder's Mods line.
    if (minimum < 0 || device.rank < minimum || device.rank > 5 || device.record < 0) return {};
    if (!((device.type == 0 && device.record != 276) || (device.type == 1 && device.record != 31))) return {};
    return {u'(', char16_t(u'0' + device.rank), u')'};
}

void DropModsHud::collect(const HudContext& hud, int minimum, std::vector<HudInsert>& inserts) {
    if (minimum < 0) return;
    const auto* models = hud.engine.get<engine::ModelCtrlManager>();
    if (!models || !models->has_item_label()) return;

    // Match the owner of the actual pickup prompt, including when several
    // drops overlap. Online the picture already excludes other players' lines.
    std::array<std::u16string, 4> labels;
    bool any = false;
    for (const auto& ram : models->rams()) {
        if (ram->item_label < 0 || ram->item_label >= int(labels.size()) || !ram->generated ||
            (ram->item_table != 3 && ram->item_table != 4)) continue;
        auto& label = labels[std::size_t(ram->item_label)];
        label = drop_mod_label(ram->item_device, minimum);
        any |= !label.empty();
    }
    if (!any) return;

    value_line::names(hud, [&](const auto& name, const auto& font, const auto& line) {
        if (line.layer != "ITNAMEFONT" || line.name.size() != 6 || !line.name.starts_with("font0")) return;
        const auto slot = std::size_t(line.name.back() - '0');
        if (slot >= labels.size() || labels[slot].empty() || name.geometry->positions.empty()) return;
        const auto& label = labels[slot];
        if (missing_glyph(font, label)) return;
        // Measure the translated name where it stands. Keep the name's
        // original size and colour, including the blink of its quality tier.
        const auto& glyphs = counts_[slot].get(font, label);
        const float h = font.line_height > 0 ? font.line_height : 0.28f;
        const float x = value_line::ink_width(*name.geometry) + 0.17f * h;
        const auto tint = minimum > 0 ? engine::Vec4f{1, 0.83f, 0.28f, 1} : engine::Vec4f{0.78f, 0.95f, 1, 1};
        auto out = panel_text(name, glyphs, font, x, 0.05f * h, 0.9f, tint, 0x4D4F4400ULL + slot);
        inserts.push_back({name.node, std::move(out)});
    });
}

void ItemValuesHud::collect(const HudContext& hud, std::vector<HudInsert>& inserts) {
    const auto* windows = hud.engine.get<engine::SubWindowManager>();
    const auto device = windows ? windows->described_device(hud.engine, hud.engine.view_slot()) : std::nullopt;
    const auto* db = hud.engine.get<engine::DatabaseManager>();
    if (!device || !db) return;
    const int bits = engine::device_price(*db, *device, false);
    // A starting weapon can actually be sold for zero (quick_menus::quote).
    if (bits < 0 || (bits == 0 && (device->type != 0 || db->number("weapon", device->record, "ISHAKAI").value_or(1) != 0))) return;
    const auto amount = std::to_string(bits) + " B";
    const std::u16string label(amount.begin(), amount.end());
    bool placed = false;
    value_line::names(hud, [&](const auto& anchor, const auto& font, const auto& line) {
        if (placed || line.layer != "STWINFONT29" || line.name != "font000" || missing_glyph(font, label)) return;
        const auto& glyphs = anchor.geometry->positions;
        const float h = font.line_height;
        if (glyphs.size() < 4 || !(h > 0) || !(line.max_width > 0)) return;

        // Work in the translated description's own coordinates. Its last line
        // may already include a Mods count, the player's skill or a form name.
        const auto& price = price_.get(font, label);
        const float x = line.max_width - value_line::ink_width(price) - 0.15f * h;
        const float y = std::round((glyphs.back().y - glyphs[3].y) / h) * h;
        const float bottom = glyphs[3].y + y;
        const float limit = x - 0.5f * h;
        if (limit < 0) return;
        for (std::size_t i = 3; i < glyphs.size(); i += 4)
            if (std::abs(glyphs[i].y - bottom) < h * 0.5f && glyphs[i - 2].x > limit) return;
        for (const auto& added : inserts) {
            if (added.anchor != anchor.node || !added.item.geometry) continue;
            engine::Mat4 inverse;
            if (!engine::invert(anchor.model, inverse)) return;
            const auto local = added.item.model * inverse;
            for (const auto& point : added.item.geometry->positions) {
                const auto p = engine::transform_point(point, local);
                if (p.y < bottom + h && p.y >= bottom - 0.01f * h && p.x > limit) return;
            }
        }
        auto out = panel_text(anchor, price, font, x, y, 1.0f, {1, 0.88f, 0.55f, 1}, 0x56414C5500ULL);
        inserts.push_back({anchor.node, std::move(out)});
        placed = true;
    });
}
} // namespace dw4::game
