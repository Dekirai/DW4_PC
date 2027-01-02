#pragma once

// The AFK mark (release 0.3.0): how long this machine's player has given no
// input. After kAwayAfter seconds the player counts as away, and an animated
// "zzZ" floats over the own Digimon and on everybody else's screen
// (overhead_labels.hpp mark_shown, wire.hpp Presence::away); the first input
// ends it.
//
// Judged from the real devices, not from the figure or the sealed pads:
// somebody writing in the chat or standing in a shop is not away, somebody an
// enemy pushes around is. Input is
//  - a controller: any button, a trigger past kTriggerPressed, a stick beyond
//    the game's own dead zone (kStickDeadzone per axis, as gamepad_input
//    reads it), for as long as it is held. A drifting stick inside the dead
//    zone is none. Every controller of this machine counts;
//  - the keyboard: a key down (repeats too), typed text, a key held;
//  - the mouse: a button down or held, the wheel, or a real movement (at
//    least kMouseTravel within kMouseSpan seconds). A mouse nudged by the
//    desk is none;
//  - a touch or a pen on the game's window or on the second screen;
//  - a chat line sent, whatever sent it.
// Focus, window and device events (a controller plugged in, its battery) are
// none, and neither is coming back to the app (nor the jump the mouse pointer
// makes then). Without the focus nothing counts as held: a key or a button
// let go in another window may never be reported here.
//
// Online only: the loop feeds it while a world session runs and calls start()
// every pass without one. Presentation only: nothing of it reaches the
// engine, the sealed record or a fingerprint. No thread of its own; `now` is
// the loop's steady clock in seconds everywhere.
#include "controls.hpp"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_mouse.h>

#include <cstdint>
#include <optional>
#include <string_view>

namespace dw4::game {

enum class IdleInput : std::uint8_t { pad, keyboard, mouse, touch, chat };
const char* idle_input_name(IdleInput kind); // "pad", "keyboard", "mouse", "touch", "chat"

class IdleTracker {
public:
    static constexpr double kAwayAfter = 300.0; // seconds without any input
    static constexpr float kMouseTravel = 40.0f; // window units from where the movement began
    static constexpr double kMouseSpan = 1.0;    // seconds; a longer movement begins again

    // `away_after`: development builds shorten it (DW4_AFK_SECONDS, read by
    // the loop); 0 or less: never away.
    explicit IdleTracker(double away_after = kAwayAfter) : away_after_(away_after) {}

    // The time starts now, as after an input; what the mouse did and the chat
    // counter are forgotten.
    void start(double now);
    // Every event of the loop's queue, before the chat box, a binding capture
    // or ImGui takes it. Controller buttons and axes are read by pad(), not
    // here.
    void event(const SDL_Event& event, double now);
    // Every pass, what is held down: SDL_GetKeyboardState's keys (null: none)
    // and SDL_GetMouseState's buttons (a finger's too: SDL makes one of it).
    // Not while another window has the focus (event() hears of it).
    void held(const bool* keys, int key_count, SDL_MouseButtonFlags buttons, double now);
    // Every pass, each controller as read_pad gives it, whoever has the input
    // (the game, the F1 menu, the chat).
    void pad(const GamepadState& state, double now);
    // Every pass, screen2_seconds_since_touch(): the Thor's lower screen is no
    // SDL window. Counts at the time of that touch.
    void second_screen_touch(double seconds_since, double now);
    // Every pass, Session::chat_lines_sent(): any change since the last pass
    // is a line sent. The first value after start() is only noted.
    void chat_lines(std::uint32_t sent, double now);
    // One input of a kind (the methods above; a test run's scripted pad).
    void input(IdleInput kind, double now);

    double idle_seconds(double now) const; // since the last input, never negative
    bool away(double now) const;
    std::optional<IdleInput> last() const { return last_; } // the last input's kind (none since start())

private:
    double away_after_;
    double input_at_ = 0;
    std::optional<IdleInput> last_;
    // The mouse movement being judged: where it is from its beginning, and
    // when it began.
    float moved_x_ = 0, moved_y_ = 0;
    std::optional<double> moving_since_;
    bool unfocused_ = false;     // another window has the focus: nothing is held
    bool focus_came_ = false;    // the focus came back: the pointer's next move is a jump
    bool touch_buttons_ = false; // the mouse button held is a finger's or a pen's
    std::optional<std::uint32_t> chat_lines_;
};

// Sand Labyrinth and Ancient Ruins: the two Dry Land pyramid dungeons.
// The ordinary away mark accepts a held attack. For a trip home only the
// own character's confirmed, player-controlled walking resets the clock.
class PyramidIdle {
public:
    enum class Action { none, warn, wait_for_guests, leave };
    static constexpr double kLimit = 15 * 60;
    static int floor_id(std::string_view stage);
    struct Feet {
        std::uint64_t frame;
        std::uint32_t life;
        float x, z;
    };
    bool active() const { return world_ != 0; }
    void stop_walking() { previous_.reset(); }
    void step(double now, Feet feet, std::string_view sequence, bool controlled, bool direction);
    // world 0 also resets the clock on leaving online play. A host must
    // wait for every other seat, including players on another floor.
    Action update(double now, std::uint32_t world, std::string_view stage, bool ready, bool host_with_guests);

private:
    double moved_at_ = 0;
    std::optional<Feet> previous_;
    float anchor_x_ = 0, anchor_z_ = 0;
    std::uint32_t world_ = 0;
    int floor_ = 0;
    bool warned_ = false, waiting_ = false, requested_ = false;
};

} // namespace dw4::game
