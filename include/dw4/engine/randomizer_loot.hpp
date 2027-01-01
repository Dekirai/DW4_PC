#pragma once

// The randomizer's loot and start weapons by rules 2 (kRulesPlaces,
// dw4/engine/randomizer_options.hpp): every place has its own kinds, as
// strong as the original's. Pure functions of the seed, the place and the
// record: no memory, no fight random numbers, no clock, so every game of a
// session and every replay finds the same.
//
// The kinds. The equipment tables hold their rows in kinds of equal length:
// weapon rows 0-24 are the 25 grades of the axes, 25-49 those of the swords
// and so on. Kinds whose equal grades cost about the same, ask for the same
// training or level and carry no bonus on EXP, Bits or luck form a group
// (LootGroup). A find keeps its group and its grade and takes the kind of the
// place. So a single find is worth at most 1.5 times the original one, and a
// whole game stays within a few percent of the original's worth.
//
// Never moving: Bits, X-Data, stat plugs, disks and key items (their tables
// have no kinds), the signature and start weapons (weapon 250-276), the
// Cores 27-31, the EXP and BIT Boards (armor2 30-35: they raise what a
// player earns, a seed that drops them early would be worth rolling for),
// the Boards 42-44 and the empty chip 185.
//
// The places. A place is a dungeon with all its floors, a quest dungeon with
// all its floors, a boss room or a field, so that a player can remember it:
// "guns drop in the Ancient Ruins". In an area the dungeons and fields are
// dealt the kinds of a group like cards: none comes twice before all came
// once. The busiest Core drops in each area get a full deck of their own
// so the most common finds do not all roll the same price. Quest dungeons,
// boss rooms and the fortress behind the gob gate draw
// for themselves.
//
// The tables below belong to the number of the rules: a change of any row
// moves finds in games that exist. Another table needs another number.
// tests/randomizer_loot_tests.cpp pins them with 20 seeds.
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace dw4::engine::randomizer {

enum class LootGroup : std::uint8_t {
    light_weapon, // axes, swords, daggers, katanas
    heavy_weapon, // the six lines that ask for training
    core,
    board,        // the first five Boards
    late_board,   // the other Boards without EXP and BIT
    medal,        // the PWR Medals of the four elements
    chip,         // Wisdom, Spirit, Speed and the four Resist ROMs
    ram,          // Drain, Dread and Assault Ram, Defence ROM
};
constexpr int kLootGroups = 8;

struct LootKinds {
    LootGroup group;
    const char* name;  // for the draws and the pinned table, never shown
    const char* table; // GameSystem::item_tables
    int grades;        // rows per kind, the weakest first
    std::span<const std::int16_t> first; // the first row of every kind
};
// In the order of LootGroup.
std::span<const LootKinds> loot_groups();
const LootKinds& loot_group(LootGroup group);

struct LootKind {
    LootGroup group;
    int kind;
    int grade;
    bool operator==(const LootKind&) const = default;
};
// What a record of an item table is, none when it never moves.
std::optional<LootKind> loot_kind(std::string_view table, int record);
// The record of that kind and grade.
int loot_row(const LootKind& kind);

struct LootPlace {
    const char* name;    // the stage, or what the names of all its floors begin with
    int area;            // 1-4 (the area it is reached from)
    bool dealt;          // takes part in the dealing of its area
    std::uint8_t groups; // bit n: LootGroup n is found here (any players, any difficulty)
    std::uint8_t core_deck{}; // deals of three similarly valuable places within the area
    bool holds(LootGroup group) const { return ((groups >> int(group)) & 1) != 0; }
};
// Every place whose enemies leave equipment behind.
std::span<const LootPlace> loot_places();
// The place a stage belongs to, nullptr for a stage without equipment (the
// lobby, the practice field, the boat, the train) or an unknown one.
const LootPlace* loot_place(std::string_view stage);

// The kind of a group the place drops, -1 for a group it does not hold.
int place_kind(std::uint32_t seed, const LootPlace& place, LootGroup group);
// The record found in a stage in place of the original one. The original for
// everything that never moves and in a stage that is no place.
int place_record(std::uint32_t seed, std::string_view stage, std::string_view table, int record);

// ---------------------------------------------------------------------------
// Start weapons
// ---------------------------------------------------------------------------
// The ten weapons a new Digimon can begin with (every form can hold them,
// nobody buys them).
constexpr int kStartWeapon = 266;
constexpr int kStartWeapons = 10;
// How a start weapon is wielded (weapon SKILL: 0 axe .. 3 katana, 4 gun, 5 claw).
int start_weapon_style(int record);
// The three a new Digimon begins with; the first is the one in its hand.
// `own` is the weapon the original gives its form first (shinka
// INI_WEAPON1): the new one is wielded another way. No two are wielded alike.
std::array<int, 3> start_weapons(std::uint32_t seed, int own);
// 0.7.1: same specialty as INI_WEAPON1, the training pistol and a free draw.
// Keep the original draw above for pre-0.7.1 input logs.
std::array<int, 3> starter_loadout(std::uint32_t seed, int own);

} // namespace dw4::engine::randomizer
