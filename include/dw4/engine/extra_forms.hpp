#pragma once

#include <array>
#include <string_view>

namespace dw4::engine::extra_forms {

// The 16 original rows and their on-card order are part of the retail format.
// Append stable IDs here. Never use an asset's position in a directory as its ID.
inline constexpr int first = 16;
inline constexpr int kuzuhamon = first;
inline constexpr int count = kuzuhamon + 1;
inline constexpr std::string_view name = "Kuzuhamon Maid Mode";
inline constexpr std::string_view short_name = "Kuzuhamon MM";
inline constexpr std::string_view actor = "p_agumon";
inline constexpr int actor_source = 0;
inline constexpr int stat_source = 7;   // Cl-Angemon's growth and technique families
inline constexpr int weapon_source = 0; // the attack sequences of the runtime actor

// Offline and on LAN a character has her once its own story has finished
// Normal: the flag Daemon's fall on that difficulty sets (stagBS06). No script
// clears it, so it stays through the Hard and Very Hard passes. Each player's
// record has its own story flags: one player's story never counts for another.
inline constexpr int normal_finished_flag = 406;

// DIGIMONNAME of the sixteen original rows.
inline constexpr std::array<std::string_view, first> original_models{
    "p_agumon", "p_vmon",  "p_girumon",  "p_dorumon",  "p_weregaru", "p_hekabut",   "p_wargrey",  "p_angelr",
    "p_beelzeb", "p_alpha", "p_bwargrey", "p_impdrafm", "p_impdrapm", "p_metalgaru", "p_dukecrim", "p_susanoo"};

} // namespace dw4::engine::extra_forms
