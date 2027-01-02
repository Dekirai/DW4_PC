#pragma once

#include "vr_hand.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <vector>

namespace dw4::engine {
class Engine;
struct PictureOverrides;
}

namespace dw4::game {

// A virtual image has the same height and distance to the pane as the
// tracked body. Reflect in local space so turning the player does not skew it.
inline std::optional<engine::Mat4> vr_mirror_reflection(const engine::Mat4& pane) {
    engine::Mat4 inverse;
    if (!engine::invert(pane, inverse)) return {};
    return inverse * engine::scaling(1,1,-1) * pane;
}

// Use the middle of the stereo pair. Individual eye centres would remove
// different pieces of the head at the same time.
inline float vr_head_clearance(float height, float units) {
    return std::max(units * .14f, height * .21f);
}

// SteamVR's Quest 2 controller profile expresses both the grip and the
// pointer in the device's raw space. Keep the offset in metres even if the
// game world scale changes. Touch's grip is 60 degrees above its pointer.
inline engine::Mat4 vr_palm(const engine::Mat4& raw, float units, bool left) {
    constexpr float angle = -39.4f * std::numbers::pi_v<float> / 360.f;
    return engine::quaternion_matrix(std::sin(angle), 0, 0, std::cos(angle)) *
           engine::translation((left ? .007f : -.007f) * units, -.00183f * units, .10195f * units) * raw;
}

// Hide a lost controller immediately. Also avoid filling an entire eye with
// a near-clipped glove when the player reaches up to adjust the headset.
inline bool vr_hand_visible(const VrHand& hand, const engine::Mat4& palm, const engine::Mat4& view, float units) {
    if (!hand.connected || !hand.tracked) return false;
    const float distance = engine::length(engine::transform_point({}, palm * view)) / units;
    return distance >= .13f && distance <= 1.8f;
}

// The weapon's original hand origin stays at the palm. Z runs up a blade,
// but barrels and claws run down X, sometimes mirrored in the mesh itself.
// Rotate, never reflect, so culling and lighting remain correct in both eyes.
inline engine::Mat4 vr_weapon_pose(const engine::Mat4& palm, float units, int skill, bool positive_x, float reach) {
    const bool pointed = skill == 4 || skill == 5;
    const float sign = positive_x ? 1.f : -1.f;
    const engine::Vec3f x = pointed ? engine::Vec3f{0, 0, -sign} : engine::Vec3f{0, -sign, 0};
    const engine::Vec3f z = pointed ? engine::Vec3f{0, 1, 0} : engine::Vec3f{0, 0, -1};
    const auto y = engine::cross(z, x);
    const engine::Mat4 turn{{x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, 0, 0, 0, 1}};
    // Keep the relative sizes of short and long weapons. Bound the largest
    // models in physical space so a pair of pistols doesn't fill the view.
    const float metres = skill == 4 ? .35f : skill == 5 ? .42f : .89f;
    const float size = units * std::min(pointed ? .065f : .0825f, metres / std::max(reach, .01f));
    const auto lift = pointed ? engine::Mat4{} : engine::quaternion_matrix(.5f, 0, 0, .8660254f);
    return engine::scaling(size, size, size) * turn * lift * palm;
}

struct HudInsert;

class VrAvatar {
    std::vector<engine::DrawItem> held_;

public:
    // The monitor's third-person pass sees the tracked actor and equipment.
    // Mark the separate first-person hands so they cannot appear there too.
    static const engine::Node* glove_owner() {
        static const engine::Node marker{};
        return &marker;
    }
    void clear() { held_.clear(); }
    void drop_picture() { std::vector<engine::DrawItem>().swap(held_); }
    void prepare(engine::Engine& game, int slot, const engine::PictureOverrides& picture,
                 const std::array<VrHand, 2>& hands, float units = 8.f);
    void collect(const std::vector<engine::DrawItem>& items, std::vector<HudInsert>& inserts);
};

} // namespace dw4::game
