#pragma once

// A local SDL touch surface. It supplies the same input as a physical
// controller, before stick calibration, camera look and pad submission.
#include "dw4/pad.hpp"
#include <SDL3/SDL_events.h>
#include <array>
#include <cstdint>

namespace dw4::game {

class TouchControls {
public:
    void configure(bool controller, bool online);
    void resize(float width, float height);
    bool event(const SDL_Event& event);
    bool consume_mouse(const SDL_Event& event);
    bool chat_pressed();
    void apply(HostPadInput& pad, bool third_person);
    void draw(bool online, bool third_person);
    void reset();
    bool expanded() const { return expanded_; }

private:
    enum class Key { none, toggle, chat, start, l, r, z, move, look, dpad, a, b, x, y };
    struct Control {
        Key key{};
        float x{}, y{}, rx{}, ry{};
        const char* text{};
    };
    struct Finger {
        SDL_TouchID device{};
        SDL_FingerID id{};
        Key key{};
        PadStick stick{};
        std::uint32_t buttons{};
        bool sampled{};
    };
    std::array<Control, 13> controls_{};
    std::array<Finger, 16> fingers_{};
    float width_{}, height_{};
    bool controller_{}, online_{}, expanded_{true}, chat_{}, mouse_{};
    std::uint32_t taps_{};
    bool visible(Key key) const;
    const Control* hit(float x, float y) const;
    void update(Finger& finger, const Control& control, float x, float y);
};

} // namespace dw4::game
