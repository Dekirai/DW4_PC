#pragma once

// Mods, +N and price of the shown rows in the item lists, and behind an item's name on the ground (0.4.0).
//
// Presentation only (hud_insert.hpp): the engine is read, never changed.
#include "hud_value_line.hpp"

#include <vector>

namespace dw4::game {

value_line::Columns item_values(const engine::ItemDevice& item, int sell_price, bool price_shown);

class ItemValuesHud {
public:
    // The part's lines of this picture, appended to `inserts`.
    void collect(const HudContext& hud, std::vector<HudInsert>& inserts);
    // The switch went off.
    void reset() { *this = {}; }

private:
    std::array<value_line::Cache, 16> lines_;
};

} // namespace dw4::game
