#pragma once

#include "vr_camera.hpp"
#include "vr_hand.hpp"

#include <optional>

namespace dw4::game {

// One sample in head space (metres), shared by both eyes. No player or
// network state, including when a hand is hidden or loses tracking.
struct VrWrist {
    bool tracked = false, visible = false;
    engine::Vec3f position{};
};

class VrWatch {
    double first_ = -1, last_ = -1;
    bool shown_ = false;
public:
    VrWrist read(const VrHand& hand, const engine::Mat4& room_to_head, double now) {
        if (!hand.connected || !hand.tracked || !std::isfinite(now)) {
            *this = {};
            return {};
        }
        const auto m = hand.pose * room_to_head;
        for (auto v : m.m) if (!std::isfinite(v)) {
            *this = {};
            return {};
        }
        const auto p = engine::transform_point({}, m);
        if (now < last_ || now - last_ > .15) *this = {};
        last_ = now;
        // A watch glance raises the grip into view and rolls the controller
        // or turns it across the body. Permit either natural wrist rotation.
        // A short dwell and wider exit thresholds keep a swing from flashing UI.
        const float d = -p.z;
        const bool raised = d > .12f && d < 1.f && std::abs(p.x) < d * (shown_ ? .94f : .76f)
                            && p.y > -d * (shown_ ? .68f : .50f) && p.y < .38f * d;
        const bool turned = std::abs(m(0, 1)) > (shown_ ? .36f : .56f) ||
                            (std::abs(m(2, 0)) > (shown_ ? .52f : .7f) && m(1, 2) > .18f);
        if (!raised || !turned) {
            first_ = -1;
            shown_ = false;
        } else {
            if (first_ < 0) first_ = now;
            shown_ = now - first_ >= .12;
        }
        return {true, shown_, p};
    }
};

struct VrPanel {
    float x{}, y{}, width{}, height{};
};

// Face the display toward the viewer rather than rolling its text with the
// controller. Bound its angular size and keep both eyes on the same anchor.
inline VrPanel wrist_panel(const VrWrist& hand, const engine::Mat4& eye_to_head, const engine::Mat4& projection,
                           int width, int height, bool map, bool both, float size) {
    if (!hand.visible || !hand.tracked || width <= 0 || height <= 0) return {};
    engine::Mat4 eye;
    if (!engine::invert(eye_to_head, eye)) return {};
    const float d = -hand.position.z;
    if (!(d > .1f && d <= 1.f)) return {};
    const float span = std::clamp(size, .68f, 1.35f) * (map ? .44f : .52f);
    const float h = span * (map ? 1.f : .53f);
    float x = std::clamp(hand.position.x / d, -.66f + span * .5f, .66f - span * .5f);
    if (both) x = map ? std::max(x, span * .5f + .02f) : std::min(x, -span * .5f - .02f);
    const float y = std::clamp(hand.position.y / d + h * .5f + .045f, -.55f + h * .5f, .55f - h * .5f);
    const float depth = std::max(.55f, d);
    const auto at = engine::transform_point({x * depth, y * depth, -depth}, eye);
    if (!(at.z < -.1f)) return {};
    const float sx = .5f * width * projection(0, 0) / -at.z;
    const float sy = .5f * height * projection(1, 1) / -at.z;
    const float w = span * depth * sx;
    const float tall = map ? w : h * depth * sy;
    return {.5f * width * (1.f - projection(2, 0)) + at.x * sx - w * .5f,
            .5f * height * (1.f + projection(2, 1)) - at.y * sy - tall * .5f, w, tall};
}

} // namespace dw4::game
