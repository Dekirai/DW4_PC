#pragma once

#include "dw4/engine/managers.hpp"

namespace dw4::engine::gear {

using Layout = std::array<int, 15>;
using Player = GameSystem::PlayerSlot;
Layout current(const Player& player);
std::uint32_t key(const ItemDevice& device);
std::string check(Engine& engine, const Player& player, const Layout& layout);
void remember(Player& player);
// Reapply a remembered set after the form's normal equipment reset.
// Returns -1 for no set, else the number of unfilled saved places.
int restore(Engine& engine, int slot, const Layout& removed);
// The picker may accept a bank weapon only when it can enter the bag.
bool room_for_hand(Engine& engine, int slot, int species, const ItemDevice& weapon);
} // namespace dw4::engine::gear
