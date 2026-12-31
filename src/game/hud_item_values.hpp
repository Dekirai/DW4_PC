#pragma once

// The sale price belongs to the selected item's description. A dropped
// item's Mod count is drawn separately beside its own name in the field.
#include "game_font.hpp"
#include "hud_insert.hpp"

namespace dw4::game {

// Empty for an unidentified drop, a type without sockets or a filtered count.
std::u16string drop_mod_label(const engine::ItemDevice& device, int minimum);

class DropModsHud {
public:
    void collect(const HudContext& hud, int minimum, std::vector<HudInsert>& inserts);
    void reset() { for (auto& line : counts_) line.clear(); }

private:
    std::array<GameTextLine, 4> counts_; // one pickup label per player
};

class ItemValuesHud {
public:
    void collect(const HudContext& hud, std::vector<HudInsert>& inserts);
    void reset() { price_.clear(); }

private:
    GameTextLine price_;
};

} // namespace dw4::game
