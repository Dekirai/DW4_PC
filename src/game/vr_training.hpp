#pragma once

#include "vr_comfort.hpp"
#include "vr_hand.hpp"

#include <array>
#include <cmath>

namespace dw4::game {

// Only driven in the practice room. The values are a proposal until the
// player explicitly accepts. No input samples are sent to the game.
class VrTraining {
    struct Sample {
        engine::Vec3f grip, relative;
        double time;
    };
    struct History {
        std::array<Sample, 40> recent{};
        std::size_t count = 0;
    };
    std::array<History, 2> histories_{};

public:
    int reach_cm = 0, swing_cm = 0, speed_cm_s = 0;
    int angle_deg = 0, duration_ms = 0;

    void reset() { *this = {}; }

    void update(const VrHand* hands, const engine::Mat4& head, double seconds) {
        if (!hands || !std::isfinite(seconds) || seconds < 0 || !vr_tracked_pose(head)) {
            for (auto& h : histories_) h.count = 0;
            return;
        }
        for (std::size_t i = 0; i < histories_.size(); ++i) {
            auto& history = histories_[i];
            const auto offset = vr_hand_offset(hands[i], head);
            if (!offset) {
                history.count = 0;
                continue;
            }
            auto& samples = history.recent;
            const auto grip = engine::transform_point({}, hands[i].pose);
            const auto relative = grip - engine::transform_point({}, head);
            if (history.count) {
                const double dt = seconds - samples[0].time;
                if (!dt) continue;
                if (dt < 0 || dt > .08 || engine::length(grip - samples[0].grip) > 9 * dt + .02 ||
                    engine::length(relative - samples[0].relative) > 11 * dt + .02) history.count = 0;
            }

            // Require a steady forward reach and a deliberate stroke. A
            // single tracking spike, a lean or moving the HMD cannot set
            // the swing threshold. Keep both spaces in physical metres.
            for (std::size_t n = 1; n < history.count; ++n) {
                const auto& past = samples[n];
                const double dt = seconds - past.time;
                if (dt > .20) break;
                const auto delta = relative - past.relative;
                const auto travel = grip - past.grip;
                const float distance = std::min(engine::length(travel), engine::length(delta));
                if (dt >= .10 && engine::length(delta) < .035f && engine::length(travel) < .035f &&
                    std::abs(offset->x) < .45f && std::abs(offset->y) < .35f && offset->z < 1.f)
                    reach_cm = std::max(reach_cm, int(std::lround(100 * offset->z)));
                if (dt < .035 || distance < .08f ||
                    engine::dot(delta, travel) < .8f * distance * distance || offset->z < .17f ||
                    engine::dot(delta, vr_flat_forward(head)) < -.35f * distance ||
                    delta.y > .70f * distance) continue;
                const double speed = distance / dt;
                if (speed >= 1.2 && speed < 8.) {
                    speed_cm_s = std::max(speed_cm_s, int(std::lround(speed * 100)));
                    const int cm = int(std::lround(distance * 100));
                    if (cm > swing_cm) {
                        swing_cm = cm;
                        duration_ms = int(std::lround(dt * 1000));
                        const float cosine = engine::dot(delta, vr_flat_forward(head)) / engine::length(delta);
                        angle_deg = int(std::lround(std::acos(std::clamp(cosine, -1.f, 1.f)) * 57.29578f));
                    }
                }
            }
            history.count = std::min(history.count + 1, samples.size());
            for (std::size_t n = history.count - 1; n; --n) samples[n] = samples[n - 1];
            samples[0] = {grip, relative, seconds};
        }
    }

    void update(const std::array<VrHand, 2>& hands, const engine::Mat4& head, double seconds) {
        update(hands.data(), head, seconds);
    }

    bool ready() const { return reach_cm >= 35 && swing_cm >= 16 && speed_cm_s >= 130; }

    bool calibrate(VrComfort& cfg) const {
        if (!ready()) return false;
        // Leave headroom for slower follow-ups. The regular menu bounds
        // and increments also apply to a measured profile.
        auto proposal = cfg;
        proposal.reach = reach_cm;
        proposal.swing_distance = swing_cm * 7 / 10;
        proposal.swing_speed = speed_cm_s * 3 / 4;
        proposal = clamp_vr(proposal);
        cfg.reach = proposal.reach;
        cfg.swing_distance = proposal.swing_distance;
        cfg.swing_speed = proposal.swing_speed;
        return true;
    }
};

} // namespace dw4::game
