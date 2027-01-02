#pragma once

// A presentation transform only. Tracking poses map local space into the
// room in metres. Both the headset and the follow camera look down -Z.
#include "dw4/engine/scene_graph.hpp"
#include "vr_comfort.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace dw4::game {

// Transpose the runtime's column-vector 3x4 pose or 4x4 projection into
// Alchemy row-vector form. The implicit last row of a pose is (0,0,0,1).
template <std::size_t Rows>
inline engine::Mat4 vr_matrix(const float (&raw)[Rows][4]) {
    static_assert(Rows == 3 || Rows == 4);
    engine::Mat4 m;
    for (int i = 0; i < int(Rows); ++i)
        for (int j = 0; j < 4; ++j) m(j, i) = raw[i][j];
    return m;
}

// Position the 4:3 HUD relative to straight ahead. In GL the origin is
// the lower left. Keep the lower status strip inside the central lens area.
struct VrHud { int x, y, width, height; };
inline VrHud vr_hud(const engine::Mat4& p, int width, int height, float eye_x_metres, const VrComfort& cfg = {}) {
    constexpr float distance = 1.35f;
    const float cx = (1.f - p(2, 0) - eye_x_metres * p(0, 0) / distance) * .5f * width;
    const float cy = (1.f - p(2, 1)) * .5f * height;
    // Resize around the projection of the same point in both eyes. Scaling
    // the eye offset as well would change stereo depth when adjusting text.
    const float scale = .01f * float(cfg.hud_size);
    const int w = std::max(1, int(std::lround(width * p(0, 0) * scale / distance)));
    const int h = std::max(1, int(std::lround(height * p(1, 1) * .75f * scale / distance)));
    const int y = int(std::lround(cy + (.01f * float(cfg.hud_offset) - .42f) * h));
    return {int(std::lround(cx - .5f * w)), std::clamp(y, 0, std::max(0, height - h)), w, h};
}

// Do not multiply high Virtual Desktop and SteamVR supersampling settings
// without a bound. Explicit quality overrides can still use larger textures.
inline float vr_render_scale(unsigned w, unsigned h, float requested) {
    const bool automatic = requested <= 0.f || !std::isfinite(requested);
    const float size = float(std::max({1u, w, h}));
    return std::min(automatic ? .65f : std::clamp(requested, .5f, 1.3f), (automatic ? 1728.f : 4096.f) / size);
}

struct VrTracking {
    engine::Mat4 head;
    std::array<engine::Mat4, 2> eye_to_head;
    std::array<engine::Mat4, 2> projection; // per eye, already in game units
};

class VrCamera {
    engine::Mat4 room_to_origin_;
    bool pending_ = true;

    // Keep the eye position (including the follow arm's elevation), but
    // leave the horizon level. Looking straight up, use the right axis.
    static engine::Mat4 level(const engine::Mat4& pose) {
        engine::Vec3f back{pose(2, 0), 0, pose(2, 2)};
        if (engine::length(back) < .0001f) back = {-pose(0, 2), 0, pose(0, 0)};
        back = engine::normalize(back);
        auto out = engine::translation(pose(3, 0), pose(3, 1), pose(3, 2));
        out(0, 0) = out(2, 2) = back.z;
        out(0, 2) = -back.x;
        out(2, 0) = back.x;
        return out;
    }

    static engine::Mat4 scaled_position(engine::Mat4 pose, float scale) {
        for (int i = 0; i < 3; ++i) pose(3, i) *= scale;
        return pose;
    }

public:
    void recenter() { pending_ = true; }

    // Both controllers use the same calibration as the seated head. Never
    // parent them to the *tracked* camera, which would add head motion twice.
    engine::Mat4 world_pose(const engine::Mat4& tracked, const engine::Mat4& anchor, float units_per_metre) const {
        return scaled_position(tracked * room_to_origin_, units_per_metre) * level(anchor);
    }

    float heading(const engine::Mat4& head) const {
        const auto relative = level(head * room_to_origin_);
        return std::atan2(relative(2, 0), relative(2, 2));
    }

    engine::FrameCamera center(const engine::FrameCamera& base, const VrTracking& tracked, float units_per_metre) {
        engine::Mat4 follow;
        if (!engine::invert(base.view, follow)) return base;
        if (pending_) {
            if (!engine::invert(level(tracked.head), room_to_origin_)) return base;
            pending_ = false;
        }
        // Rebase before scaling: neither the user's seated height nor the
        // distance to the tracking system's origin belongs in the scene.
        auto result = base;
        if (!engine::invert(world_pose(tracked.head, follow, units_per_metre), result.view)) return base;
        return result;
    }

    engine::FrameCamera eye(const engine::FrameCamera& center_view, const VrTracking& tracked,
                            float units_per_metre, int index) const {
        const auto i = std::size_t(index);
        if (i >= tracked.eye_to_head.size()) return center_view;
        engine::Mat4 head_to_eye;
        if (!engine::invert(scaled_position(tracked.eye_to_head[i], units_per_metre), head_to_eye)) return center_view;
        // The supplied center view may have been interpolated. Only add
        // the eye transform: head tracking has already been applied.
        return {center_view.view * head_to_eye, tracked.projection[i]};
    }

    // One traversal collects the monitor and both eyes. Enclose all three
    // sets of corner rays in head space, moving only the *cull* apex back
    // far enough for both eye origins. Restore the normal projection for
    // the monitor. Each eye uses its own near and far planes when drawn.
    static engine::Mat4 cull_projection(const engine::FrameCamera& center_view, const VrTracking& tracked,
                                        float units_per_metre) {
        float width = 1.f, height = 1.f, offset = 0.f;
        const auto include = [&](const engine::Mat4& p, engine::Mat4 pose) {
            if (p(0, 0) == 0 || p(1, 1) == 0) return false;
            offset = std::max(offset, pose(3, 2) + std::max(std::abs(pose(3, 0)), std::abs(pose(3, 1))));
            pose(3, 0) = pose(3, 1) = pose(3, 2) = 0;
            for (float x : {-1.f, 1.f})
                for (float y : {-1.f, 1.f}) {
                    const auto ray = engine::transform_point({(x + p(2, 0)) / p(0, 0), (y + p(2, 1)) / p(1, 1), -1}, pose);
                    if (!(ray.z < 0)) return false;
                    width = std::max(width, std::abs(ray.x / ray.z));
                    height = std::max(height, std::abs(ray.y / ray.z));
                }
            return true;
        };
        // A canted lens can see behind the head's XY plane. In that case
        // a single perspective cannot bound both eyes, so keep every box.
        if (!include(center_view.projection, {}) || !include(tracked.projection[0], tracked.eye_to_head[0]) ||
            !include(tracked.projection[1], tracked.eye_to_head[1])) return engine::scaling(0, 0, 0);

        engine::Mat4 p;
        p(0, 0) = 1.f / (width * 1.05f);
        p(1, 1) = 1.f / (height * 1.05f);
        p(2, 2) = p(2, 3) = -1.f;
        p(3, 2) = offset * units_per_metre;
        p(3, 3) = (offset + .1f) * units_per_metre;
        return p;
    }
};

} // namespace dw4::game
