#pragma once

// Weapon fusion (FUSION_LOOTBOX design 3, release 0.2.6): five weapons of the
// same record (same name, same letter) and a fee become one weapon of the
// next record, at the Appraisal Keeper. The rules only; the windows are in
// subwnd_shop.cpp. Everything here is game state: it runs inside the
// simulation (the shop windows), on every machine alike, and draws nothing
// from any generator.

#include "dw4/engine/managers.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace dw4::engine {

class Engine;

// Why a plan cannot be carried out (design 3.3), in the order it is tested.
enum class FusionRefusal : std::uint8_t {
    none,        // it can be done
    not_allowed, // not a line weapon (rows 0-249) or the last row of its line: never listed
    too_few,     // fewer than five of the record in the Device Folder
    unsocket,    // five held, but fewer than four unequipped beside the one in use
    cannot_hold, // the equipped one is needed and the current form cannot hold the result
    last_weapon, // a form would lose its last usable weapon (GameSystem::folder_change_allowed)
    bits,        // fewer bits than the fee
};

// One line of the keeper's list: a record held in the Device Folder.
struct FusionGroup {
    int record{}; // the weapon row
    int held{};   // how many the folder holds (equipped ones too)
    int fee{};    // fusion_fee(record)
};

struct FusionPlan {
    int record = -1;
    int held{};                     // the record's count in the folder
    int keeper = -1;                // the folder index that becomes the result
    std::array<int, 5> five{-1, -1, -1, -1, -1}; // the folder indices used up (the keeper among them), ascending
    ItemDevice result{};            // record + 1, the best +N and the best Mods of the five, the keeper's flag
    int fee{};
    FusionRefusal refusal = FusionRefusal::not_allowed;
    bool lost_bonus{};   // +N or Mods of the others are lost (the result keeps only the best of each)
    bool nobody_holds{}; // no form of the player can hold the result yet
    bool ok() const { return refusal == FusionRefusal::none; }
};

// Rows 0-249 (10 lines of 25: 5 weapons x alpha..epsilon) except a line's last
// row (record % 25 == 24): epsilon goes on to alpha of the line's next weapon
// (design D5).
bool fusion_record_allowed(int record);
// Half the shop price (HANBAI) of the next record, rounded down (D4).
int fusion_fee(Engine& engine, int record);
// Every allowed record the player's Device Folder holds (the bank does not
// count): those with five or more first, each part by record.
std::vector<FusionGroup> fusion_groups(Engine& engine, int slot);
// Which five, the result, the fee and the refusal (design 3.1, 3.3):
//  1. the keeper: the equipped one (socket 1 before 2 before 3) if the
//     current form can hold the result; else, with five unequipped ones, the
//     unequipped one with the highest +N, then the highest Mods, then the
//     first in the folder;
//  2. the unequipped one with the highest +N and the one with the highest
//     Mods, if the five do not have that value yet;
//  3. the rest from the lowest sale price up, later folder places first.
FusionPlan fusion_plan(Engine& engine, int slot, int record);
// The same plan (the five, the keeper, the result, the fee, the count).
bool fusion_same(const FusionPlan& a, const FusionPlan& b);
// The yes: the plan is made once more; if it is refused now or differs from
// `shown`, nothing changes and the answer is false. Else the result goes to
// the keeper's place, the other four leave the folder (from the highest
// index down: the equipment lists are renumbered), the fee is paid, and an
// equipped keeper recalculates the player and loads its weapon package.
bool fusion_apply(Engine& engine, int slot, const FusionPlan& shown);
// The English name of a weapon's SKILL (0-8) for the port's own texts
// ("Needs Bash Skill 30"): Blunt, Slash, Stab, Bash, Shot, Crush, Blast,
// Heal, Force; "" outside.
const char* weapon_skill_name(int skill);
// The loadout's weapon commit (the pause menu's and the Digi-Lab's quick
// equip, a fusion of an equipped weapon): every socket weapon without its
// package gets it now, and a new weapon in hand (weapons[0] other than
// `before`) is hung on the model (a port-only PLAYERARMS).
void load_hand_weapons(Engine& engine, int slot, const std::string& before);

} // namespace dw4::engine
