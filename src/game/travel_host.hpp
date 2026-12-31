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
// session (the others compute the same steps: never there), a lobby
// stage this machine simulates alone (`members`: the players' machines in
// it, 1 offline) and the button is down in the step's own pads. Every other
// step passes false and is the step 0.3.1 computes.
inline bool travel_step(bool on, bool lan, bool lobby, int members, const std::array<PadSample, 4>& pads) {
    // LAN 55: the same shared first pad on every machine. A local comfort
    // setting must never decide which machines open the Challenges page.
    if (lan) return lobby && (pads[0].buttons & engine::travel::kButton);
    if (!on || !lobby || members > 1) return false;
    for (const auto& pad : pads)
        if (pad.buttons & engine::travel::kButton) return true;
    return false;
}

// A save state file's step flags byte: 1 drawn, 2 legacy controls, and from
// version 3 on this one.
inline constexpr std::uint8_t kStepTravel = 4;
// In every version: the step ran with the repairs of 0.3.2 (Engine::repairs).
// 0.3.1 wrote none, so its states replay as they were played.
inline constexpr std::uint8_t kStepRepairs = 8;
// Previous replays may contain Down on a boat or train. Never turn those
// presses into a vote or grant new story flags during replay.
inline constexpr std::uint8_t kStepRideShortcuts = 32;
inline constexpr std::uint32_t kStateFileVersion = 2, kStateFileTravel = 3; // ordinary and travel logs (run changes use 4)
// 0.3.1 reads up to version 2 and must refuse what it cannot replay: a step
// with the permission, or a stage that was entered at an arrival point only
// the travel table knows. Every other file stays version 2.
inline std::uint32_t state_file_version(bool travel_step_logged, std::int32_t arrival_point) {
    return travel_step_logged || arrival_point >= engine::travel::kFirstPoint ? kStateFileTravel : kStateFileVersion;
}

// A press this program makes on player 1's pad: F1's "Open fast travel", and a
// UI test run's. It is counted in steps, never in the engine's frames: those
// go back when a state is loaded, a session starts or the console restarts,
// and a press that waited for a frame number would then last for minutes, in
// the save state's log and on the other machines too.
struct FedPress {
    std::uint32_t buttons = 0;
    int steps = 0;
    void press(std::uint32_t pressed, int for_steps = 3) {
        buttons = pressed;
        steps = for_steps;
    }
    // The buttons for the step about to run; call it once for each step.
    std::uint32_t take() {
        if (steps <= 0) return 0;
        --steps;
        return buttons;
    }
    // Another engine took over: what is left of the press was not for it.
    void clear() { steps = 0; }
};

// Why F1's "Open fast travel" is grey, empty when it works. `answer`: what
// the button would do now (engine::travel::would_open, asked in a part only).
inline std::string travel_refusal(bool on, bool lan, bool lobby, bool part, engine::travel::Answer answer) {
    if (lan) return "Not in LAN games.";
    if (!lobby) return "Only in the lobby.";
    if (!part) return "Not in the Commander Room.";
    if (!on) return "Lobby fast travel is off.";
    if (answer == engine::travel::Answer::closed) return "Not from this corridor.";
    if (answer == engine::travel::Answer::busy) return "Not now: a window is open or somebody is busy.";
    return {};
}

// The one hint after the update: the button player 1's device has for it, or
// the menu's button where the D-pad has no key (`console_menu`: F1 opens the
// console menu, whose pages have other names).
inline std::string travel_hint(const PromptFace& button, bool console_menu) {
    if (button.face != Face::none || !button.key.empty()) return "{DDOWN} Fast travel";
    return std::string("Fast travel: F1 > ") + (console_menu ? "General" : "Settings") + " > Open fast travel";
}

// The hint on a Security Hole (dw4/engine/security_hole.hpp), the first times.
inline std::string hole_hint(const PromptFace& button) {
    if (button.face != Face::none || !button.key.empty()) return "{DDOWN} Sell, item bank and more";
    return "D-pad Down (F1 > Controls): sell, item bank and more";
}

} // namespace dw4::game
