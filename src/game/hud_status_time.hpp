#pragma once

// The seconds left of buffs and status effects at their icons (0.4.0): the own player's, with `others` everybody's.
//
// Presentation only (hud_insert.hpp): the engine is read, never changed.
#include "hud_insert.hpp"

#include <vector>

namespace dw4::game {

class StatusTimeHud {
public:
    // The part's lines of this picture, appended to `inserts`.
    void collect(const HudContext& hud, bool others, std::vector<HudInsert>& inserts);
    // The switch went off.
    void reset() { *this = {}; }
};

} // namespace dw4::game
