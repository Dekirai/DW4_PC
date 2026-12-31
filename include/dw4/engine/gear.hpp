#pragma once

#include "dw4/engine/managers.hpp"

namespace dw4::engine::gear {

using Layout = std::array<int, 15>;
using Player = GameSystem::PlayerSlot;
Layout current(const Player& player);
std::uint32_t key(const ItemDevice& device);
std::string check(Engine& engine, const Player& player, const Layout& layout);
// Z in the Device Folder. Only existing folder indices, no stored sets.
// Re-evaluate the preview for this wearer before changing any slots.
Layout suggest(Engine& engine, const Player& player);
bool equip_suggested(Engine& engine, int slot, const Layout& preview);
// Staff grant for the current form. -1 for any weapon skill or 0..5 for
// one family. A failed grant leaves the character and the folder untouched.
StaffResult best_equip(Engine& engine, int slot, int skill);
void remember(Player& player);
// Reapply a remembered set after the form's normal equipment reset.
// Returns -1 for no set, else the number of unfilled saved places.
int restore(Engine& engine, int slot, const Layout& removed);
// The picker may accept a bank weapon only when it can enter the bag.
bool room_for_hand(Engine& engine, int slot, int species, const ItemDevice& weapon);
} // namespace dw4::engine::gear
