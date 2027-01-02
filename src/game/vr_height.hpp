#pragma once

#include <algorithm>
#include <cmath>

namespace dw4::game {
// Ease the vertical motion of a jump and the first few frames of landing.
// The user's own tracking is applied later, with no filtering. Do not stay
// behind on ledges, teleport through the level or ease a new map into view.
inline float vr_jump_height(float previous, float target, float height, float frames, bool grounded) {
    if (std::abs(target - previous) > height || !(height > 0)) return target;
    if (!(frames > 0)) return previous;
    const float eased = std::lerp(previous, target, 1.f - std::pow(grounded ? .78f : .85f, frames));
    return std::clamp(eased, target - .17f * height, target + .17f * height);
}
}
