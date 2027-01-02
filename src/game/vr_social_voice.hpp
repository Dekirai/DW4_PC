#pragma once

#include "online/social_wire.hpp"
#include "dw4/engine/math.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace dw4::game::social {

// A press belongs to its original source. Opening a menu, changing the
// audience, losing focus/tracking or disabling voice requires a fresh press.
struct PushToTalk {
    bool armed{}, by_key{}, by_hand{}, hand_released{};
    bool update(bool enabled, bool key, bool grip, bool at_mouth, bool lost_hand = false) {
        if (!enabled) { *this = {}; return false; }
        if (lost_hand) hand_released = false;
        else if (!grip) hand_released = true;
        if (!key && !grip) {
            armed = true;
            by_key = by_hand = false;
            return false;
        }
        if (armed) {
            armed = false;
            by_key = key;
            by_hand = hand_released && grip && at_mouth;
        }
        if (!key) by_key = false;
        if (lost_hand || !grip || !at_mouth) by_hand = false;
        return by_key || by_hand;
    }
};

// One packet from the SDL mono U8 stream. Stereo panning uses the listener's
// head direction, with a quiet far ear and distance attenuation in world units.
using Stereo = std::array<float, 2 * online::wire::kVoiceSamples>;
inline Stereo spatial_voice(std::span<const std::uint8_t> bytes, engine::Vec3f delta, engine::Vec3f right) {
    Stereo mix{};
    if (bytes.size() != online::wire::kVoiceSamples) return mix;
    const float distance = engine::length(delta);
    const float side = engine::dot(delta, right);
    if (!std::isfinite(distance) || !std::isfinite(side)) return mix;
    const float pan = std::clamp(side / std::max(15.f, distance), -.85f, .85f);
    const float gain = .65f / (1.f + distance / 95.f);
    for (std::size_t n = 0; n < bytes.size(); ++n) {
        const float sample = (float(bytes[n]) - 128.f) * (gain / 128.f);
        mix[n*2] = sample * (1.f - std::max(0.f, pan));
        mix[n*2+1] = sample * (1.f + std::min(0.f, pan));
    }
    return mix;
}

} // namespace dw4::game::social
