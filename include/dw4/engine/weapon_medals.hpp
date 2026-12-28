#pragma once

// A chip has no Mods. Its otherwise unused rank can follow its weapon
// through the two reserve sockets, including on an ordinary memory card.
#include "dw4/engine/managers.hpp"
#include "dw4/engine/play_rule.hpp"

namespace dw4::engine::weapon_medals {

inline bool enabled(const Engine& engine) { return (engine.play_rules() & play_rule::kFightRules) != 0; }

inline bool marked(const ItemDevice& d) { return d.type == 3 && (d.rank == 1 || d.rank == 2); }

inline bool waiting(const Engine& engine, const ItemDevice& d) { return enabled(engine) && marked(d); }

// Folder index for pocket one, or -1. The HUD uses the same lookup as the
// switch. An unassigned socket borrows the chip in hand.
int first(const Engine& engine, const GameSystem::PlayerSlot& player, int socket);

// Release only pockets beyond the capacity of ALL equipped weapons.
// Used on private characters, never during a shared protocol-64 step.
void release_orphans(GameSystem::PlayerSlot& player);

// Called once after a successful change. The old device indices identify
// the weapons even if two copies have identical stats.
void changed(const Engine& engine, GameSystem::PlayerSlot& player, const std::array<int, 3>& before);

} // namespace dw4::engine::weapon_medals
