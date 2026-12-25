#pragma once

// Loot boxes (FUSION_LOOTBOX design 4 and 5, release 0.2.6): a box for
// 10,000 bits at the Appraisal Keeper. Its content is a pure function of the
// character (UNIQUE, PLAYERNAME), the number of boxes it has opened before
// (PlayerSlot::boxes_opened, record bytes 1-3) and its highest level: a
// private splitmix64 stream, whole numbers only (PC and Android agree), the
// system generator never touched. Loading a save rolls the bits, the item
// and the number back together, so the next box is the same one (design 5).
// The rules only; the windows are in subwnd_shop.cpp. The odds below are the
// one table the draw and the shop's odds pages both read.

#include "dw4/engine/managers.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace dw4::engine {

class Engine;

inline constexpr int kLootBoxPrice = 10000;
inline constexpr int kLootScale = 10000;          // every share below is per 10,000
inline constexpr std::uint32_t kLootBoxLast = 0xFFFFFF; // record bytes 1-3 hold 24 bits
inline constexpr int kLootXdataCap = 9999;       // X-Data above it is lost (as a shop opening cuts it)

enum class LootCategory : std::uint8_t { weapon, chip, board, xdata, core };
enum class LootLuck : std::uint8_t { normal, good, great, super };

// The fixed odds (design 4.3), in the order of the enums.
struct LootOdds {
    std::array<int, 5> category{3500, 2500, 2000, 1200, 800}; // weapon, Mod chip, Board, X-Data, Core
    std::array<int, 5> kinds{10, 15, 14, 3, 3};               // lines / families / kinds, all equally likely (X-Data: amounts)
    std::array<int, 4> luck{6000, 2800, 1000, 200};           // Normal, Good, Great, Super
    std::array<int, 4> steps_up{0, 1, 2, 3};                  // grades up by luck: weapons and Cores
    std::array<int, 4> steps_up_small{0, 0, 1, 2};            // Boards and chips (at most their last grade)
    std::array<int, 6> mods{4000, 2800, 1800, 900, 400, 100}; // Mods 0-5 (weapons and Cores)
    std::array<int, 3> xdata{6000, 3000, 1000};               // X-Data amount shares
    std::array<int, 3> xdata_amount{200, 500, 1000};
    int plus = 5000;     // the share with +N (weapons, Cores, Boards)
    int plus_max = 100;  // +1 .. +100, scaled down to at most the level below 100
    int weapon_base_max = 22; // base grade caps (design 4.3: the luck table stays true at every level)
    int core_base_max = 6;
    int board_beta_level = 113; // Boards: alpha to 112, beta from 113
    int chip_beta_level = 73;   // chips: alpha to 72, beta from 73
    int poor_level = 60;        // below it the first page says better things come with a higher level
};
inline constexpr LootOdds kLootOdds{};

// What the private stream decided; the level is not part of it (it moves
// only the grade, and only upwards).
struct LootRoll {
    LootCategory category{};
    LootLuck luck{};
    int kind{};     // weapon line 0-9, chip family 0-14, Board 0-13, Core line 0-2, X-Data amount 0-2
    int mods{};     // 0-5 (used by weapons and Cores)
    bool plus_on{}; // +N (weapons, Cores, Boards)
    int plus{};     // 1..plus_max, before the level's scale
};
// The box of `number` (the boxes opened before it: the first box is 0).
LootRoll loot_roll(std::uint32_t unique, std::u16string_view name, std::uint32_t number);

struct LootContent {
    LootRoll roll;
    bool device{};   // a device, else X-Data
    ItemDevice item; // the device (never equipped, never unidentified)
    int xdata{};     // the X-Data amount
    int grade{};     // 1-based grade in its line (0 for X-Data)
    int base{};      // the base grade at this level
    int last{};      // the line's last grade
    LootLuck shown = LootLuck::normal; // the word shown: great / super only when the grade really is higher (D13)
};
LootContent loot_content(const LootRoll& roll, int level);

// The level a box goes by: the highest level any form of the character
// has among the enabled forms, so switching forms in the Digi-Lab next
// door changes nothing. Dormant offline progress never affects online draws.
int loot_level(const GameSystem::PlayerSlot& p, bool include_extra = false);
// The four grades (Normal, Good, Great, Super) of a category's kind at a level
// (the odds pages show them for the character); X-Data: zeros.
std::array<int, 4> loot_grades(LootCategory category, int kind, int level);
int loot_last_grade(LootCategory category, int kind);
// The table row of a kind's grade (weapon, armor1, abChip or armor2 by the category).
int loot_record(LootCategory category, int kind, int grade);

// Why a box cannot be bought now, in the order of design 4.2 step 3: it
// never depends on what is in the box.
enum class LootRefusal : std::uint8_t {
    none,
    bits,        // fewer than 10,000 bits (the bank does not count)
    folder_full, // no free place in the Device Folder, even for X-Data
    last_box,    // the 24-bit number is used up
};
LootRefusal loot_refusal(const GameSystem::PlayerSlot& p);
// The yes: the refusal is checked again and `number` must still be the
// slot's boxes_opened (else nothing changes and the answer is empty). Then
// in one step the bits go, the number rises and the content is in the
// folder (X-Data added, at most kLootXdataCap).
std::optional<LootContent> loot_open(Engine& engine, int slot, std::uint32_t number);

} // namespace dw4::engine
