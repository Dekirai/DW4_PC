#pragma once

// What a weapon, board or accessory asks of a player, for the picture only
// (the needs line, src/game/item_needs.hpp). The simulation's own rule is
// meets_equipment_requirements (subwnd.cpp): every member of a group runs it
// for every player, so it stays as it is, and a test over every row, form
// and level keeps the two in agreement.
#include "dw4/engine/managers.hpp"

#include <cstdint>
#include <optional>

namespace dw4::engine {

struct EquipmentNeeds {
    enum class Kind : std::uint8_t { skill, level };
    Kind kind = Kind::level;
    int skill = -1; // Kind::skill: 0..8 (Blunt, Slash, Stab, Bash, Shot, Crush, Blast, Heal, Force)
    int need{}, have{};
    bool fits = true; // the player's form can use it at all
    bool met = false; // what meets_equipment_requirements answers (the staff's override included)
};
// None for a chip, an unidentified item or a row the tables do not know.
std::optional<EquipmentNeeds> equipment_needs(const Engine& engine, int slot, const ItemDevice& device);

} // namespace dw4::engine
