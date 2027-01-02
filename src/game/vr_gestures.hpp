#pragma once

#include "vr_comfort.hpp"
#include "vr_hand.hpp"
#include "dw4/pad.hpp"

#include <array>

namespace dw4::game {

// Gestures produce only normal GameCube inputs. A reach requires positive
// context from the host, never an inference from a nearby screen or object.
class VrGestures {
    struct Draw {
        double since = -1, departed = -1;
        engine::Vec3f local{}, room{};

        bool update(bool docked, double now, engine::Vec3f offset, engine::Vec3f grip,
                    float dwell, float window, bool lowest = false) {
            if (docked) {
                const bool start = since < 0 || departed >= 0;
                if (start) {
                    since = now;
                    departed = -1;
                }
                if (!lowest || start || grip.y < room.y) {
                    local = offset;
                    room = grip;
                }
                return false;
            }
            if (since < 0) return false;
            if (departed < 0) departed = now;
            if (departed - since < dwell || now - departed > window) {
                *this = {};
                return false;
            }
            return true;
        }
    };

    Draw hips_[2], shoulders_[2], reach_, pickup_;
    double guard_since_ = -1, previous_ = -1;
    bool guarding_ = false;

public:
    struct Action {
        std::uint32_t button = 0;
        bool busy = false; // do not also recognise this motion as a swing
        int holster = -1;
    };

    void reset() { *this = {}; }

    Action update(const std::array<VrHand, 2>& hands, const engine::Mat4& head, double now,
                  const VrComfort& cfg, bool combat, bool reaching) {
        if (!std::isfinite(now) || now < 0 || !vr_tracked_pose(head)) {
            reset();
            return {};
        }
        if (now < previous_ || now - previous_ > .08) reset();
        previous_ = now;
        const auto l = vr_hand_offset(hands[0], head), r = vr_hand_offset(hands[1], head);
        const auto chest = [](engine::Vec3f v) {
            return std::abs(v.x) < .38f && v.y >= -.4f && v.y <= .04f && v.z > .15f && v.z < .60f;
        };
        if (combat && cfg.physical_guard && l && r && chest(*l) && chest(*r) &&
            std::min(l->x, -r->x) > (guarding_ ? -.01f : .035f) && std::abs(l->z - r->z) < .22f) {
            if (guard_since_ < 0) guard_since_ = now;
            guarding_ = now - guard_since_ >= .09;
            hips_[0] = hips_[1] = shoulders_[0] = shoulders_[1] = reach_ = pickup_ = {};
            return {guarding_ ? pad_button::b : 0u, true};
        }
        guard_since_ = -1;
        guarding_ = false;

        bool busy = false;
        for (std::size_t i = 0; i < 2; ++i) {
            auto& hip = hips_[i];
            auto& shoulder = shoulders_[i];
            const auto& p = i ? r : l;
            const float side = i ? 1.f : -1.f;
            if (!combat || !cfg.holsters || !p || p->x * side < .09f || p->x * side > .50f ||
                p->z < -.28f || p->z > .65f) {
                hip = shoulder = {};
                continue;
            }
            const auto grip = engine::transform_point({}, hands[i].pose);
            const bool back = p->y > -.24f && p->y < .14f && p->x * side > .16f && p->z < .055f;
            if (shoulder.update(back, now, *p, grip, .18f, .40f)) {
                busy = true;
                if (p->z - shoulder.local.z >= .24f &&
                    engine::dot(grip - shoulder.room, vr_flat_forward(head)) >= .22f) {
                    reset();
                    return {0, true, 2};
                }
            }
            const bool docked = p->y < -.48f && p->z < .16f;
            if (!hip.update(docked, now, *p, grip, .18f, .40f)) continue;
            busy = true;
            if (p->y - hip.local.y >= .20f && grip.y - hip.room.y >= .18f) {
                reset();
                return {0, true, int(i)};
            }
        }

        const auto& hand = hands[cfg.left_handed ? 0 : 1];
        const auto& p = cfg.left_handed ? l : r;
        const float span = std::clamp(cfg.reach, 40, 85) / 100.f;
        // A field prompt means a labelled item the folder can accept.
        // Stay forward of both holsters. Pause low, then lift relative to
        // both the headset and the room so nodding cannot pick anything up.
        if (combat && reaching && p && std::abs(p->x) < .40f && p->z > .22f && p->z < .80f) {
            const auto grip = engine::transform_point({}, hand.pose);
            const bool low = p->y < -std::max(.34f, .72f * span) &&
                             (pickup_.since < 0 || grip.y < pickup_.room.y + .025f);
            if (pickup_.update(low, now, *p, grip, .17f, .65f, true)) {
                busy = true;
                if (p->y - pickup_.local.y >= .26f * span && grip.y - pickup_.room.y >= .24f * span) {
                    reset();
                    return {pad_button::a, true};
                }
            }
        } else pickup_ = {};
        if (!reaching || !p || std::abs(p->x) > .40f || p->y < -.45f || p->y > .15f) {
            reach_ = {};
        } else {
            const auto grip = engine::transform_point({}, hand.pose);
            const bool docked = p->z > .07f && p->z < .44f * span && p->y < -.08f;
            if (reach_.update(docked, now, *p, grip, .20f, .52f)) {
                busy = true;
                if (p->z >= .80f * span && p->z - reach_.local.z >= .36f * span &&
                    engine::dot(grip - reach_.room, vr_flat_forward(head)) >= .32f * span) {
                    reset();
                    return {pad_button::a, true};
                }
            }
        }
        return {0, busy};
    }
};

} // namespace dw4::game
