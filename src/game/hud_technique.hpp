#pragma once

// Current and highest value of the technique skills and the chance to rise per hit on the Techniques page (0.4.0, engine::fight::skill_up_chance).
//
// Presentation only (hud_insert.hpp): the engine is read, never changed.
#include "hud_insert.hpp"

#include <vector>

namespace dw4::game {

class TechniqueHud {
public:
    // The part's lines of this picture, appended to `inserts`.
    void collect(const HudContext& hud, std::vector<HudInsert>& inserts);
    // The switch went off.
    void reset() { *this = {}; }
};

} // namespace dw4::game
