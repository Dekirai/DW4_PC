// The level sync's rule in the engine (GuestLevel, online.hpp): the relay's
// order, what it asks for a slot, and the step that applies it. The values are
// GameSystem::recalc_player's and level_sync.cpp's.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

namespace dw4::engine {

// (The contract's neutral bodies: no order is taken, no slot is lowered.)
void Engine::set_guest_level(const GuestLevel&) {}

LevelCap Engine::wanted_level_cap(int) const { return {}; }

void Engine::apply_level_sync() {}

} // namespace dw4::engine
