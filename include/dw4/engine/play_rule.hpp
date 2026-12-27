#pragma once

#include <cstdint>

namespace dw4::engine {

// The port's own play rules (0.4.0), one byte: Cheats::play_rules, latched at a
// stage load (Engine::play_rules). 0 is the original.
namespace play_rule {
inline constexpr std::uint8_t kFightRules = 1;   // the new fights: charge damage, slow turning, walking while charging, end-lag of buffs
inline constexpr std::uint8_t kQuickMenus = 2;   // the game's windows at double speed, fewer questions
inline constexpr std::uint8_t kHoleServices = 4; // the window at a Security Hole
inline constexpr std::uint8_t kSkipFilm = 8;     // no digivolution film after the Digi-Lab
inline constexpr std::uint8_t kOnline = kFightRules | kQuickMenus | kHoleServices; // for everybody online; the film is each device's own choice
inline constexpr std::uint8_t kAll = kOnline | kSkipFilm;
} // namespace play_rule

} // namespace dw4::engine
