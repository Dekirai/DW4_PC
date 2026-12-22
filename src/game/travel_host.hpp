#pragma once

// The host's side of the lobby fast travel (dw4/engine/lobby_travel.hpp):
// when a step may open the window, what the save state files keep of it, and
// the texts around it. Pure functions; game_main calls them.
#include "pad_family.hpp"

#include "dw4/engine/lobby_travel.hpp"
#include "dw4/pad.hpp"

#include <array>
#include <cstdint>
#include <string>

namespace dw4::game {

// Engine::step's `travel` for one live step: the switch is on, no LAN
// session (members of 0.3.0 compute the same steps: never there), a lobby
// stage this machine simulates alone (`members`: the players' machines in
// it, 1 offline) and the button is down in the step's own pads. Every other
// step passes false and is the step 0.3.0 computes.
inline bool travel_step(bool on, bool lan, bool lobby, int members, const std::array<PadSample, 4>& pads) {
    if (!on || lan || !lobby || members > 1) return false;
    for (const auto& pad : pads)
        if (pad.buttons & engine::travel::kButton) return true;
    return false;
}

// A save state file's step flags byte: 1 drawn, 2 legacy controls, and from
// version 3 on this one.
inline constexpr std::uint8_t kStepTravel = 4;
inline constexpr std::uint32_t kStateFileVersion = 2, kStateFileTravel = 3; // written as usual; the newest one read
// 0.3.0 reads up to version 2 and must refuse what it cannot replay: a step
// with the permission, or a stage that was entered at an arrival point only
// the travel table knows. Every other file stays version 2.
inline std::uint32_t state_file_version(bool travel_step_logged, std::int32_t arrival_point) {
    return travel_step_logged || arrival_point >= engine::travel::kFirstPoint ? kStateFileTravel : kStateFileVersion;
}

// Why F1's "Open fast travel" is grey, empty when it works.
inline std::string travel_refusal(bool on, bool lan, bool lobby, bool part) {
    if (lan) return "Not in LAN games.";
    if (!lobby) return "Only in the lobby.";
    if (!part) return "Not in the Commander Room.";
    if (!on) return "Lobby fast travel is off.";
    return {};
}

// The one hint after the update: the button player 1's device has for it, or
// the menu's button where the D-pad has no key (`console_menu`: F1 opens the
// console menu, whose pages have other names).
inline std::string travel_hint(const PromptFace& button, bool console_menu) {
    if (button.face != Face::none || !button.key.empty()) return "{DDOWN} Fast travel";
    return std::string("Fast travel: F1 > ") + (console_menu ? "General" : "Settings") + " > Open fast travel";
}

} // namespace dw4::game
