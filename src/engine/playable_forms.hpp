#pragma once

#include "dw4/engine/managers.hpp"

namespace dw4::engine::playable_forms {

inline bool granted(const GameSystem::PlayerSlot& player) {
    const auto grant = player.base_isuse.find(extra_forms::kuzuhamon);
    return grant != player.base_isuse.end() && grant->second == 1;
}

// A carry is a progression record, never an authorization. An active form
// also needs its own row and the canonical actor when restoring player RAM.
inline bool admissible(const GameSystem::PlayerSlot& player, bool authorized) {
    constexpr int form = extra_forms::kuzuhamon;
    if (player.stats.species >= extra_forms::count) return false;
    if (player.stats.species == form && (player.digimon != extra_forms::actor || !granted(player))) return false;
    const auto grant = player.base_isuse.find(form);
    if (grant == player.base_isuse.end() || grant->second == 0) {
        if (player.base_level[form] != 1 || player.base_exp[form] != 0) return false;
        for (const int skill : player.base_skill[form]) if (skill != 1) return false;
        for (const int boost : player.base_upcnt[form]) if (boost != 0) return false;
        return true;
    }
    if (!authorized || grant->second != 1 || player.base_level[form] < 1 || player.base_level[form] > 999 ||
        player.base_exp[form] < 0) return false;
    for (const int skill : player.base_skill[form]) if (skill < 0 || skill > 9999) return false;
    for (const int boost : player.base_upcnt[form]) if (boost < 0 || boost > 99999) return false;
    return true;
}

// Access requires both a local progression row and, online, the slot's
// independent server permission. A private save cannot supply the latter.
inline int limit(bool enabled, const GameSystem::PlayerSlot& player) {
    return enabled && granted(player) ? extra_forms::count : extra_forms::first;
}

inline int reached(const Engine& engine, int slot, const GameSystem::PlayerSlot& player, int species) {
    if (species >= extra_forms::first) return species < limit(engine.extra_forms_enabled(slot), player);
    const auto found = player.base_isuse.find(species);
    return found != player.base_isuse.end() ? found->second : 0;
}

// Keep the native form ID in player RAM. Only lookups in the original game
// data and calls out to the stage scripts need one of the original 16 rows.
constexpr int stat_row(int species) {
    return species == extra_forms::kuzuhamon ? extra_forms::stat_source : species;
}

// Keep the level and rank gates of the fifth slot, but learn Impact using
// Blast skill. Never rewrite the shared table or the saved skills.
constexpr int technique(int species, int slot, int base) {
    return species == extra_forms::kuzuhamon && slot == 5 ? 25 : base;
}

constexpr int weapon_row(int species) {
    return species == extra_forms::kuzuhamon ? extra_forms::weapon_source : species;
}

inline constexpr std::string_view extra_capsule = "p_kuzuhamon_mm";
inline bool admissible(const GameSystem& sys, std::uint8_t mask) {
    for (std::size_t s = 0; s < sys.players.size(); ++s) {
        const auto& p = sys.players[s];
        const bool allowed = p.joined && (mask & (1u << s));
        if (!admissible(p, allowed) || (sys.bit_chips[s].digimon == extra_capsule && !granted(p))) return false;
    }
    return true;
}

// BKCHIPNAME distinguishes the form that lost the EXP even when the actor
// name is shared. Only this internal key is used by the capsule's RAISE.
inline std::string_view capsule_key(const GameSystem::PlayerSlot& player) {
    if (player.stats.species == extra_forms::kuzuhamon) return extra_capsule;
    return player.digimon;
}

} // namespace dw4::engine::playable_forms
