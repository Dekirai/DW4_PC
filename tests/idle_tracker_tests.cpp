// The AFK mark's clock (src/game/idle_tracker): five minutes without any
// input of this machine's player, and what counts as one, from made-up SDL
// events and controller states (no device, no window). What must not count is
// checked as carefully as what must: a drifting stick, a mouse the desk
// nudges and the window's focus would keep the mark off or end it.
#include "../src/game/idle_tracker.hpp"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_pen.h>
#include <SDL3/SDL_touch.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>


namespace {
using namespace dw4::game;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

constexpr double kStart = 5000.0; // (a steady clock starts anywhere)

// A tracker whose time began at kStart.
IdleTracker started(double away_after = IdleTracker::kAwayAfter) {
    IdleTracker idle{away_after};
    idle.start(kStart);
    return idle;
}

SDL_Event of_type(Uint32 type) {
    SDL_Event event{};
    event.type = type;
    return event;
}
SDL_Event motion(float x, float y, SDL_MouseID which = 0) {
    SDL_Event event = of_type(SDL_EVENT_MOUSE_MOTION);
    event.motion.which = which;
    event.motion.xrel = x;
    event.motion.yrel = y;
    return event;
}
SDL_Event button(SDL_MouseID which = 0) {
    SDL_Event event = of_type(SDL_EVENT_MOUSE_BUTTON_DOWN);
    event.button.which = which;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.down = true;
    return event;
}
SDL_Event finger(Uint32 type, SDL_TouchID touch = 3) {
    SDL_Event event = of_type(type);
    event.tfinger.touchID = touch;
    return event;
}
GamepadState axis(SDL_GamepadAxis which, int value) {
    GamepadState state;
    state.axes[std::size_t(which)] = std::int16_t(value);
    return state;
}

// The input ends the mark and starts the five minutes again; its kind is
// the one named.
void counts(const std::string& what, IdleInput kind, const std::function<void(IdleTracker&, double)>& feed) {
    auto idle = started();
    const double at = kStart + 400.0;
    check(idle.away(at), what + ": away before it");
    feed(idle, at);
    check(!idle.away(at) && idle.idle_seconds(at) < 0.001, what + ": it ends the mark at once");
    check(idle.last() == kind, what + ": counted as " + (idle.last() ? idle_input_name(*idle.last()) : "nothing"));
    check(!idle.away(at + 299.9) && idle.away(at + 300.0), what + ": the five minutes start again");
}
void counts_not(const std::string& what, const std::function<void(IdleTracker&, double)>& feed) {
    auto idle = started();
    const double at = kStart + 400.0;
    feed(idle, at);
    check(idle.away(at) && idle.idle_seconds(at) == 400.0 && !idle.last(), what + ": no input");
}

void threshold() {
    auto idle = started();
    check(!idle.last(), "no input since the start");
    check(idle.idle_seconds(kStart) == 0 && !idle.away(kStart), "the start counts like an input");
    check(!idle.away(kStart + 299.9), "not away before five minutes");
    check(idle.away(kStart + 300.0) && idle.away(kStart + 100000.0), "away from five minutes on");
    check(idle.idle_seconds(kStart - 10.0) == 0, "never a negative time");
    idle.input(IdleInput::pad, kStart + 310.0);
    check(!idle.away(kStart + 310.0) && idle.idle_seconds(kStart + 311.0) == 1.0, "an input ends it");
    idle.input(IdleInput::mouse, kStart + 305.0);
    check(idle.idle_seconds(kStart + 311.0) == 1.0, "an older time does not turn the clock back");

    idle.start(kStart + 900.0);
    check(!idle.away(kStart + 900.0) && !idle.last() && idle.away(kStart + 1200.0), "a new start: the time begins again, nothing noted");

    auto shorter = started(5.0);
    check(!shorter.away(kStart + 4.9) && shorter.away(kStart + 5.0), "a development build's shorter time");
    check(!started(0.0).away(kStart + 1e6) && !started(-1.0).away(kStart + 1e6), "0 or less: never away");

    const std::array<std::pair<IdleInput, const char*>, 5> names = {{{IdleInput::pad, "pad"},
                                                                    {IdleInput::keyboard, "keyboard"},
                                                                    {IdleInput::mouse, "mouse"},
                                                                    {IdleInput::touch, "touch"},
                                                                    {IdleInput::chat, "chat"}}};
    for (const auto& [kind, name] : names) check(std::string(idle_input_name(kind)) == name, std::string("the kind's name: ") + name);
}

void controllers() {
    for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b)
        counts("controller button " + std::to_string(b), IdleInput::pad, [&](IdleTracker& idle, double now) {
            GamepadState state;
            state.buttons[std::size_t(b)] = true;
            idle.pad(state, now);
        });
    for (const auto trigger : {SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER}) {
        counts("a pulled trigger", IdleInput::pad, [&](IdleTracker& idle, double now) { idle.pad(axis(trigger, kTriggerPressed + 1), now); });
        counts_not("a trigger that rests a little pulled", [&](IdleTracker& idle, double now) { idle.pad(axis(trigger, kTriggerPressed), now); });
    }
    // The dead zone is the game's.
    for (const auto stick : {SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY}) {
        for (const int value : {6554, -6554, 20000, 32767, -32768})
            counts("a stick axis at " + std::to_string(value), IdleInput::pad,
                   [&](IdleTracker& idle, double now) { idle.pad(axis(stick, value), now); });
        for (const int value : {0, 1500, -4000, 6553, -6553})
            counts_not("a drifting stick axis at " + std::to_string(value), [&](IdleTracker& idle, double now) { idle.pad(axis(stick, value), now); });
    }
    counts_not("a stick that drifts on both axes", [](IdleTracker& idle, double now) {
        GamepadState state;
        for (const auto stick : {SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY})
            state.axes[std::size_t(stick)] = 6500;
        idle.pad(state, now);
    });

    // What moves the Digimon or the camera is an input, what does not is none.
    const Settings settings;
    for (const auto stick : {SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY})
        for (int value = -32768; value <= 32767; value += 37) {
            const auto state = axis(stick, value);
            const auto in = gamepad_input(settings, state);
            const bool moves = in.stick.x != 0 || in.stick.y != 0 || in.c_stick.x != 0 || in.c_stick.y != 0;
            auto idle = started();
            idle.pad(state, kStart + 400.0);
            check(moves != idle.away(kStart + 400.0), "a stick axis at " + std::to_string(value) + ": as gamepad_input takes it");
        }

    // Drift for hours keeps nobody present; a second controller at rest
    // takes nothing back.
    auto idle = started();
    for (double t = 0; t < 400.0; t += 0.5) idle.pad(axis(SDL_GAMEPAD_AXIS_LEFTX, t < 200.0 ? 5000 : -6000), kStart + t);
    check(idle.away(kStart + 400.0), "away in spite of the drift");
    idle.pad(axis(SDL_GAMEPAD_AXIS_LEFTY, 30000), kStart + 401.0);
    idle.pad({}, kStart + 401.0);
    check(!idle.away(kStart + 401.0), "the first controller's stick counts, the second one rests");
    // Held for six minutes (running along): an input all the time.
    for (double t = 401.0; t < 800.0; t += 0.5) idle.pad(axis(SDL_GAMEPAD_AXIS_LEFTY, 30000), kStart + t);
    check(!idle.away(kStart + 800.0), "a held stick");
}

void keyboard() {
    counts("a key", IdleInput::keyboard, [](IdleTracker& idle, double now) { idle.event(of_type(SDL_EVENT_KEY_DOWN), now); });
    counts("a repeated key", IdleInput::keyboard, [](IdleTracker& idle, double now) {
        SDL_Event event = of_type(SDL_EVENT_KEY_DOWN);
        event.key.repeat = true;
        idle.event(event, now);
    });
    counts("typed text", IdleInput::keyboard, [](IdleTracker& idle, double now) {
        SDL_Event event = of_type(SDL_EVENT_TEXT_INPUT);
        event.text.text = "a";
        idle.event(event, now);
    });
    counts("an input method's text", IdleInput::keyboard, [](IdleTracker& idle, double now) {
        SDL_Event event = of_type(SDL_EVENT_TEXT_EDITING);
        event.edit.text = "ka";
        idle.event(event, now);
    });
    counts_not("an input method that starts or ends", [](IdleTracker& idle, double now) {
        SDL_Event event = of_type(SDL_EVENT_TEXT_EDITING);
        idle.event(event, now);
        event.edit.text = "";
        idle.event(event, now);
    });
    std::array<bool, SDL_SCANCODE_COUNT> keys{};
    counts_not("no key held", [&](IdleTracker& idle, double now) {
        idle.held(keys.data(), int(keys.size()), 0, now);
        idle.held(nullptr, 0, 0, now);
    });
    keys[SDL_SCANCODE_W] = true;
    counts("a held key", IdleInput::keyboard, [&](IdleTracker& idle, double now) { idle.held(keys.data(), int(keys.size()), 0, now); });
    // (The loop asks the whole array: the last key too.)
    keys = {};
    keys.back() = true;
    counts("the last key", IdleInput::keyboard, [&](IdleTracker& idle, double now) { idle.held(keys.data(), int(keys.size()), 0, now); });
}

void mouse() {
    counts("a mouse button", IdleInput::mouse, [](IdleTracker& idle, double now) { idle.event(button(), now); });
    counts("a held mouse button", IdleInput::mouse, [](IdleTracker& idle, double now) { idle.held(nullptr, 0, SDL_BUTTON_LMASK, now); });
    counts("the wheel", IdleInput::mouse, [](IdleTracker& idle, double now) { idle.event(of_type(SDL_EVENT_MOUSE_WHEEL), now); });
    counts("a movement", IdleInput::mouse, [](IdleTracker& idle, double now) {
        for (int i = 0; i < 5; ++i) idle.event(motion(8, 0), now - 0.1 + i * 0.025);
    });
    counts("a diagonal movement", IdleInput::mouse, [](IdleTracker& idle, double now) { idle.event(motion(-30, 30), now); });
    counts_not("a nudge", [](IdleTracker& idle, double now) {
        idle.event(motion(20, 5), now - 0.1);
        idle.event(motion(15, -3), now);
    });
    counts_not("a desk that shakes", [](IdleTracker& idle, double now) {
        // (To and fro: 600 units of way, never far from where it began.)
        for (int i = 0; i < 40; ++i) idle.event(motion(i % 2 ? -15.0f : 15.0f, 0), now - 0.8 + i * 0.02);
    });
    counts_not("nudges one after the other", [](IdleTracker& idle, double now) {
        for (int i = 10; i >= 0; --i) idle.event(motion(25, 0), now - i * 1.1);
    });
    counts_not("a pointer that creeps", [](IdleTracker& idle, double now) {
        // (30 units a second for a minute: it begins again every second.)
        for (int i = 600; i >= 0; --i) idle.event(motion(3, 0), now - i * 0.1);
    });
    counts_not("a button let go", [](IdleTracker& idle, double now) { idle.event(of_type(SDL_EVENT_MOUSE_BUTTON_UP), now); });
    // The movement judged is forgotten by a start.
    auto idle = started();
    idle.event(motion(35, 0), kStart + 0.1);
    idle.start(kStart + 0.2);
    idle.event(motion(35, 0), kStart + 0.3);
    check(!idle.last(), "a new start: half a movement is none");
}

void touch() {
    counts("a touch", IdleInput::touch, [](IdleTracker& idle, double now) { idle.event(finger(SDL_EVENT_FINGER_DOWN), now); });
    counts("a finger that moves", IdleInput::touch, [](IdleTracker& idle, double now) { idle.event(finger(SDL_EVENT_FINGER_MOTION), now); });
    counts("a finger lifted", IdleInput::touch, [](IdleTracker& idle, double now) { idle.event(finger(SDL_EVENT_FINGER_UP), now); });
    counts_not("a touch the system cancels", [](IdleTracker& idle, double now) { idle.event(finger(SDL_EVENT_FINGER_CANCELED), now); });
    // SDL makes a mouse out of a finger: a touch all the same, also held.
    counts("a finger's mouse button", IdleInput::touch, [](IdleTracker& idle, double now) {
        idle.event(button(SDL_TOUCH_MOUSEID), now);
        idle.held(nullptr, 0, SDL_BUTTON_LMASK, now);
    });
    counts("a mouse button after a finger's", IdleInput::mouse, [](IdleTracker& idle, double now) {
        idle.event(button(SDL_TOUCH_MOUSEID), now - 1.0);
        idle.event(button(), now);
        idle.held(nullptr, 0, SDL_BUTTON_LMASK, now);
    });
    // And a finger out of a mouse, which has its own rule for small moves.
    counts_not("a mouse's finger", [](IdleTracker& idle, double now) {
        idle.event(finger(SDL_EVENT_FINGER_MOTION, SDL_MOUSE_TOUCHID), now);
        idle.event(motion(500, 0, SDL_TOUCH_MOUSEID), now);
        idle.event(motion(500, 0, SDL_PEN_MOUSEID), now);
    });
    counts("a pen", IdleInput::touch, [](IdleTracker& idle, double now) { idle.event(of_type(SDL_EVENT_PEN_DOWN), now); });
    counts("a pen's button", IdleInput::touch, [](IdleTracker& idle, double now) { idle.event(of_type(SDL_EVENT_PEN_BUTTON_DOWN), now); });
    counts("a pen that draws", IdleInput::touch, [](IdleTracker& idle, double now) {
        SDL_Event event = of_type(SDL_EVENT_PEN_MOTION);
        event.pmotion.pen_state = SDL_PEN_INPUT_DOWN;
        idle.event(event, now);
    });
    counts_not("a pen above the tablet", [](IdleTracker& idle, double now) {
        idle.event(of_type(SDL_EVENT_PEN_PROXIMITY_IN), now);
        idle.event(of_type(SDL_EVENT_PEN_MOTION), now);
    });

    // The second screen says how long ago its touch was, every pass.
    counts("a touch on the second screen", IdleInput::touch, [](IdleTracker& idle, double now) { idle.second_screen_touch(0.0, now); });
    counts_not("a second screen never touched", [](IdleTracker& idle, double now) { idle.second_screen_touch(1e9, now); });
    counts_not("a second screen touched before the start", [](IdleTracker& idle, double now) { idle.second_screen_touch(400.5, now); });
    auto idle = started();
    for (double t = 10.0; t <= 320.0; t += 0.5) idle.second_screen_touch(t - 10.0, kStart + t);
    check(!idle.away(kStart + 309.9) && idle.away(kStart + 310.0), "one touch counts once, at its own time");
    idle.input(IdleInput::pad, kStart + 330.0);
    idle.second_screen_touch(320.0, kStart + 330.0);
    check(idle.last() == IdleInput::pad && idle.idle_seconds(kStart + 330.0) == 0, "an old touch takes nothing back");
}

void chat() {
    counts("a chat line sent", IdleInput::chat, [](IdleTracker& idle, double now) {
        idle.chat_lines(77, now - 0.1);
        idle.chat_lines(78, now);
    });
    counts("a counter that starts over", IdleInput::chat, [](IdleTracker& idle, double now) {
        idle.chat_lines(0xFFFFFFFFu, now - 0.1);
        idle.chat_lines(1, now);
    });
    counts_not("a counter that stands", [](IdleTracker& idle, double now) {
        for (int i = 100; i >= 0; --i) idle.chat_lines(77, now - i);
    });
    // Another session's counter starts anywhere.
    auto idle = started();
    idle.chat_lines(5, kStart + 1.0);
    idle.start(kStart + 2.0);
    idle.chat_lines(900, kStart + 3.0);
    check(!idle.last(), "a new session's counter is only noted");
}

void focus_and_devices() {
    counts_not("events that are no input", [](IdleTracker& idle, double now) {
        for (const Uint32 type :
             {SDL_EVENT_KEY_UP, SDL_EVENT_WINDOW_FOCUS_LOST, SDL_EVENT_WINDOW_FOCUS_GAINED, SDL_EVENT_WINDOW_MOUSE_ENTER, SDL_EVENT_WINDOW_MOUSE_LEAVE,
              SDL_EVENT_WINDOW_RESIZED, SDL_EVENT_WINDOW_MOVED, SDL_EVENT_DISPLAY_ORIENTATION, SDL_EVENT_DID_ENTER_FOREGROUND, SDL_EVENT_GAMEPAD_ADDED,
              SDL_EVENT_GAMEPAD_REMOVED, SDL_EVENT_JOYSTICK_BATTERY_UPDATED, SDL_EVENT_KEYBOARD_ADDED, SDL_EVENT_MOUSE_ADDED,
              SDL_EVENT_CLIPBOARD_UPDATE, SDL_EVENT_SCREEN_KEYBOARD_SHOWN})
            idle.event(of_type(type), now);
        // (The axis events of a drifting stick: pad() judges the controllers.)
        SDL_Event event = of_type(SDL_EVENT_GAMEPAD_AXIS_MOTION);
        event.gaxis.value = 5000;
        idle.event(event, now);
    });
    counts_not("the pointer's jump when the window comes back", [](IdleTracker& idle, double now) {
        idle.event(of_type(SDL_EVENT_WINDOW_FOCUS_LOST), now - 5.0);
        idle.event(of_type(SDL_EVENT_WINDOW_FOCUS_GAINED), now);
        idle.event(motion(700, -300), now);
        idle.event(motion(10, 0), now);
    });
    counts("the mouse after the window came back", IdleInput::mouse, [](IdleTracker& idle, double now) {
        idle.event(of_type(SDL_EVENT_WINDOW_FOCUS_GAINED), now - 0.5);
        idle.event(motion(700, -300), now - 0.5);
        idle.event(motion(45, 0), now);
    });
    std::array<bool, SDL_SCANCODE_COUNT> keys{};
    keys[SDL_SCANCODE_A] = true;
    counts_not("what another window took over", [&](IdleTracker& idle, double now) {
        // (A button let go over another window may stay down in SDL's state.)
        idle.event(of_type(SDL_EVENT_WINDOW_FOCUS_LOST), now - 1.0);
        idle.held(keys.data(), int(keys.size()), SDL_BUTTON_LMASK, now);
    });
    counts("a key held after the window came back", IdleInput::keyboard, [&](IdleTracker& idle, double now) {
        idle.event(of_type(SDL_EVENT_WINDOW_FOCUS_LOST), now - 1.0);
        idle.event(of_type(SDL_EVENT_WINDOW_FOCUS_GAINED), now);
        idle.held(keys.data(), int(keys.size()), 0, now);
    });
    // A controller is read without the focus too: what SDL hands out counts.
    counts("a controller without the focus", IdleInput::pad, [](IdleTracker& idle, double now) {
        idle.event(of_type(SDL_EVENT_WINDOW_FOCUS_LOST), now - 1.0);
        idle.pad(axis(SDL_GAMEPAD_AXIS_LEFTX, 32767), now);
    });
}
void pyramid() {
    using Action = PyramidIdle::Action;
    for (const auto* stage : {"dng204b1", "dng204b2", "dng205b1", "dng205b2", "dng205b3"}) {
        PyramidIdle idle;
        const auto step = [&](double elapsed, bool ready = true, bool guests = false) {
            return idle.update(kStart + elapsed, 42, stage, ready, guests);
        };
        check(step(0) == Action::none, "start when entering a pyramid");
        idle.step(kStart + 838, {1, 1, 0, 0}, "SQ_ATCK1", true, true);
        idle.step(kStart + 839, {2, 1, 2, 0}, "SQ_ATCK1", true, true);
        check(step(839) == Action::none && step(840) == Action::warn, "one minute warning despite held attack");
        check(step(899) == Action::none, "do not repeat warning");
        check(step(900, false) == Action::none, "wait for save or transition");
        check(step(901, true, true) == Action::wait_for_guests, "do not send guests home");
        check(step(902, true, true) == Action::none, "do not repeat guest warning");
        check(step(903) == Action::leave && step(904) == Action::none, "one request when alone");
    }

    PyramidIdle idle;
    const auto step = [&](double now, const char* stage = "dng204b1", unsigned world = 1) {
        return idle.update(now, world, stage, true, false);
    };
    check(step(0) == Action::none && step(900) == Action::leave, "exact threshold for solo or guest");
    check(step(910, "dng204b2") == Action::none, "change floor");
    check(step(1810, "dng204b2", 2) == Action::none, "new instance");
    check(step(2710, "dng205b2", 2) == Action::none, "same floor number in the other dungeon");
    check(step(3610, "dng205b2", 0) == Action::none, "offline");
    for (const auto* stage : {"stag0201", "stag0202", "dng204b3", "dng205b4", "dng206f1", "dngq3b1e", "stagml11"})
        check(step(3700, stage) == Action::none && step(4700, stage) == Action::none, "unrelated stage");
    check(step(5000) == Action::none, "reenter");
    check(step(5840) == Action::warn, "warn before moving");
    for (unsigned i = 0; i <= 8; ++i)
        idle.step(5899, {i, 1, 0, float(i) / 8}, "SQ_WALK", true, true);
    check(step(5900) == Action::none, "small controlled steps accumulate to real walking");
    check(step(6739) == Action::warn, "restart warning only after walking");
    for (unsigned i = 9; i < 200; ++i)
        idle.step(6798, {i, 1, 0, i % 2 ? 1.1f : 0.9f}, "SQ_WALK", true, true);
    check(step(6799) == Action::leave, "pressing against a wall with jitter does not count");
    const auto still_idle = [&](std::string_view sequence, bool control, bool direction, const char* why) {
        PyramidIdle check_idle;
        check_idle.update(0, 1, "dng205b3", true, false);
        check_idle.step(898, {1, 1, 0, 0}, "SQ_WALK", true, true);
        check_idle.step(899, {2, 1, 2, 0}, sequence, control, direction);
        check_idle.step(899, {3, 1, 4, 0}, "SQ_WALK", true, true);
        check(check_idle.update(900, 1, "dng205b3", true, false) == Action::leave, why);
    };
    still_idle("SQ_ATCK1", true, true, "attack lunge");
    still_idle("SQ_DAMAGE", true, true, "knockback");
    still_idle("SQ_WAIT", true, false, "camera or chat, pushed while standing");
    still_idle("SQ_WALK", false, true, "scene or menu");
    still_idle("SQ_WALK", true, false, "no movement command");
    check(step(6800, "dng205b1") == Action::none, "enter another dungeon");
    idle.step(7698, {1, 1, 0, 0}, "SQ_WALK", true, true);
    idle.step(7699, {3, 1, 2, 0}, "SQ_WALK", true, true);
    idle.step(7699, {4, 2, 4, 0}, "SQ_WALK", true, true);
    idle.step(7699, {5, 2, 50, 0}, "SQ_WALK", true, true);
    check(step(7700, "dng205b1") == Action::leave, "replay jump, new actor or teleport");
}
} // namespace

int main() {
    try {
        threshold();
        controllers();
        keyboard();
        mouse();
        touch();
        chat();
        focus_and_devices();
        pyramid();
    } catch (const std::exception& error) {
        std::cerr << "idle tracker tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "idle tracker tests passed (" << checks << " checks)\n";
    return 0;
}
