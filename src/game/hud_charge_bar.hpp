#pragma once

// The charge bar: how far a held attack is charged, a thin bar in the empty
// place beside the portrait ring of each of this machine's players. The
// original has one stage of 60 frames for every form and weapon and tells
// the full charge by a flash alone.
//
// Presentation only (hud_insert.hpp): read from the player's model and its
// action after the step. Partners' charges are never shown.
#include "hud_insert.hpp"
#include "hud_panel_items.hpp"

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace dw4::game {

struct ChargeState {
    enum class Phase : std::uint8_t { none, charging, full };
    Phase phase = Phase::none;
    float share = 0; // 0..1
};
// The rule. `sequence`: the player model's sequence, `wait`: its wait name
// ("" for none), `waiting`: the action's wait still runs (ActionRam::
// wait_state == 1; an ended wait leaves its timer in the map), `elapsed` and
// `end` the "WAIT" timer's time and end in any one unit (end <= 0: no
// timer). Charging in SQ_ATCK1's wait Atck02, full in Atck03.
ChargeState charge_state(std::string_view sequence, std::string_view wait, bool waiting, double elapsed, double end);
// A slot's charge now (none without a player model).
ChargeState player_charge(const engine::Engine& engine, int slot);

// The bar in the panel's own space (origin: the portrait ring's middle, y
// up, one unit a pixel of the 640 x 480 picture).
struct ChargeBarLook {
    float left = 42, right = 104, top = -1, bottom = -7;
    float frame = 1;                           // the light frame's width; twice that at full for kFullFlash
    engine::Vec4f back{0, 0, 0, 0.6f};         // R, G, B, A (the draw state's colour)
    engine::Vec4f edge{0.85f, 0.88f, 0.89f, 1};
    engine::Vec4f fill{0.91f, 0.78f, 0.47f, 1}; // #E8C878
    engine::Vec4f full{1, 0.98f, 0.94f, 1};     // near white
};
inline constexpr double kChargeFullFlash = 0.25; // seconds

class ChargeBarHud {
public:
    // The bars of this machine's players that charge now, appended to
    // `inserts` (anchor: the panel's HP digits, NumberCtrlManager::
    // geometry_node("hpnm", slot)). Four rectangles of hud_panel_items.hpp.
    void collect(const HudContext& hud, std::vector<HudInsert>& inserts);
    // A new stage or a new engine.
    void reset();

private:
    std::array<double, 4> full_since_{-1, -1, -1, -1}; // HudContext::now, -1 while not full
};

} // namespace dw4::game
