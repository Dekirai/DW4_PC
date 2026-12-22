#pragma once

// The weapon window: after a D-pad press that changes the weapon in play,
// the three socketed weapons stand for a moment over the player's own panel,
// the one in hand marked. The switch itself happens in the same step as
// always; the game never waits for the window and it takes no input.
//
// Trigger: the engine's observe-only port event weapon_switched. Only this
// machine's players get a window. Presentation only (hud_insert.hpp).
#include "game_font.hpp"
#include "hud_insert.hpp"
#include "hud_panel_items.hpp"
#include "stat_art.hpp"

#include "dw4/engine/managers.hpp"
#include "dw4/engine/port_events.hpp"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace dw4::game {

inline constexpr double kWeaponWindowSeconds = 1.5; // after the last accepted press
inline constexpr double kWeaponRefusedSeconds = 0.8; // after a refused one ("No other weapon ready")
inline constexpr double kWeaponWindowFade = 0.1;

struct WeaponCell {
    int device = -1;       // the device folder's index, -1 an empty socket
    std::string name, model;
    bool usable = false;   // the player meets its needs
    bool in_hand = false;  // socket 1
    StatIcon type = StatIcon::blade;
    std::optional<int> element; // the first medal with one among the weapon's own pockets (rank)
};
// The order of the cells (indices of the three sockets): the usable weapons
// in their cyclic order starting with the smallest device index, then the
// unusable, then the empty ones. It needs no memory, so every press shows
// the same row and right always moves the mark one cell to the right.
std::array<int, 3> weapon_cell_order(const std::array<int, 3>& devices, const std::array<bool, 3>& usable);
// A player's three cells in that order.
std::array<WeaponCell, 3> weapon_cells(const engine::Engine& engine, int slot);

// The window in the panel's own space (origin: the portrait ring's middle, y up).
struct WeaponWindowLook {
    float left = -40, right = 104, bottom = 42, top = 98;
    float cell_width = 46, cell_height = 38;
};

class WeaponWindowHud {
public:
    // One port event of a step (any kind). `now`: seconds of a steady clock.
    void observe(const engine::PortEvent& event, const LocalSlots& slots, double now);
    // Once a pass, before collect: the time runs out, and it closes at once
    // with a quick panel, a window, a talk, a stage change or a defeat.
    void update(const engine::Engine& engine, const LocalSlots& slots, double now);
    // The open windows' items, appended to `inserts` (anchor: the panel's HP digits).
    void collect(const HudContext& hud, std::vector<HudInsert>& inserts);
    // Any window is open (hud_zones: the panels then reach higher).
    bool open() const;
    void reset();

private:
    struct Window {
        bool open = false, refused = false;
        double opened = 0, until = 0;
    };
    std::array<Window, 4> windows_{};
};

} // namespace dw4::game
