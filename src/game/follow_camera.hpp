#pragma once

// A machine's own camera. The two edges of the host loop are deliberately
// separate: sample the local controller *before* submitting it, build the
// view of the actor *after* a step (including a predicted picture). Keep no
// addresses into the engine between either, or between two displays.
#include "camera_clearance.hpp"
#include "camera_settings.hpp"
#include "gestures.hpp"
#include "overhead_labels.hpp"
#include "vr_height.hpp"

#include "dw4/engine/managers.hpp"
#include "dw4/engine/strike.hpp"
#include "dw4/pad.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

namespace dw4::game {

namespace camera_detail {
inline constexpr float degree = std::numbers::pi_v<float> / 180.f;

// Control input is still relative to the game's box camera. Both cameras
// look along local -Z. yaw is the world heading of the new forward vector.
inline PadStick stage_stick(PadStick stick, float yaw, const engine::FrameCamera& stage) {
    engine::Mat4 inv;
    if (!engine::invert(stage.view, inv)) return stick;
    const float relative = yaw - std::atan2(-inv(2, 0), -inv(2, 2));
    const float c = std::cos(relative), s = std::sin(relative);
    const float x = stick.x * c - stick.y * s;
    const float y = stick.x * s + stick.y * c;
    const float limit = std::max({1.f, std::abs(x), std::abs(y)});
    return {x / limit, y / limit};
}

// Mouse look can take over from an idle pad without changing button prompts.
// Ignore the cursor motion SDL generates when returning the desktop pointer.
struct LookPointer {
    bool active{};
    double after{}, since{};
    PadStick travel{};

    bool capture(double now, bool allowed, bool keyboard, bool pad_event, const HostPadInput& pad, PadStick motion) {
        const auto held = [](PadStick s) { return std::abs(s.x) > .5f || std::abs(s.y) > .5f; };
        if (!allowed || (!keyboard && (pad_event || pad.buttons || held(pad.stick) || held(pad.c_stick)))) {
            active = false;
            after = now + .15;
            travel = {};
        } else if (keyboard) active = true;
        else if (!active && now >= after) {
            if (travel == PadStick{} || now - since > .25) {
                since = now;
                travel = {};
            }
            travel.x += motion.x;
            travel.y += motion.y;
            active = std::hypot(travel.x, travel.y) >= 3.f;
        }
        return active;
    }
};

struct Orbit {
    float yaw{}, pitch{}, dx{}, dy{};
    bool recenter{}, neutral{};

    void suspend() {
        dx = dy = 0;
        recenter = false;
        neutral = true;
    }

    void center(float heading) {
        yaw = heading;
        pitch = 14.f * degree;
    }

    // Right stick time follows the input clock. Mouse deltas already
    // represent displacement, so consume each once even above 60 Hz.
    void sample(PadSample& pad, const CameraSettings& cfg, bool advance, bool panel, float heading) {
        const float strength = std::hypot(pad.right.x, pad.right.y);
        if (panel) {
            suspend();
            return;
        }
        if (strength < .18f) neutral = false;
        float turn = -dx * .0036f * float(cfg.mouse) * .01f;
        float tilt = dy * .0032f * float(cfg.mouse) * .01f;
        dx = dy = 0;
        if (advance && !neutral && strength > .18f) {
            const float speed = std::min(1.f, (strength - .18f) / .62f);
            const float amount = speed * (.45f + .55f * speed) * float(cfg.stick) * .01f / strength;
            turn -= pad.right.x * amount * 3.5f * degree;
            tilt -= pad.right.y * amount * 1.8f * degree;
        }
        pad.right = {};
        if (recenter) {
            center(heading);
            recenter = false;
        } else if (turn || tilt) {
            yaw += std::clamp(turn, -45.f * degree, 45.f * degree);
            constexpr float up = 32.f;
            pitch = std::clamp(pitch + (cfg.invert_y ? -tilt : tilt), -up * degree, 78.f * degree);
        }
        yaw = std::remainder(yaw, 360.f * degree);
    }
};
} // namespace camera_detail

class FollowCamera {
    friend class LocalCameras;
    using Actor = engine::ModelCtrlManager::ModelRam;
    camera_detail::Orbit orbit_;
    CameraView view_{CameraView::original};
    int slot_{-1}, species_{-1};
    std::uint64_t serial_{}, shown_{};
    float height_{}, radius_{}, head_y_{};
    bool cut_{}, available_{};

    static float facing(const Actor& actor) {
        const auto& m = actor.node->matrix;
        return std::atan2(m(2, 0), m(2, 2));
    }

    const Actor* player(engine::Engine& game, const CameraSettings& cfg, int slot, bool private_view) {
        if (cfg.view == CameraView::original || slot < 0 || slot > 3 || !game.stage_active() ||
            game.loading() || game.rebooting() || game.held() ||
            game.stage_name() == "stag0103" || game.stage_name() == "stag0203") return nullptr;
        if (const auto* sound = game.get<engine::SoundManager>(); sound && sound->movie()) return nullptr;
        const auto* system = game.get<engine::GameSystem>();
        const auto* cameras = game.get<engine::CameraManager>();
        const auto* models = game.get<engine::ModelCtrlManager>();
        if (!system || !cameras || !models || cameras->demo_picture(slot)) return nullptr;
        if (!private_view)
            for (int i = 0; i < 4; ++i)
                if (i != slot && system->players[std::size_t(i)].joined) return nullptr;

        const auto* actor = models->player(slot);
        const auto state = gesture_standing(game, slot);
        if (!actor || !actor->node || !state.present || !state.alive || !state.control) return nullptr;
        // Keep the manual heading across a pause, panel, hurt animation or
        // change of form. Only entering the view or a new map sets facing.
        const bool start = view_ != cfg.view || slot != slot_ || state.load != serial_;
        if (start || !available_ || state.species != species_) {
            available_ = true;
            slot_ = slot;
            serial_ = state.load;
            species_ = state.species;
            view_ = cfg.view;
            if (start) {
                orbit_ = {};
                orbit_.center(facing(*actor));
            }
            height_ = std::clamp(form_label_height(species_), 8.f, 16.f);
            head_y_ = actor->node->matrix(3, 1) + height_ * float(cfg.height) * .01f;
            radius_ = height_ * float(cfg.distance) * .01f;
            shown_ = game.frame();
            cut_ = true;
        }
        return actor;
    }

public:
    bool active() const { return available_; }
    void interrupt() {
        if (available_) cut_ = true;
        available_ = false;
        orbit_.suspend();
    }
    void reset() {
        interrupt();
        slot_ = -1;
        orbit_ = {};
    }
    void suspend() { orbit_.suspend(); }
    void mouse(float dx, float dy) {
        if (available_ && std::isfinite(dx) && std::isfinite(dy)) {
            orbit_.dx += dx;
            orbit_.dy += dy;
        }
    }
    void center() { orbit_.recenter = true; }
    bool take_cut() {
        const bool changed = cut_;
        cut_ = false;
        return changed;
    }

    void sample(engine::Engine& game, const CameraSettings& cfg, int slot, bool private_view, PadSample& pad, bool advance,
                float look_yaw = 0.f, float snap = 0.f) {
        const auto* actor = player(game, cfg, slot, private_view);
        if (!actor) {
            interrupt();
            return;
        }
        // Disks and techniques use the D-pad and mouse wheel. Reserve
        // only the pause transition for the status menu.
        const bool panel = (pad.buttons & pad_button::start) != 0;
        if (!panel && snap != 0.f) {
            orbit_.yaw += snap;
            cut_ = true;
        }
        orbit_.sample(pad, cfg, advance, panel, facing(*actor));
        if (pad.left.x || pad.left.y)
            if (const auto& cam = game.get<engine::CameraManager>()->sampled_camera(slot))
                pad.left = camera_detail::stage_stick(pad.left, orbit_.yaw + look_yaw, *cam);
    }

    // A movie, defeat or second couch player may have arrived after input.
    // These are temporary overrides of one picture, alongside the gestures.
    bool picture(engine::Engine& game, const CameraSettings& cfg, int slot, bool private_view, engine::PictureOverrides& out,
                 bool first_person = false) {
        const auto* actor = player(game, cfg, slot, private_view);
        if (!actor) {
            interrupt();
            return false;
        }
        const auto& m = actor->node->matrix;
        const float top = m(3, 1) + height_ * float(cfg.height) * .01f;
        const float elapsed = game.frame() > shown_ ? float(std::min<std::uint64_t>(game.frame() - shown_, 6)) : 0.f;
        shown_ = game.frame();
        if (first_person)
            head_y_ = vr_jump_height(head_y_, top, height_, elapsed, actor->on_ground);
        else
            head_y_ = std::abs(top - head_y_) > height_ ? top : std::lerp(head_y_, top, 1.f - std::pow(.66f, elapsed));
        const auto* node = actor->node;
        const engine::Vec3f forward{std::sin(orbit_.yaw), 0, std::cos(orbit_.yaw)};
        const auto back = forward * -std::cos(orbit_.pitch) + engine::Vec3f{0.f, std::sin(orbit_.pitch), 0.f};
        auto* land = game.get<engine::HitLandManager>();
        const auto reach = [&](engine::Vec3f origin, engine::Vec3f delta) {
            return land ? camera_detail::clear_distance(land->world(), origin, origin + delta) : engine::length(delta);
        };
        // Start below a low ceiling even with the highest eye setting.
        const engine::Vec3f base{m(3, 0), m(3, 1) + height_ * .4f, m(3, 2)};
        const auto focus = base + engine::Vec3f{0, reach(base, {0, std::max(0.f, head_y_ - base.y), 0}), 0};
        if (first_person) {
            // Stable eye height per form. No orbit boom, shoulder offset or
            // animation-driven rotation. Physical pitch comes from the HMD.
            out.eye_hidden.push_back(node);
            if (const auto* weapons = game.get<engine::WeaponManager>()) weapons->picture_parts(slot, out.eye_hidden);
            out.camera = engine::FrameCamera{engine::look_at(focus, focus + forward, {0, 1, 0}),
                                              engine::perspective(float(cfg.fov) * camera_detail::degree, 640.f / 448.f, .12f, 4000.f)};
            return true;
        }
        const float ideal = height_ * float(cfg.distance) * .01f;
        const auto arm = back * ideal + engine::Vec3f{-forward.z, 0, forward.x} * (.32f * height_);
        const float length = engine::length(arm);
        // Contract at once at a wall, ease back as the path clears.
        radius_ = std::min(reach(focus, arm), std::lerp(radius_, length, 1.f - std::pow(.87f, elapsed)));
        const auto eye = focus + arm * (radius_ / length);
        if (radius_ < .6f * height_) {
            out.eye_hidden.push_back(node);
            if (const auto* weapons = game.get<engine::WeaponManager>()) weapons->picture_parts(slot, out.eye_hidden);
        }
        out.camera.emplace();
        out.camera->view = engine::look_at(eye, eye - back, {0, 1, 0});
        out.camera->projection = engine::perspective(float(cfg.fov) * camera_detail::degree, 640.f / 448.f, .2f, 4000.f);
        return true;
    }
};

// Both private cameras must be usable before either pad turns. In particular
// a scene, defeat or shared window restores the original view and controls
// together. A gap in occupied pad slots is allowed.
class LocalCameras {
    FollowCamera first_, second_;
    struct Pair { int left{-1}, right{-1}; };

    Pair select(engine::Engine& game, CameraSettings& cfg, bool network) {
        Pair slots;
        if (cfg.split_screen && !network && !game.online().enabled) {
            if (const auto* sys = game.get<engine::GameSystem>()) {
                for (int i = 0; i < 4; ++i) {
                    if (!sys->players[std::size_t(i)].joined) continue;
                    if (slots.left < 0) slots.left = i;
                    else if (slots.right < 0) slots.right = i;
                    else {
                        slots = {};
                        break;
                    }
                }
            }
        }
        if (slots.right >= 0) {
            cfg.view = CameraView::follow;
            if (first_.player(game, cfg, slots.left, true) && second_.player(game, cfg, slots.right, true)) return slots;
        }
        second_.interrupt();
        return {};
    }

public:
    bool active() const { return first_.active(); }
    void strike_direction(PadSample& pad, float bearing, std::optional<float> pitch = {}) const {
        if (!first_.active() || second_.active() || !std::isfinite(bearing)) return;
        const float yaw = first_.orbit_.yaw + bearing;
        pad.buttons |= pad_button::directed;
        pad.right = {std::sin(yaw), std::cos(yaw)};
        if (pitch) pad.right = engine::strike::hand_aim(pad.right, *pitch);
    }
    void mouse(float dx, float dy) { first_.mouse(dx, dy); }
    // Touch is sampled at the headset rate. Do not cut the interpolated
    // picture on each continuous turn or rotate a split-screen camera.
    void turn_continuously(float radians) {
        if (first_.active() && !second_.active() && std::isfinite(radians) && radians != 0.f)
            first_.orbit_.yaw = std::remainder(first_.orbit_.yaw + radians, 360.f * camera_detail::degree);
    }
    void center() { first_.center(); }
    void reset() { first_.reset(); second_.reset(); }
    void suspend() { first_.suspend(); second_.suspend(); }
    bool take_cut() {
        const bool changed = first_.take_cut();
        return second_.take_cut() || changed;
    }

    void sample(engine::Engine& game, CameraSettings cfg, int own, bool network, std::span<PadSample> pads, bool advance,
                float look_yaw = 0.f, float snap = 0.f) {
        const auto slots = select(game, cfg, network);
        if (slots.right < 0) {
            first_.sample(game, cfg, own, network, pads[0], advance, look_yaw, snap);
        } else {
            first_.sample(game, cfg, slots.left, true, pads[std::size_t(slots.left)], advance);
            second_.sample(game, cfg, slots.right, true, pads[std::size_t(slots.right)], advance);
        }
    }

    bool picture(engine::Engine& game, CameraSettings cfg, int own, bool network,
                 engine::PictureOverrides& left, engine::PictureOverrides& right, bool first_person = false) {
        const auto slots = select(game, cfg, network);
        if (slots.right < 0) return first_.picture(game, cfg, own, network, left, first_person);
        right = left; // identical gestures, independent eye occlusion
        return first_.picture(game, cfg, slots.left, true, left) && second_.picture(game, cfg, slots.right, true, right);
    }
};

} // namespace dw4::game
