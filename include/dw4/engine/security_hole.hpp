#pragma once

// The services at a Security Hole of 0.4.0 (play_rule::kHoleServices,
// Engine::play_rules): a player who stands on a pad that is on opens a window
// with the D-pad (Sell, Item Bank, Bits).
#include "dw4/engine/engine.hpp"
#include "dw4/pad.hpp"

namespace dw4::engine::hole {

// The window's button, the lobby fast travel's (nothing else in a field reads it).
inline constexpr std::uint32_t kButton = pad_button::down;
inline constexpr int kProgram = 12;
inline constexpr const char* kProgramName = "HOLE";

// Only lobby Fast Travel opens the form selector. It shares the window
// controls with the field services but has a separate entry and result.
inline constexpr int kLobbyProgram = 13;
inline constexpr const char* kLobbyProgramName = "LOBBY_DIGIVOLVE";
inline constexpr int kLobbyChoice = 900; // never a travel point or player

bool lobby_available(Engine& engine);
bool change_form(Engine& engine, int slot, int species);

// The powered mat at the player's feet. Unlike offered(), this remains true
// with the window open so that a service can check it again on confirmation.
bool on_pad(const Engine& engine, int slot);

// The pad (model_ctrl.cpp, beside the fast travel): slot pressed kButton alone
// while standing or walking with its own control, with bit 4 on. Opens the
// window; true when it took the press.
bool press(Engine& engine, int slot);

// Whether press() would open the window now, for the picture's hint (reads
// only, sends nothing).
bool offered(Engine& engine, int slot);

} // namespace dw4::engine::hole
