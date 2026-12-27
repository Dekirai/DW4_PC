#pragma once

// Current and highest value of the technique skills and the chance to rise per hit on the Techniques page (0.4.0, engine::fight::skill_up_chance).
//
// Presentation only (hud_insert.hpp): the engine is read, never changed.
#include "hud_value_line.hpp"

#include <vector>

namespace dw4::game {

value_line::Columns technique_values(int current, int limit, int normal, int critical);

class TechniqueHud {
public:
    // The part's lines of this picture, appended to `inserts`.
    void collect(const HudContext& hud, std::vector<HudInsert>& inserts);
    // The switch went off.
    void reset() { *this = {}; }

private:
    std::array<value_line::Cache, 9> lines_;
};

} // namespace dw4::game
