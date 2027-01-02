#pragma once

#include "dw4/engine/scene_graph.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

namespace dw4::game {

// Left then right. Like the HMD, a tracked pose maps into seated space in metres.
struct VrHand {
    bool connected = false, tracked = false;
    engine::Mat4 pose{};
    float stick_x = 0, stick_y = 0, trigger = 0, grip = 0;
    bool primary = false, secondary = false, click = false, menu = false;
};

inline bool vr_tracked_pose(const engine::Mat4& pose) {
    return std::all_of(pose.m.begin(), pose.m.end(), [](float v) { return std::isfinite(v); }) &&
           std::abs(engine::length({pose(2, 0), pose(2, 1), pose(2, 2)}) - 1.f) < .02f;
}

inline engine::Vec3f vr_flat_forward(const engine::Mat4& head) {
    auto forward = engine::Vec3f{-head(2, 0), 0, -head(2, 2)};
    if (engine::length(forward) < .01f) forward = {head(0, 2), 0, -head(0, 0)};
    return engine::normalize(forward);
}

// Grip in metres relative to the HMD, with positive Z toward the scene.
// Ignore head pitch so looking at a holster does not move it.
inline std::optional<engine::Vec3f> vr_hand_offset(const VrHand& hand, const engine::Mat4& head) {
    if (!hand.connected || !hand.tracked || !vr_tracked_pose(head) || !vr_tracked_pose(hand.pose)) return {};
    const auto delta = engine::transform_point({}, hand.pose) - engine::transform_point({}, head);
    if (engine::length(delta) > 1.8f) return {};
    const auto f = vr_flat_forward(head);
    return engine::Vec3f{delta.z * f.x - delta.x * f.z, delta.y, engine::dot(delta, f)};
}

// Additional yaw for the usual HMD stick transform. A nearly vertical grip
// has no stable horizontal heading, so callers fall back to head direction.
inline std::optional<float> vr_hand_heading(const VrHand& hand, const engine::Mat4& head) {
    if (!vr_hand_offset(hand, head)) return {};
    const float x = -hand.pose(2, 0), z = -hand.pose(2, 2);
    if (std::hypot(x, z) < .2f) return {};
    const auto f = vr_flat_forward(head);
    return std::atan2(x * f.z - z * f.x, x * f.x + z * f.z);
}

// Positive elevation points up. Use the same tracking and vertical-grip
// rejection as yaw so a lost controller always falls back on both axes.
inline std::optional<float> vr_hand_pitch(const VrHand& hand, const engine::Mat4& head) {
    if (!vr_hand_heading(hand, head)) return {};
    return std::atan2(-hand.pose(2, 1), std::hypot(hand.pose(2, 0), hand.pose(2, 2)));
}

} // namespace dw4::game
