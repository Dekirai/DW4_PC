#pragma once

#include "online/social_wire.hpp"
#include "vr_pose.hpp"

namespace dw4::game::social {
using Kind = online::wire::SocialKind;
using engine::Vec3f;

inline Vec3f reach(const VrPose& p, int index) {
    return engine::transform_point({}, p.pose[index]) - engine::transform_point({}, p.pose[0]);
}

inline bool cheering(const VrPose& p) {
    return p.mask == 7 && reach(p, 1).y > .08f && reach(p, 2).y > .08f;
}

// Classify sustained poses and motion, not isolated frames. A gesture
// must return to neutral before another of the same kind can fire.
struct Emotion {
    Kind pending{}, fired{};
    double since{}, last_swing{};
    float last_x{};
    int direction{}, turns{};

    Kind step(const VrPose& pose, double now) {
        Kind k{};
        const auto l = reach(pose, 1), r = reach(pose, 2);
        if (cheering(pose)) k = Kind::Cheer;
        else if (pose.mask == 7 && engine::length(l-r) < .15f && r.y < -.1f && r.y > -.42f &&
                 engine::length(r) < .52f) k = Kind::Heart;
        if ((pose.mask & 4) && r.y > -.08f && k == Kind{}) {
            if (now - last_swing > .55) {
                turns = direction = 0;
                last_swing = now;
                last_x = r.x;
            }
            if (std::abs(r.x - last_x) > .12f) {
                const int next = r.x > last_x ? 1 : -1;
                if (direction && direction != next) ++turns;
                last_x = r.x;
                direction = next;
                last_swing = now;
            }
            if (turns >= 2) k = Kind::Wave;
        } else turns = direction = 0;
        if (k != pending) { pending = k; since = now; }
        if (k == Kind{}) fired = {};
        if (k == fired || (k != Kind::Wave && now - since < .4)) return {};
        fired = k;
        return k;
    }
};

// A tracked grip in avatar space. Use that form's eye height and facing
// for the same translation / handedness as the remote VR skeleton.
struct Avatar {
    Vec3f feet{}, forward{};
    float height = 30;
    Vec3f palm(const VrPose& pose, int hand) const {
        const auto d = reach(pose, hand);
        return feet + Vec3f{0, height * .8f, 0} +
               (forward * -d.z + Vec3f{-forward.z * d.x, d.y, forward.x * d.x}) * (height * .55f);
    }
};

struct Contact {
    double start{}, joint{};
    float low{}, high{};
    bool touching{}, done{}, both_up{};
    Kind step(const Avatar& a, const VrPose& mine, const Avatar& b, const VrPose& other, double now) {
        if (cheering(mine) && cheering(other) && engine::length(a.feet-b.feet) < 100.f) {
            if (!both_up) { joint = now; both_up = true; done = false; }
            if (!done && now - joint > .3) { done = true; return Kind::Victory; }
            return {};
        }
        both_up = false;
        int ha = 0, hb = 0;
        float gap = 6.f;
        for (int i = 1; i <= 2; ++i) for (int j = 1; j <= 2; ++j) {
            if (!(mine.mask & (1u << i)) || !(other.mask & (1u << j)) ||
                engine::length(reach(mine, i)) < .29f || engine::length(reach(other, j)) < .29f) continue;
            const auto delta = a.palm(mine, i) - b.palm(other, j);
            if (engine::length(delta) < gap) { gap = engine::length(delta); ha = i; hb = j; }
        }
        if (!ha) {
            const bool bump = touching && !done && now - start < .55;
            touching = done = false;
            return bump ? Kind::FistBump : Kind{};
        }
        const float y = reach(mine, ha).y;
        if (!touching) { start = now; touching = true; low = high = y; }
        if (done) return {};
        low = std::min(low, y);
        high = std::max(high, y);
        if (y > -.08f && reach(other, hb).y > -.08f) { done = true; return Kind::HighFive; }
        if (now - start > .25 && high - low > .08f) { done = true; return Kind::Handshake; }
        return {};
    }
};
} // namespace dw4::game::social
