#pragma once

// The randomizer's rules and options as numbers: what a Randomizer Digimon is
// created with, what a host's game sends to its guests. Header only and
// without an engine. The names and texts for players are the table of
// src/game/randomizer_table.hpp; data/randomizer/options.json has both for
// the website.
#include <cstdint>

namespace dw4::engine::randomizer {

// The number of the rules says how a seed is read. A Digimon keeps its number
// for good, so an old number stays in the game when a new one comes.
constexpr int kRulesFree = 1;   // up to 0.4: seed and modes set freely, the loot swapped over whole tables
constexpr int kRulesPlaces = 2; // the loot of each place (randomizer_loot.hpp), options below
constexpr int kRulesCurrent = kRulesPlaces;

// The options of rules 2, a set of bits. The fields of two bits hold one of
// several ways, 0 is the original.
namespace option {
constexpr std::uint32_t loot = 3u << 0;
constexpr std::uint32_t loot_places = 1u << 0; // each place has its own kinds
constexpr std::uint32_t loot_tables = 2u << 0; // whole tables swapped (offline only)
constexpr std::uint32_t enemies = 3u << 2;
constexpr std::uint32_t enemies_each = 1u << 2; // every enemy drawn on its own (offline only)
constexpr std::uint32_t enemies_wave = 2u << 2; // one family per wave
constexpr std::uint32_t entrances = 3u << 4;
constexpr std::uint32_t entrances_areas = 1u << 4; // the dungeon entrances within their area (kZoneRuleAny)
constexpr std::uint32_t weak_points = 1u << 6;     // kept free
constexpr std::uint32_t shop = 1u << 7;            // kept free
constexpr std::uint32_t start_weapon = 1u << 8;
constexpr std::uint32_t colors = 1u << 9; // kept free
} // namespace option

// The host's options hold for everybody in the game; the others belong to the
// Digimon wherever it plays and never travel with a game.
constexpr std::uint32_t kWorldOptions = option::loot | option::enemies | option::entrances | option::weak_points | option::colors;
constexpr std::uint32_t kDigimonOptions = option::shop | option::start_weapon;
// Named above, but no release plays them yet: refused like an unknown bit.
constexpr std::uint32_t kReservedOptions = option::weak_points | option::shop | option::colors;

// The presets a player chooses from.
constexpr std::uint32_t kPresetLight = option::loot_places | option::enemies_wave | option::start_weapon;
constexpr std::uint32_t kPresetFull = kPresetLight | option::entrances_areas;

// Seeds of a run: 0 is no randomizer.
constexpr std::uint32_t kSeedLast = 2147483647u;

enum class OptionFault : std::uint8_t {
    none,
    rules,        // an unknown number of the rules, or the free ones
    seed,         // 0 or above kSeedLast
    nothing,      // a run without any option
    unknown,      // a bit or a way this release does not know (reserved ones too)
    offline_only, // a way that only an offline game plays
    not_world,    // the option of a Digimon among those of a game
};

// Whether this release can play a set of options at all.
constexpr OptionFault check_options(std::uint32_t options) {
    if (options & ~(kWorldOptions | kDigimonOptions)) return OptionFault::unknown;
    if (options & kReservedOptions) return OptionFault::unknown;
    if ((options & option::loot) == option::loot || (options & option::enemies) == option::enemies) return OptionFault::unknown;
    if ((options & option::entrances) > option::entrances_areas) return OptionFault::unknown;
    return OptionFault::none;
}

// Whether an online Digimon can have this run. (An online game never plays
// kRulesFree: its seed was the player's own choice.)
constexpr OptionFault check_run(int rules, std::uint32_t seed, std::uint32_t options) {
    if (rules != kRulesPlaces) return OptionFault::rules;
    if (seed == 0 || seed > kSeedLast) return OptionFault::seed;
    if (const auto fault = check_options(options); fault != OptionFault::none) return fault;
    if ((options & option::loot) == option::loot_tables || (options & option::enemies) == option::enemies_each) return OptionFault::offline_only;
    return options == 0 ? OptionFault::nothing : OptionFault::none;
}

// What a game sends of its host's run. (0: the host's Digimon changes nothing
// in the world, its game is the original one with rules, seed and options 0.)
constexpr std::uint32_t world_options(std::uint32_t options) { return options & kWorldOptions; }

// Whether a game can have these rules: the run of its host without the
// options that belong to the Digimon, or all zero for the original game.
constexpr OptionFault check_world(int rules, std::uint32_t seed, std::uint32_t options) {
    if (rules == 0 && seed == 0 && options == 0) return OptionFault::none;
    if (options & kDigimonOptions) return OptionFault::not_world;
    return check_run(rules, seed, options);
}

} // namespace dw4::engine::randomizer
