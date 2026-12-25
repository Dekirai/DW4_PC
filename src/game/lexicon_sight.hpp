#pragma once

// Which kinds of the Digimon Lexicon stand in the picture now: read from the
// engine after a step, outside the simulation, as the minimap reads its dots
// (map_markers.cpp): an ENEMY with a model of lexicon_data.hpp, alive, not
// hidden, in an own player's scene and inside the picture. A monster of the
// staff command /spawn is none.
#include "local_slots.hpp"

#include <cstdint>
#include <vector>

namespace dw4::engine {
class Engine;
}

namespace dw4::game {

class LexiconSight {
public:
    // Once a second of live steps; empty between two looks and while no own
    // player sees the scene (a talk, a film, a window). Ids, each once.
    // (Only reads; not const for the camera's and the layers' questions, map_scene().)
    std::vector<int> look(engine::Engine& engine, const LocalSlots& slots, bool live, std::uint64_t visit);

private:
    std::uint64_t visit_{};
    int steps_{}; // live steps since the last look
};

} // namespace dw4::game
