#pragma once

// The weapon window: after a D-pad press that changes the weapon in play,
// the three socketed weapons stand for a moment over the player's own panel,
// the one in hand marked. The switch itself happens in the same step as
// always; the game never waits for the window and it takes no input.
//
// Trigger: the engine's observe-only port event weapon_switched. Only this
// machine's players get a window. Presentation only (hud_insert.hpp).
#include "address_key.hpp"
#include "game_font.hpp"
#include "hud_insert.hpp"
#include "hud_panel_items.hpp"
#include "stat_art.hpp"

#include "dw4/engine/managers.hpp"
#include "dw4/engine/port_events.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::game {

inline constexpr double kWeaponWindowSeconds = 1.5; // after the last accepted press
inline constexpr double kWeaponRefusedSeconds = 0.8; // after a refused one ("No other weapon ready")
inline constexpr double kWeaponWindowFade = 0.1;
// What the window says after a refused press (the original only has its error
// sound). A text of the port in the game's font: a language pack translates
// it by its English text like any other line (docs/L10N.md).
inline constexpr std::string_view kNoOtherWeapon = "No other weapon ready";

struct WeaponCell {
    int device = -1;       // the device folder's index, -1 an empty socket
    std::string name, model; // the table's NAME (game text, the disc's sword picture in front) and MODEL
    bool usable = false;   // the player meets its needs
    bool in_hand = false;  // socket 1
    StatIcon type = StatIcon::blade;
    std::optional<int> element; // the first medal with one among the weapon's own pockets (rank): 0 fire, 1 ice, 2 thunder, 3 dark
    int rank = 0;               // its open pockets ("Mods"), 0..5
    engine::Vec3f colour{0.9f, 0.9f, 0.9f}; // the game's name colour by its value (device_color)
};
// The order of the cells (indices of the three sockets): the usable weapons
// in their cyclic order starting with the smallest device index, then the
// unusable, then the empty ones. It needs no memory, so every press shows
// the same row and right always moves the mark one cell to the right.
std::array<int, 3> weapon_cell_order(const std::array<int, 3>& devices, const std::array<bool, 3>& usable);
// The element a weapon of `rank` gives an attack: `medals` is the element of
// each shared weapon pocket (none: empty, or a medal without one), and only
// the first `rank` pockets work. The simulation's own rule: recalc_player,
// combat.cpp (attack_zokusei).
std::optional<int> weapon_element(std::span<const std::optional<int>> medals, int rank);
// A player's three cells in that order.
std::array<WeaponCell, 3> weapon_cells(const engine::Engine& engine, int slot);

// The window in the panel's own space (origin: the portrait ring's middle, y up).
struct WeaponWindowLook {
    float left = -40, right = 104, bottom = 42, top = 98;
    float cell_width = 46, cell_height = 38;
    float cell_foot = 44;            // the cells' lower edge
    float frame = 1.5f;              // the frame around the weapon in hand
    float mark_width = 8, mark_height = 4.5f; // the triangle under that frame's upper edge
    float picture = 28;              // the type's picture, in the cell's middle
    float element = 12, element_gap = 2; // the element's picture, in the lower right corner
    float text_left = 5;             // the line's distance from the window's left edge
    float text_foot = 87, cap_height = 8; // the capitals' foot and height
    float name_width = 104;          // a longer name is squeezed
    float dot = 3.5f, dot_gap = 2;   // five squares, as many lit as the weapon has pockets open
    float dim = 0.4f;                // the brightness of a weapon the player cannot use
    engine::Vec4f back{0, 0, 0, 0.6f}; // R, G, B, A
    engine::Vec4f cell{0.30f, 0.36f, 0.47f, 0.55f}, empty{0.16f, 0.18f, 0.23f, 0.45f};
    engine::Vec4f bright{0.96f, 0.98f, 1, 1};     // the frame, the triangle, the lit squares
    engine::Vec4f unlit{0.45f, 0.48f, 0.55f, 0.6f}; // the other squares
    engine::Vec4f text{0.9f, 0.9f, 0.9f, 1};      // the refused press's line: the game's grey
};
// The box of the cell at a place of the row (0..2). One cell alone (a refused
// press) stands at place 1.
PanelBox weapon_cell_box(const WeaponWindowLook& look, int place);
// How far the window is faded in (0..1): kWeaponWindowFade after it opened
// and before it ends.
float weapon_window_alpha(double now, double opened, double until);
// Everything in the window but its texts, appended to `out` in drawing order:
// the backing, the cells, the types' pictures, the frame and the triangle of
// the weapon in hand, the pockets' squares. `refused`: the weapon in hand
// alone, without squares.
void weapon_window_shapes(const engine::DrawItem& anchor, const std::array<WeaponCell, 3>& cells, bool refused, float alpha,
                          const WeaponWindowLook& look, std::vector<engine::DrawItem>& out);
// Whether a slot's window must go now: no player there or a defeated one, a
// quick panel, a window (the status, a shop), a keeper's sign over the panel
// (sign_box_stands), a talk or another scene that holds the player, a stage
// change.
bool weapon_window_blocked(const engine::Engine& engine, int slot);

class WeaponWindowHud {
public:
    // One port event of a step (any kind). `now`: seconds of a steady clock.
    void observe(const engine::PortEvent& event, const LocalSlots& slots, double now);
    // Once a pass, before collect: the time runs out, and it closes at once
    // with a quick panel, a window, a sign, a talk, a stage change or a defeat.
    void update(const engine::Engine& engine, const LocalSlots& slots, double now);
    // The open windows' items, appended to `inserts` (anchor: the panel's HP digits).
    void collect(const HudContext& hud, std::vector<HudInsert>& inserts);
    // Any window is open (hud_zones: the panels then reach higher).
    bool open() const;
    // The same for one slot, and whether its press was refused (tests).
    bool open(int slot) const { return slot >= 0 && slot < 4 && windows_[std::size_t(slot)].open; }
    bool refused(int slot) const { return open(slot) && windows_[std::size_t(slot)].refused; }
    const WeaponWindowLook& look() const { return look_; }
    void reset();
    void drop_picture() { release_list(items_); }

private:
    // The line on top: the name of the weapon in hand or kNoOtherWeapon, in
    // the display language.
    struct Title {
        std::u16string text;
        float x_scale = 1, width = 0; // width: panel units, squeezed
        AddressKey font, binding;
        GameTextLine line;
    };
    struct Window {
        bool open = false, refused = false;
        double opened = 0, until = 0;
        // A press came since `cells` and `title` were read. (They are read
        // once a press and not every picture: a lookup walks its whole table.)
        bool stale = false;
        std::array<WeaponCell, 3> cells{};
        Title title;
    };
    void read_title(const engine::Engine& engine, const engine::FontImage& font, Window& window) const;
    void texts(const engine::DrawItem& anchor, const engine::FontImage& font, Window& window, float alpha, std::vector<engine::DrawItem>& out);
    WeaponWindowLook look_;
    std::array<Window, 4> windows_{};
    std::array<GameTextLine, 4> elements_; // the font's own pictures: fire, ice, thunder, dark
    std::vector<engine::DrawItem> items_;
};

} // namespace dw4::game
