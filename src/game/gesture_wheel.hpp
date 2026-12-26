#pragma once

// The gesture wheel: eight places on an ellipse. Hold the wheel button, tilt
// the right stick, release; or tap it and choose with the stick or the D-pad;
// or hold the key and move the mouse; or the key, then 1-8.
//
// Host only, before the pads are sampled: while it is open its player's pad
// is neutral through the normal way (as while typing in the chat), and after
// it closed only what was held then stays neutral, each input until it was
// let go once. Never through HostView::show_menu (an open menu pauses the
// game offline) and never through HostView::pad_latch (it silences all four
// pads). The logic (gesture_wheel.cpp) knows no window and no device: the
// tests drive it with times and inputs; gesture_wheel_draw.cpp draws it.
#include "gesture_table.hpp"

#include "dw4/pad.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

struct ImFont;

namespace dw4::game {

struct GestureUi;
struct HostView;

// One pad as the wheel reads it, beside the game's own bindings.
struct GestureWheelPad {
    bool button = false;               // [gestures] pad is held (never while a game control has that button)
    bool up = false, left = false, right = false; // the D-pad
    bool play = false, close = false;  // the port's menu buttons (menu_keys: A and B)
    float aim_x = 0, aim_y = 0;        // the right stick, -1 to 1, up positive
    bool panel = false;                // L, R, Z or START is held as the game reads it: a panel may be on its way
};
struct GestureWheelInput {
    double now = 0;                    // seconds
    std::uint64_t tick = 0;            // the simulation's step count
    int delay = 0;                     // the session's input delay in steps (0: offline)
    std::array<GestureWheelPad, 4> pads{}; // player 1's with the keyboard's game keys (panel, D-pad, A and B)
    bool key = false;                  // [gestures] key is held (player 1)
    std::array<bool, kGesturePlaces> digits{}; // 1 to 8
    std::array<bool, kGesturePlaces> direct{}; // [gestures] key1 to key8 (never one that gesture_key_clash names)
    float mouse_x = 0, mouse_y = 0;    // the mouse's way since the last pass in window heights, down positive
    std::array<bool, 4> allowed{};     // may that player open it (and keep it open) now
};
struct GestureChoice {
    int player = 0;        // the pad: 0 to 3
    std::size_t place = 0; // 0 to 7, clockwise from the top
    bool operator==(const GestureChoice&) const = default;
};

// Who opens it: a press (never a button that was held already) of a player who
// is `allowed` and had no `panel` input for kPanelSteps (with a long input
// delay for that and two steps more); two at once: the lower player. One
// wheel at a time; the other's press goes to the game.
//   held (the button or key that opened it is down): the stick or the mouse
//     aims, letting go plays the aimed place, `close` leaves without one;
//   tapped (let go within kHoldSeconds with nothing aimed): the wheel stays,
//     the stick or the mouse aims and the aim stays, D-pad Left and Right step
//     it round (the first step shows the top place), `play` plays it;
//     `close`, D-pad Up, the wheel button or the key close it.
// The digits play at once in both. It closes without a choice as soon as its
// player is no longer `allowed`. Empty and grey places are given out too: the
// caller knows what they are.
class GestureWheel {
public:
    static constexpr double kHoldSeconds = 0.25;     // let go within this without an aim: a tap, it stays open
    static constexpr double kAimKeepSeconds = 0.15;  // the last aim counts this long after the stick sprang back
    static constexpr double kIdleSeconds = 8.0;      // a tapped wheel closes this long after the last input
    static constexpr std::uint64_t kPanelSteps = 12; // stays shut at least this long after L, R, Z or START
    static constexpr float kAimStart = 0.5f;         // the stick's way before it aims

    GestureWheel();
    ~GestureWheel();
    GestureWheel(const GestureWheel&) = delete;
    GestureWheel& operator=(const GestureWheel&) = delete;

    // Once a pass, after the devices were read and before the steps.
    void update(const GestureWheelInput& input);
    // The game's inputs of this pass: the open wheel's player is neutral; what
    // was held when it closed stays neutral until it is released once. Once a
    // pass after update(), with the pass's unfiltered inputs.
    void filter(std::array<HostPadInput, 4>& live);
    void close(); // without a choice, also one not taken yet (a menu, a new stage, a loaded state)

    bool open() const;
    int player() const;                       // whose wheel (0 to 3)
    bool held() const;                        // "Release to play", else the tapped wheel's line
    bool mouse() const;                       // the key opened it, so the mouse aims (hold_gesture_mouse)
    std::optional<std::size_t> aimed() const; // the bright place
    std::optional<GestureChoice> take_choice(); // once per choice, also a direct key's

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// The place a direction points at (up positive): eight sectors of 45 degrees,
// the first centred on straight up; nullopt inside the dead zone. A direction
// exactly on a border belongs to up, right, down or left. `aimed`: the place
// aimed so far; it stays up to 5 degrees past its border, so a stick held on
// one does not flicker between two.
std::optional<std::size_t> gesture_sector(float x, float y, float dead_zone, std::optional<std::size_t> aimed = std::nullopt);
// A place's label (its size in lines of 480) and its middle on the 640x480
// screen: an ellipse with the half axes 128 and 100, its centre at 44 % of the
// height. The whole wheel, labels and all, takes 360 x 226.
inline constexpr float kGesturePlaceWidth = 104, kGesturePlaceHeight = 26;
struct GesturePoint {
    float x = 0, y = 0;
};
GesturePoint gesture_place_point(std::size_t place);

// This pass's input from the window's devices (host_view.cpp); `allowed` and
// `delay` are the caller's to fill, `tick` the step count.
GestureWheelInput read_gesture_wheel_input(HostView& view, double now, std::uint64_t tick);
// Once a pass, after GestureWheel::update: while the mouse aims (`on`:
// GestureWheel::mouse) the window holds the pointer, so that its way counts at
// the screen's edge and beside the window too; then it is back where it was.
void hold_gesture_mouse(HostView& view, bool on);
// The wheel over the picture (nothing while it is closed). `name_player`: "P2"
// in the middle (several pads at this machine).
void draw_gesture_wheel(const GestureWheel& wheel, const GestureUi& ui, bool name_player, ImFont* font);

} // namespace dw4::game
