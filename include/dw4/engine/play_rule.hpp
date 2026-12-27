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
inline constexpr std::uint8_t kBankOverflow = 16;
inline constexpr std::uint8_t kStowBits = 32;
inline constexpr std::uint8_t kLobbyDigivolve = 64;
// Personal lobby choices never enter the rules of an online floor.
inline constexpr std::uint8_t kOnline = kFightRules | kQuickMenus | kHoleServices | kBankOverflow | kLobbyDigivolve;
inline constexpr std::uint8_t kAll = kOnline | kSkipFilm | kStowBits;
} // namespace play_rule

} // namespace dw4::engine
