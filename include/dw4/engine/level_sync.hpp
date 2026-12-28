#pragma once

// The level sync's arithmetic (GuestLevel, online.hpp): what a player above
// the host's level plays with. Whole numbers, no random draw, no changes to
// engine state. The same input gives the same output on
// every machine. GameSystem::recalc_player is the only place that puts the
// results together; items, skills, boosts and the save stay untouched.

#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <cstdint>
#include <string_view>

namespace dw4::engine {

// Rows of one line in the item tables (a test compares them with the disc).
inline constexpr int kWeaponLineRows = 25; // weapon: records 0-249; the signature weapons 250-265 belong to the line with their kind of model
inline constexpr int kCoreFamilyRows = 9;  // armor1
inline constexpr int kBoardFamilyRows = 3; // armor2

// Two limits of a lowered player (Stats::lowered(); never GuestLevel::
// gear_for_all alone). The hit ceiling for an ordinary enemy can rise to
// the host's normal weapon damage. Power Down has its own limit (80 otherwise).
inline constexpr int kLoweredHitPercent = 60;
inline constexpr int kLoweredDownPercent = 40;

// This only limits a hit already rolled with the guest's own scaled stats.
// Count at most one full bar even when the host can deal more (HP/MP drain).
constexpr int lowered_hit_limit(int full_hp, int host_hit) {
    const int base = std::max(1, int(std::int64_t(full_hp) * kLoweredHitPercent / 100));
    return std::max(base, std::min(full_hp, host_hit));
}

int guest_hit_limit(const Engine& engine, const ModelCtrlManager::ModelRam& enemy, int defense_down);

// The item as it counts in the fight. Record: the highest grade of its own
// line, never above its own, that `cap` allows for a weapon (SKILLPOINT
// against GameSystem::skill_limit(cap)) and `grade` for a Core and a Board
// (LVPOINT). Value: min(+N, cap + 1). type, rank and flag stay. A record
// outside the tables' lines (weapon 276, Core 31, Board 44, unknown) and
// cap 0 give the item unchanged.
ItemDevice played_weapon(const DatabaseManager& db, const ItemDevice& weapon, int cap);
ItemDevice played_core(const DatabaseManager& db, const ItemDevice& core, int cap, int grade);
ItemDevice played_board(const DatabaseManager& db, const ItemDevice& board, int cap, int grade);

// Column `column` of the Mod in row `record` of abChip as it counts: at most
// that of the best Mod of its kind the shops sell at level `grade`. Grade 0,
// a row outside the patterns (185, unknown) and a value below that: the
// table's own.
int played_chip(const DatabaseManager& db, int record, std::string_view column, int grade);

// Whether something this slot wears or bought counts less under its cap
// (Stats::level_cap, grade_cap) than at home: the weapon, Core or Board, an
// active Mod or a boost. For the text of a guest who is not lowered but whose
// items are capped (GuestLevel::gear_for_all); without a cap false.
bool items_count_less(const DatabaseManager& db, const GameSystem::PlayerSlot& player);

// HP or MP carried over to another maximum: 0 stays 0, full stays full, else
// the nearest whole number, at least `least` (HP 1, MP 0) and at most
// new_max. Nearest has no direction, so going down and up again neither heals
// nor costs more than half a small HP. In 64 bits (99,999 * 99,999).
constexpr int rescaled(int value, int old_max, int new_max, int least) {
    if (value <= 0) return 0;
    if (value >= old_max) return new_max;
    const std::int64_t share = (std::int64_t(value) * new_max + old_max / 2) / old_max;
    return int(std::min<std::int64_t>(new_max, std::max<std::int64_t>(least, share)));
}

// HP while a Power Up runs. Both maxima hold its `buff` HP (PlayerSlot::
// updata[6]), the same number for the small bar and for the own one, and the HP
// did not rise with it. So the share is that of the bar without it, and what is
// above that bar goes over one to one. With the share of the whole maximum a
// guest with 487 of 487 HP had 487 of 633 after the Power Up, and a save held
// 77 percent of his own 54,000 HP. (An own maximum at the limit of 99,999 may
// hold less of the buff: then up to that many HP are missing while it runs.)
// Without a buff rescaled(..., 1).
constexpr int rescaled_hp(int hp, int old_max, int new_max, int buff) {
    if (hp <= 0) return 0;
    if (hp >= old_max) return new_max;
    buff = std::max(0, std::min(buff, std::min(old_max, new_max) - 1));
    const int old_bar = old_max - buff, new_bar = new_max - buff;
    return hp < old_bar ? rescaled(hp, old_bar, new_bar, 1) : new_bar + (hp - old_bar);
}

} // namespace dw4::engine
