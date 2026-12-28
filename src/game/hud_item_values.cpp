#include "hud_item_values.hpp"
#include "hud_value_line.hpp"

#include <algorithm>
#include <cmath>

namespace dw4::game {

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
