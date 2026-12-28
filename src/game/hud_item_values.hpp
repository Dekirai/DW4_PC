#pragma once

// A sale price on the selected item's description. The game keeps the entire
// name field for the name, including in shops and on the ground.
#include "game_font.hpp"
#include "hud_insert.hpp"

namespace dw4::game {

class ItemValuesHud {
public:
    void collect(const HudContext& hud, std::vector<HudInsert>& inserts);
    void reset() { price_.clear(); }

private:
    GameTextLine price_;
};

} // namespace dw4::game
