#include "idle_tracker.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <initializer_list>

namespace dw4::game {
namespace {

// A mouse event SDL makes out of a finger's or a pen's.
bool from_touch(SDL_MouseID which) { return which == SDL_TOUCH_MOUSEID || which == SDL_PEN_MOUSEID; }

} // namespace

const char* idle_input_name(IdleInput kind) {
    switch (kind) {
    case IdleInput::pad: return "pad";
    case IdleInput::keyboard: return "keyboard";
    case IdleInput::mouse: return "mouse";
    case IdleInput::touch: return "touch";
    case IdleInput::chat: return "chat";
    }
    return "?";
}

void IdleTracker::start(double now) {
    input_at_ = now;
    last_.reset();
    moved_x_ = moved_y_ = 0;
    moving_since_.reset();
    chat_lines_.reset();
    unfocused_ = focus_came_ = touch_buttons_ = false;
}

void IdleTracker::input(IdleInput kind, double now) {
    input_at_ = std::max(input_at_, now);
    last_ = kind;
}

void IdleTracker::event(const SDL_Event& event, double now) {
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        unfocused_ = false;
        input(IdleInput::keyboard, now);
        break;
    case SDL_EVENT_TEXT_INPUT: input(IdleInput::keyboard, now); break;
    case SDL_EVENT_TEXT_EDITING:
        // (An input method's text before it is taken. An empty one also
        // comes when the typing begins or ends, without a key.)
        if (event.edit.text && *event.edit.text) input(IdleInput::keyboard, now);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        unfocused_ = false;
        touch_buttons_ = from_touch(event.button.which);
        input(touch_buttons_ ? IdleInput::touch : IdleInput::mouse, now);
        break;
    case SDL_EVENT_MOUSE_WHEEL: input(IdleInput::mouse, now); break;
    case SDL_EVENT_MOUSE_MOTION:
        // (A finger's or a pen's own events count below.)
        if (from_touch(event.motion.which)) break;
        if (focus_came_) {
            // (SDL puts the pointer where it is now, from where it was when
            // the focus went: a jump nobody made in this window.)
            focus_came_ = false;
            moving_since_.reset();
            break;
        }
        if (!moving_since_ || now - *moving_since_ > kMouseSpan) {
            moving_since_ = now;
            moved_x_ = moved_y_ = 0;
        }
        moved_x_ += event.motion.xrel;
        moved_y_ += event.motion.yrel;
        if (std::hypot(moved_x_, moved_y_) >= kMouseTravel) {
            moving_since_.reset();
            input(IdleInput::mouse, now);
        }
        break;
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP: // (the end of a long hold; one the system cancels is none)
        if (event.tfinger.touchID != SDL_MOUSE_TOUCHID) input(IdleInput::touch, now);
        break;
    case SDL_EVENT_PEN_DOWN:
    case SDL_EVENT_PEN_UP:
    case SDL_EVENT_PEN_BUTTON_DOWN: input(IdleInput::touch, now); break;
    case SDL_EVENT_PEN_MOTION:
        // (Lying beside the tablet's surface a pen reports itself too.)
        if (event.pmotion.pen_state & SDL_PEN_INPUT_DOWN) input(IdleInput::touch, now);
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        unfocused_ = true;
        moving_since_.reset();
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        unfocused_ = false;
        focus_came_ = true;
        break;
    default: break;
    }
}

void IdleTracker::held(const bool* keys, int key_count, SDL_MouseButtonFlags buttons, double now) {
    if (unfocused_) return;
    if (keys && std::any_of(keys, keys + std::max(key_count, 0), [](bool down) { return down; })) input(IdleInput::keyboard, now);
    if (buttons) input(touch_buttons_ ? IdleInput::touch : IdleInput::mouse, now);
}

void IdleTracker::pad(const GamepadState& state, double now) {
    bool used = std::any_of(state.buttons.begin(), state.buttons.end(), [](bool down) { return down; });
    for (const auto axis : {SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER})
        used = used || state.axes[std::size_t(axis)] > kTriggerPressed;
    // (Each axis on its own, as gamepad_input's sticks: what does not move
    // the Digimon is no input here either.)
    for (const auto axis : {SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY})
        used = used || std::abs(state.axes[std::size_t(axis)] / 32767.0f) > kStickDeadzone;
    if (used) input(IdleInput::pad, now);
}

void IdleTracker::second_screen_touch(double seconds_since, double now) {
    const double at = now - std::max(seconds_since, 0.0);
    if (at <= input_at_) return;
    input_at_ = at;
    last_ = IdleInput::touch;
}

void IdleTracker::chat_lines(std::uint32_t sent, double now) {
    if (chat_lines_ && *chat_lines_ != sent) input(IdleInput::chat, now);
    chat_lines_ = sent;
}

double IdleTracker::idle_seconds(double now) const { return std::max(now - input_at_, 0.0); }

bool IdleTracker::away(double now) const { return away_after_ > 0 && idle_seconds(now) >= away_after_; }

} // namespace dw4::game
