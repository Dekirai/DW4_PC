#pragma once

// "Area changes: Go at once" (0.4.0, F1 > General > Play): the host presses A
// on the own player's pad while his exit question stands on Yes, so the other
// machines see an ordinary answer. The caller asks once a step for each player
// of this machine, before the pad goes anywhere.
#include "dw4/engine/engine.hpp"

#include <array>
#include <cstdint>

namespace dw4::game {

class ExitAnswer {
public:
    // The buttons to add to the pad of the player in `slot` for the step about to run.
    // (Empty until the picture's and pad's lane: A at the plain question of an exit.)
    std::uint32_t step(engine::Engine&, int /*slot*/) { return 0; }
    // Another engine took over (a loaded state, a session's start or end).
    void clear() { *this = {}; }
};

} // namespace dw4::game
