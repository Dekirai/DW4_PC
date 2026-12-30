#include "controls.hpp"

#include <SDL3/SDL_keyboard.h>

#include <algorithm>
#include <cmath>

namespace dw4::game {

GamepadState read_gamepad(SDL_Gamepad* pad) {
    GamepadState state;
    for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b) state.buttons[std::size_t(b)] = SDL_GetGamepadButton(pad, SDL_GamepadButton(b));
    for (int a = 0; a < SDL_GAMEPAD_AXIS_COUNT; ++a) state.axes[std::size_t(a)] = SDL_GetGamepadAxis(pad, SDL_GamepadAxis(a));
    return state;
}

KeyBinding mouse_button(const SDL_MouseButtonEvent& event, SDL_WindowID window) {
    if (!window || event.windowID != window || event.which == SDL_TOUCH_MOUSEID || event.which == SDL_PEN_MOUSEID) return {};
    return KeyBinding::button(event.button);
}

void bind_key(Settings& settings, std::size_t control, std::size_t slot, KeyBinding binding) {
    if (binding != KeyBinding{})
        for (auto& row : settings.keys)
            for (auto& other : row)
                if (other == binding) other = {};
    settings.keys[control][slot] = binding;
}

bool mouse_bound(const Settings& settings, std::uint8_t id) {
    const auto button = KeyBinding::button(id);
    return button.mouse && std::any_of(settings.keys.begin(), settings.keys.end(), [&](const auto& row) {
        return std::find(row.begin(), row.end(), button) != row.end();
    });
}

void MousePad::button(KeyBinding binding, bool down) {
    if (!binding.mouse) return;
    const auto bit = SDL_BUTTON_MASK(binding.mouse);
    if (down) {
        held_ |= bit;
        pressed_ |= bit;
    } else {
        held_ &= ~bit;
    }
}

void MousePad::panel(int slot, int kind) {
    if (slot_ == slot && kind_ == kind) return;
    slot_ = slot;
    kind_ = kind;
    turns_ = 0;
    release_ = false;
}

bool MousePad::scroll(const SDL_MouseWheelEvent& event, SDL_WindowID window) {
    if (slot_ < 0 || slot_ > 3 || (kind_ != 0 && kind_ != 1) || !window || event.windowID != window ||
        event.which == SDL_TOUCH_MOUSEID || event.which == SDL_PEN_MOUSEID || !std::isfinite(event.y) || !event.y) return false;
    const float y = event.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.y : event.y;
    // Keep fractional high-resolution motion. Reversing direction cancels
    // pending steps, and a fast fling must not keep scrolling for seconds.
    if ((turns_ < 0) != (y < 0)) turns_ = 0;
    turns_ = std::clamp(turns_ + y, -8.f, 8.f);
    return true;
}

void MousePad::sample(PadSample& pad, bool advance) {
    if (!pad.connected) return;
    const auto trigger = pad.buttons & ~previous_;
    if (advance) {
        previous_ = pad.buttons;
        pressed_ = 0;
    }
    // Do not steal a stick tilt or mask a confirm, close or switch press.
    // A held panel button still allows browsing after the opening tick.
    if (pad.right.y != 0.f || (trigger & (pad_button::l | pad_button::r | pad_button::z | pad_button::b | pad_button::start | pad_button::a))) {
        if (advance) turns_ = 0;
        return;
    }
    // Leave one neutral sample between taps in the same direction.
    if (release_) {
        if (advance) release_ = false;
        return;
    }
    if (std::abs(turns_) < 1.f) return;
    pad.right.y = turns_ > 0 ? 1.f : -1.f;
    if (advance) {
        turns_ -= pad.right.y;
        release_ = true;
    }
}

HostPadInput keyboard_input(const Settings& settings, const bool* keys, SDL_MouseButtonFlags buttons) {
    HostPadInput input;
    for (std::size_t b = 0; b < settings.keys.size(); ++b)
        for (const auto binding : settings.keys[b])
            if ((binding.key > SDL_SCANCODE_UNKNOWN && binding.key < SDL_SCANCODE_COUNT && keys[binding.key]) ||
                (binding.mouse && (buttons & SDL_BUTTON_MASK(binding.mouse)))) press(PadKey(b), input);
    return input;
}

HostPadInput gamepad_input(const Settings& settings, const GamepadState& pad) {
    HostPadInput input;
    for (std::size_t b = 0; b < settings.pad.size(); ++b)
        for (const auto& bound : settings.pad[b]) {
            bool down = false;
            if (bound.kind == PadInput::Kind::button && bound.code >= 0 && bound.code < SDL_GAMEPAD_BUTTON_COUNT)
                down = pad.buttons[std::size_t(bound.code)];
            else if (bound.kind == PadInput::Kind::axis && bound.code >= 0 && bound.code < SDL_GAMEPAD_AXIS_COUNT)
                down = pad.axes[std::size_t(bound.code)] > kTriggerPressed;
            if (down) press(PadKey(b), input);
        }
    auto axis = [&](SDL_GamepadAxis a, float sign) {
        const float v = sign * pad.axes[std::size_t(a)] / 32767.0f;
        return std::abs(v) > kStickDeadzone ? v : 0.0f;
    };
    input.stick = {axis(SDL_GAMEPAD_AXIS_LEFTX, 1.0f), axis(SDL_GAMEPAD_AXIS_LEFTY, -1.0f)};
    input.c_stick = {axis(SDL_GAMEPAD_AXIS_RIGHTX, 1.0f), axis(SDL_GAMEPAD_AXIS_RIGHTY, -1.0f)};
    return input;
}

} // namespace dw4::game
