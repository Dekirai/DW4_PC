#pragma once

#include "dw4/engine/collision.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace dw4::game::camera_detail {

// Presentation only. Query on the game thread between updates, with the
// target inside the playable space (e.g. at the character's shoulders).
[[nodiscard]] inline float clear_distance(const engine::CollisionWorld& world, engine::Vec3f target, engine::Vec3f desired_eye) {
    const auto offset = desired_eye - target;
    const float distance = engine::length(offset);
    if (!std::isfinite(distance)) return 0.0f;
    if (distance <= 1.0e-5f) return distance;

    // HitLand culls back faces. Trace both directions in one grid lookup
    // so the underside of an overhead floor can also stop the camera.
    const auto direction = offset * (1.0f / distance);
    const std::array<engine::HitSegment, 2> rays{{
        {target, direction, distance},
        {desired_eye, direction * -1.0f, distance},
    }};
    const engine::Vec3f lo{std::min(target.x, desired_eye.x), std::min(target.y, desired_eye.y), std::min(target.z, desired_eye.z)};
    const engine::Vec3f hi{std::max(target.x, desired_eye.x), std::max(target.y, desired_eye.y), std::max(target.z, desired_eye.z)};
    constexpr unsigned surfaces = 1u | 2u; // floors and walls, excluding player-only limits
    thread_local engine::CollisionScratch<engine::HitCandidate> hits;
    hits.clear();
    world.query(rays, lo, hi, surfaces, hits);

    // A reverse hit's distance starts at the eye. Project each world-space
    // hit back onto the same target-to-eye axis, regardless of winding.
    constexpr float margin = 1.5f;
    float result = distance;
    for (const auto& hit : hits) {
        const float along = engine::dot(hit.position - target, direction);
        if (std::isfinite(along)) result = std::min(result, std::max(0.0f, along - margin));
    }
    return result;
}

} // namespace dw4::game::camera_detail
