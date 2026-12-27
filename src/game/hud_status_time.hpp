#pragma once

// The seconds left of buffs and status effects at their icons (0.4.0): the own player's, with `others` everybody's.
//
// Presentation only (hud_insert.hpp): the engine is read, never changed.
#include "game_font.hpp"
#include "hud_insert.hpp"

#include <vector>

namespace dw4::game {

// Ticks includes the current interval. Only poison repeats.
std::int64_t status_seconds(const engine::NodeTimer& timer, std::int64_t now, int ticks = 1);

class StatusTimeHud {
public:
    // The part's lines of this picture, appended to `inserts`.
    void collect(const HudContext& hud, bool others, std::vector<HudInsert>& inserts);
    // The switch went off.
    void reset() { *this = {}; }

private:
    std::array<GameTextLine, 4 * 10> lines_;
};

} // namespace dw4::game
