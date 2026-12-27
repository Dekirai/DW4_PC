#include "hud_item_values.hpp"

namespace dw4::game {

value_line::Columns item_values(const engine::ItemDevice& item, int sell_price, bool price_shown) {
    constexpr int unknown[] = {276, 31, 44, 185};
    if (item.type < 0 || item.type > 3 || item.record < 0 || item.record == unknown[item.type]) return {};
    value_line::Columns columns;
    if (item.type <= 1) columns[0] = "M" + std::to_string(item.rank);
    if (item.type <= 2) columns[1] = "+" + std::to_string(item.value);
    if (!price_shown) columns[2] = std::to_string(sell_price) + "B";
    return columns;
}

void ItemValuesHud::collect(const HudContext& hud, std::vector<HudInsert>& inserts) {
    const auto* db = hud.engine.get<engine::DatabaseManager>();
    if (!db) return;
    std::vector<engine::SubWindowManager::ShownDevice> rows;
    if (const auto* windows = hud.engine.get<engine::SubWindowManager>())
        rows = windows->shown_devices(hud.engine, hud.engine.view_slot());
    if (const auto* models = hud.engine.get<engine::ModelCtrlManager>())
        for (const auto& ram : models->rams()) {
            if (!ram || !ram->generated || ram->item_label < 0 || ram->item_label > 3 || ram->item_table < 3 || ram->item_table > 6)
                continue;
            rows.push_back({"ITNAMEFONT", "font0" + std::to_string(ram->item_label), ram->item_device});
        }
    if (rows.empty()) return;
    std::size_t used = 0;
    value_line::names(hud, [&](const auto& anchor, const auto& font, const auto& line) {
        if (used == lines_.size()) return;
        for (const auto& row : rows) {
            if (line.layer != row.layer || line.name != row.line) continue;
            const auto columns = item_values(row.item, engine::device_price(*db, row.item, false), row.price_shown);
            value_line::append(anchor, font, columns, {1.4f, 2.4f, 3.4f}, line.max_width, line.layer == "ITNAMEFONT",
                               lines_[used], 0x56414C5500ULL + used * 3, inserts);
            ++used;
            break;
        }
    });
}
} // namespace dw4::game
