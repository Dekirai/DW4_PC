#pragma once

// The extra weapon of a boss during an online event (OnlineRules::bonus.boss):
// which defeat pays in which stage, and the grade of the weapon. The table
// only; GeneraterManager::boss_reward (generater.cpp) decides and pays,
// add_boss_bonus (items.cpp) gives the colour.
//
// A fixed table and not randomizer::boss_family, which misses two story
// bosses (e_mecha4, e_mecha5) and holds their helpers. Left out on purpose:
// Zone X parts 1 and 2 (the same fight goes on), Imperialdramon (nothing can
// hit it) and Arachnemon (mostly weapons already).
#include "dw4/engine/difficulty.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace dw4::engine {

enum class BossTrigger : std::uint8_t {
    // The last enemy of the generator's wave falls (the game's own rule for
    // its "last" drop list, key items too): the weapons lie where it fell.
    wave,
    // The first of the wave's chests is opened, while all of them still
    // stand: the weapons lie at that chest.
    first_chest,
    // As wave, but the weapons lie next to the living player nearest to it
    // (Engine::place_next_to(-1, slot, true)); with nobody alive as wave.
    beside_player,
};

struct BossReward {
    std::string_view stage; // Engine::stage_name
    std::string_view enemy; // the generator's own family (GeneRam::enemy_name)
    BossTrigger trigger{};
    // Normal, Hard, Very Hard: the upper part of what the same area drops,
    // 0 to 24. -1: does not pay on this difficulty.
    std::array<std::int8_t, 3> grade{};
};

// The weapon table holds ten lines of 25 grades each.
inline constexpr int kWeaponLines = 10, kWeaponGrades = 25;
constexpr int boss_weapon_record(int line, int grade) { return line * kWeaponGrades + grade; }

inline constexpr auto kBossRewards = std::to_array<BossReward>({
    // Story dungeons.
    {"dng101b2", "e_blosso", BossTrigger::wave, {1, 12, 20}},
    {"dng102b3", "e_mammos", BossTrigger::wave, {1, 11, 20}},
    {"dng204b2", "e_skulgrey", BossTrigger::wave, {1, 11, 21}},
    {"dng205b3", "e_anomalo", BossTrigger::wave, {1, 11, 23}},
    {"dng307b2", "e_tonogeko", BossTrigger::wave, {3, 13, 24}},
    {"dng308b3", "e_mecha4", BossTrigger::wave, {3, 13, 24}}, // three in one wave
    {"dng309b4", "e_diabolo", BossTrigger::wave, {3, 13, 24}},
    {"dng411b3", "e_mecha5", BossTrigger::wave, {5, 17, 24}},
    {"dng412b4", "e_ldknight", BossTrigger::wave, {5, 17, 24}},
    // Quest dungeons; some have a stage of their own for each difficulty.
    {"dngq1b2e", "e_mammos", BossTrigger::wave, {6, 11, 20}},
    {"dngq4b2e", "e_anomalo", BossTrigger::wave, {2, 12, 23}},
    {"dngq4b2h", "e_anomalo", BossTrigger::wave, {2, 12, 23}},
    {"dngq4b2v", "e_anomalo", BossTrigger::wave, {2, 12, 23}},
    {"dngq7b2e", "e_tonogeko", BossTrigger::wave, {9, 19, 24}},
    {"dngq8b3e", "e_ldknight", BossTrigger::wave, {10, 19, 24}},
    {"dngq8b3h", "e_ldknight", BossTrigger::wave, {10, 19, 24}}, // two generators
    {"dngq8b3v", "e_ldknight", BossTrigger::wave, {10, 19, 24}}, // three generators
    // Fields.
    {"stag0102", "e_blosso", BossTrigger::wave, {0, 12, 22}},
    {"stag0202", "e_skulgrey", BossTrigger::wave, {1, 11, 24}}, // five generators
    {"stag0302", "e_tonogeko", BossTrigger::wave, {3, 13, 24}}, // five generators
    // The finals pay at their four chests (GBOX-01), where the players go
    // anyway. Lucemon's has none on Very Hard: its record names an enemy that
    // is not in the stage, so it never opens.
    {"stagbs01", "g_box", BossTrigger::first_chest, {0, 13, 21}},
    {"stagbs02", "g_box", BossTrigger::first_chest, {3, 13, 23}},
    {"stagbs03", "g_box", BossTrigger::first_chest, {4, 15, -1}},
    {"stagbs03", "f_luce", BossTrigger::beside_player, {-1, -1, 24}},
    {"stagbs06", "g_box", BossTrigger::first_chest, {11, 18, 24}},
});

// The row that pays when an enemy of this family falls in this stage, or null.
// Whether the visit has paid already is GeneraterManager::boss_reward's rule.
constexpr const BossReward* find_boss_reward(std::string_view stage, std::string_view enemy, int difficulty) {
    difficulty = content_difficulty(difficulty);
    if (difficulty < 0 || difficulty > 2) return nullptr;
    for (const auto& row : kBossRewards)
        if (row.stage == stage && row.enemy == enemy && row.grade[std::size_t(difficulty)] >= 0) return &row;
    return nullptr;
}

} // namespace dw4::engine
