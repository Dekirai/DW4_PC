#pragma once

#include "dw4/pad.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>

namespace dw4::engine::strike {

// Directed pads already carry world X/Z in the two signed stick bytes.
// Unit length still means a plain heading. A hand-aimed shot uses a
// shorter radius for elevation, within the normal +/-30 degree gun cone.
// Rounding each axis moves the radius by at most sqrt(.5) of a wire step,
// so the two-step spacing survives recording and network quantization.
inline constexpr float steps = 74.f;
inline constexpr float increment = std::numbers::pi_v<float> / 54.f;

inline int elevation_step(float pitch) {
    return std::isfinite(pitch) ? int(std::round(std::clamp(pitch / increment, -9.f, 9.f))) : 0;
}

inline PadStick hand_aim(PadStick heading, float pitch) {
    // Keep the ordinary .8 stick deflection (59 steps) outside the bands.
    const int level = elevation_step(pitch);
    const float radius = float(50 + 2 * level + (level >= 5 ? 2 : 0));
    return {std::round(heading.x * radius) / steps, std::round(heading.y * radius) / steps};
}

inline std::optional<float> pitch(PadStick direction) {
    const float radius = std::sqrt(direction.x * direction.x + direction.y * direction.y) * steps;
    if (!(radius >= 31.f && radius <= 71.f)) return {};
    const int band = 2 * int(std::round(radius * .5f));
    if (band == 60 || std::abs(radius - float(band)) > .71f) return {};
    return float((band - 50) / 2 - (band > 60 ? 1 : 0)) * increment;
}

inline bool valid(PadStick direction) {
    const float square = direction.x * direction.x + direction.y * direction.y;
    return (square >= .95f && square <= 1.05f) || pitch(direction).has_value();
}

} // namespace dw4::engine::strike
