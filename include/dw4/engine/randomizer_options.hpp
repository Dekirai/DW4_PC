#pragma once

// The randomizer's rules and options as numbers: what a Randomizer Digimon is
// created with, what a host's game sends to its guests. Header only and
// without an engine. The names and texts for players are the table of
// src/game/randomizer_table.hpp; data/online/randomizer_options.json has both for
// the website.
#include <charconv>
#include <cstdint>
#include <optional>
#include <string_view>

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
constexpr std::uint32_t enemies_each = 1u << 2; // every enemy drawn on its own
constexpr std::uint32_t enemies_wave = 2u << 2; // one family per wave
constexpr std::uint32_t entrances = 3u << 4;
constexpr std::uint32_t entrances_areas = 1u << 4; // the dungeon entrances within their area (kZoneRuleAny)
constexpr std::uint32_t weak_points = 1u << 6;
constexpr std::uint32_t shop = 1u << 7;
constexpr std::uint32_t start_weapon = 1u << 8;
constexpr std::uint32_t colors = 1u << 9; // kept free
constexpr std::uint32_t field_links = 1u << 10;
constexpr std::uint32_t keys = 1u << 11;
} // namespace option

// The host's options hold for everybody in the game; the others belong to the
// Digimon wherever it plays and never travel with a game.
constexpr std::uint32_t kExtraRules = option::weak_points | option::shop | option::field_links | option::keys;
constexpr std::uint32_t kWorldOptions = option::loot | option::enemies | option::entrances | kExtraRules | option::colors;
constexpr std::uint32_t kDigimonOptions = option::start_weapon;
// Named above, but no release plays them yet: refused like an unknown bit.
constexpr std::uint32_t kReservedOptions = option::colors;

// The presets a player chooses from.
constexpr std::uint32_t kPresetLight = option::loot_places | option::enemies_wave | option::start_weapon;
constexpr std::uint32_t kPresetFull = kPresetLight | option::entrances_areas;
constexpr std::uint32_t kPresetChaos = option::loot_places | option::enemies_each | option::start_weapon | option::entrances_areas;

// Six switches in share codes. The seed belongs to the same code, but is
// never built into the switches or rerolled by a settings change.
constexpr std::uint32_t custom_options(unsigned flags) {
    return option::loot_places | option::start_weapon | ((flags & 1) ? option::enemies_each : option::enemies_wave) |
           ((flags & 2) ? option::entrances_areas : 0u) | ((flags & 4) ? option::weak_points : 0u) |
           ((flags & 8) ? option::shop : 0u) | ((flags & 16) ? option::field_links : 0u) | ((flags & 32) ? option::keys : 0u);
}
constexpr unsigned custom_flags(std::uint32_t options) {
    return ((options & option::enemies_each) ? 1u : 0u) | ((options & option::entrances_areas) ? 2u : 0u) |
           ((options & option::weak_points) ? 4u : 0u) | ((options & option::shop) ? 8u : 0u) |
           ((options & option::field_links) ? 16u : 0u) | ((options & option::keys) ? 32u : 0u);
}

// Seeds of a run: 0 is no randomizer.
constexpr std::uint32_t kSeedLast = 2147483647u;

struct SharedSettings {
    unsigned flags;
    std::uint32_t seed;
};
inline std::optional<SharedSettings> parse_code(std::string_view text) {
    const auto dash = text.find('-');
    if (dash == 0 || dash > 2 || text.size() <= dash + 1 || text.size() > dash + 11) return std::nullopt;
    SharedSettings parsed{};
    const auto* middle = text.data() + dash;
    const auto* end = text.data() + text.size();
    const auto flags = std::from_chars(text.data(), middle, parsed.flags);
    const auto seed = std::from_chars(middle + 1, end, parsed.seed);
    if (flags.ec != std::errc{} || flags.ptr != middle || parsed.flags > 63 ||
        seed.ec != std::errc{} || seed.ptr != end || !parsed.seed || parsed.seed > kSeedLast) return std::nullopt;
    return parsed;
}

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
    if ((options & option::loot) == option::loot_tables) return OptionFault::offline_only;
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

// A single value for the rules that a stage, a LAN start or a replay uses.
// The old zone rules are 1 (no entrance stays) and 2 (any permutation).
// Reserve the second encoding for old offline bonds only: rules 2 never
// accept it, even when a run is supplied by another machine.
constexpr std::uint32_t kLegacyDerangement = 2u << 4;
struct Run {
    std::uint32_t seed{};
    std::uint8_t rules{};
    std::uint32_t options{};

    constexpr bool operator==(const Run&) const = default;
    constexpr bool active() const { return seed != 0 && options != 0; }
    constexpr bool drops() const { return seed && (options & option::loot); }
    constexpr bool places() const { return seed && (options & option::loot) == option::loot_places; }
    constexpr int enemies() const { return seed ? int((options & option::enemies) >> 2) : 0; }
    constexpr int zones() const {
        if (seed && (options & option::field_links)) return (options & option::entrances) ? 4 : 3;
        return !seed || !(options & option::entrances) ? 0 : (options & option::entrances) == kLegacyDerangement ? 1 : 2;
    }
    constexpr bool starts() const { return seed && (options & option::start_weapon); }
    constexpr bool valid() const {
        if (rules == 0) return !seed && !options;
        if (rules == kRulesFree)
            return seed && !(options & ~(option::loot_tables | option::enemies | option::entrances)) &&
                   (options & option::enemies) != option::enemies && (options & option::entrances) != option::entrances;
        return rules == kRulesPlaces && seed && seed <= kSeedLast && options && check_options(options) == OptionFault::none;
    }
    constexpr Run world() const {
        const auto bits = world_options(options);
        return bits ? Run{seed, rules, bits} : Run{};
    }
};

// Creation, network messages and checkpoints must all agree on exactly
// which complete combinations an online character may have.
constexpr bool online_run(const Run& run, bool personal) {
    if (run == Run{}) return true;
    const auto expected = custom_options(custom_flags(run.options));
    return run.options == (personal ? expected : world_options(expected)) &&
           (personal ? check_run(run.rules, run.seed, run.options) : check_world(run.rules, run.seed, run.options)) == OptionFault::none;
}

// Before 0.5.0 an inactive seed could remain in a save. It never makes a
// game randomized on its own. Preserve it when reading the old layouts.
constexpr Run legacy_run(std::uint32_t seed, bool drops, int enemies, int zones) {
    if (!seed) return {};
    return {seed, kRulesFree, (drops ? option::loot_tables : 0u) | (std::uint32_t(enemies) << 2) |
                                  (zones == 1 ? kLegacyDerangement : zones == 2 ? option::entrances_areas : 0u)};
}

} // namespace dw4::engine::randomizer
