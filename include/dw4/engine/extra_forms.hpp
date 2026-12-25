#pragma once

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

} // namespace dw4::engine::extra_forms
