#pragma once

#include "vr_hand.hpp"
#include "vr_comfort.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace dw4::game {

// Recognise one press per stroke, before applying camera or game-world scale.
// The host delivers the press on the next input tick. Combat timing, reach
// and damage still belong to the game.
class VrSwing {
    struct Sample {
        engine::Vec3f room, relative;
        double time;
    };

    struct Stroke {
        std::array<Sample, 64> recent{};
        std::size_t count = 0;
        bool armed = false;

        void reset() {
            count = 0;
            armed = false;
        }

        bool sample(const Sample& now, engine::Vec3f forward, float travel_min, float speed_min) {
            if (count) {
                const double dt = now.time - recent[0].time;
                // Never bridge a stall or a tracking correction.
                if (dt > .08 || engine::length(now.room - recent[0].room) > 9.0 * dt + .02 ||
                    engine::length(now.relative - recent[0].relative) > 11.0 * dt + .02) reset();
            }

            count = std::min(count + 1, recent.size());
            for (std::size_t i = count - 1; i > 0; --i) recent[i] = recent[i - 1];
            recent[0] = now;
            std::size_t peak_end = 0;
            double peak_speed = 0;
            float longest_step = 0;
            for (std::size_t i = 1; i < count; ++i) {
                const Sample& past = recent[i];
                const double elapsed = now.time - past.time;
                if (elapsed > std::max(.16f, 1.4f * travel_min / speed_min)) break;
                const auto delta = now.relative - past.relative;
                const float distance = engine::length(delta);
                const auto travel = now.room - past.room;
                if (!armed) {
                    // Settle after a strike, a menu or reacquiring tracking.
                    if (distance > .025f || engine::length(travel) > .025f) break;
                    if (elapsed >= .10) {
                        armed = true;
                        count = 1;
                        break;
                    }
                    continue;
                }

                // Look for a burst over at least 25 ms and two intervals.
                // Check both spaces so a lean or tracking jitter alone cannot
                // provide the speed missing from an ordinary adjustment.
                while (peak_end + 2 < i && recent[peak_end + 1].time - past.time >= .025) ++peak_end;
                const auto& end = recent[peak_end];
                const double span = end.time - past.time;
                if (i >= 2 && span >= .025) {
                    const float burst = std::min(engine::length(end.relative - past.relative),
                                                 engine::length(end.room - past.room));
                    peak_speed = std::max(peak_speed, burst / span);
                }
                longest_step = std::max(longest_step, engine::length(recent[i - 1].relative - past.relative));
                // A deliberate cut or thrust averages at least 75% of
                // the requested burst speed. Ignore pulling back,
                // raising a hand to the headset and swinging at the hip.
                if (distance < travel_min || distance < .75f * speed_min * elapsed || peak_speed < speed_min ||
                    longest_step > .5f * distance || engine::dot(travel, delta) < .9f * travel_min * distance ||
                    engine::dot(now.relative, forward) < .17f || engine::dot(delta, forward) < -.35f * distance ||
                    delta.y > .70f * distance) continue;
                reset();
                return true;
            }
            return false;
        }
    };

    std::array<Stroke, 2> strokes_{};
    double previous_ = -1, next_attack_ = 0;

    int distance_ = 0, speed_ = 0;

public:
    void reset() {
        for (auto& stroke : strokes_) stroke.reset();
        previous_ = -1;
        next_attack_ = 0;
    }

    bool update(const std::array<VrHand, 2>& hands, const engine::Mat4& head, double seconds,
                const VrComfort& cfg = {}) {
        if (!cfg.swing_attacks || !std::isfinite(seconds) || seconds < 0 || !vr_tracked_pose(head)) {
            reset();
            return false;
        }
        if (cfg.swing_distance != distance_ || cfg.swing_speed != speed_) {
            reset();
            distance_ = cfg.swing_distance;
            speed_ = cfg.swing_speed;
        }
        if (seconds == previous_) return false;
        if (seconds < previous_) reset();
        previous_ = seconds;
        const auto origin = engine::transform_point({}, head);
        const auto forward = vr_flat_forward(head);
        bool hit = false;
        for (std::size_t i = 0; i < hands.size(); ++i) {
            const auto& hand = hands[i];
            auto& stroke = strokes_[i];
            if (!hand.connected || !hand.tracked || !vr_tracked_pose(hand.pose)) {
                stroke.reset();
                continue;
            }
            // Measure actual grip travel. A virtual blade tip can cross the
            // entire threshold with only a small rotation of the wrist.
            const auto grip = engine::transform_point({}, hand.pose);
            if (engine::length(grip - origin) > 1.8f) {
                stroke.reset();
                continue;
            }
            if (stroke.sample({grip, grip - origin, seconds}, forward,
                              std::clamp(distance_, 14, 38) / 100.f, std::clamp(speed_, 120, 350) / 100.f))
                hit = true;
        }
        // A two-handed action can cross the threshold on different frames.
        if (!hit || seconds < next_attack_) return false;
        next_attack_ = seconds + .25;
        return true;
    }
};

} // namespace dw4::game
