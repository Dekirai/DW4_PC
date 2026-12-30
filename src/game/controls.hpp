#pragma once

// Host devices -> GameCube pad input: the keyboard and controller bindings of
// settings.ini and a controller's sticks become a dw4::HostPadInput, which
// dw4::host_pad_sample turns into the original device's sample. The main
// stick, the D-pad and the C-stick stay separate inputs (pad.hpp).
#include "settings.hpp"

#include "dw4/pad.hpp"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>

#include <array>
#include <cstdint>

namespace dw4::game {

// One controller's state as SDL reports it (a snapshot, so the mapping can be
// checked without a device).
struct GamepadState {
    std::array<bool, SDL_GAMEPAD_BUTTON_COUNT> buttons{};
    std::array<std::int16_t, SDL_GAMEPAD_AXIS_COUNT> axes{};
};
GamepadState read_gamepad(SDL_Gamepad* pad);

// A trigger bound to a control counts as pressed past half way.
inline constexpr std::int16_t kTriggerPressed = 16000;
// Stick axes inside 20 % of full deflection count as centred.
inline constexpr float kStickDeadzone = 0.2f;

// The keyboard through the [keyboard] bindings; `keys` is SDL's keyboard
// state (SDL_SCANCODE_COUNT entries).
HostPadInput keyboard_input(const Settings& settings, const bool* keys, SDL_MouseButtonFlags buttons = 0);
KeyBinding mouse_button(const SDL_MouseButtonEvent& event, SDL_WindowID window);
void bind_key(Settings& settings, std::size_t control, std::size_t slot, KeyBinding binding);
bool mouse_bound(const Settings& settings, std::uint8_t id);

// Only physical mouse presses starting in the game window reach this pad.
// A quick press survives display refreshes until the next local input tick.
// The wheel sends normal C-stick taps, never writes the panel cursor itself.
class MousePad {
  public:
    void button(KeyBinding binding, bool down);
    SDL_MouseButtonFlags buttons() const { return held_ | pressed_; }
    void panel(int slot, int kind);
    bool browsing() const { return kind_ >= 0; }
    bool scroll(const SDL_MouseWheelEvent& event, SDL_WindowID window);
    void sample(PadSample& pad, bool advance);

  private:
    SDL_MouseButtonFlags held_{}, pressed_{};
    std::uint32_t previous_{};
    int slot_ = -1, kind_ = -1;
    float turns_{};
    bool release_{};
};

// A controller through the [gamepad] bindings: its left stick is the main
// stick and its right stick the C-stick; its D-pad is the D-pad only (unless
// bound to stick directions).
HostPadInput gamepad_input(const Settings& settings, const GamepadState& pad);

} // namespace dw4::game
