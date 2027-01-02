#pragma once

#include "vr_swing.hpp"
#include "vr_comfort.hpp"
#include "vr_gestures.hpp"
#include "vr_social_input.hpp"
#include "dw4/pad.hpp"

#include <cmath>
#include <functional>
#include <numbers>
#include <utility>

namespace dw4::game {

// Host controls only. Never change a character, timer or hitbox directly.
enum class VrPlace { blocked, start_prompt, menu, quick, lobby, field };

// SteamVR may reserve the left system button for its dashboard. Resolve
// the alternate shortcut once per presentation, before F1 or game input.
class VrMenuButton {
    enum class Press { blocked, ready, down };
    Press press_ = Press::blocked;
    double since_ = 0;
    bool left_ready_ = false;

public:
    bool update(std::array<VrHand, 2>& hands, double now, bool allowed) {
        const auto& left = hands[0];
        auto& right = hands[1];
        const bool menu = allowed && left_ready_ && left.connected && left.menu;
        left_ready_ = allowed && left.connected && !left.menu;

        // A short click becomes one Z tap on release. A long click, a
        // change of focus or a disconnect consumes the entire gesture.
        const bool down = std::exchange(right.click, false);
        if (!right.connected || !allowed || menu) {
            press_ = Press::blocked;
            return menu;
        }
        if (down || press_ == Press::down)
            right.stick_x = right.stick_y = 0;
        if (press_ == Press::down && now - since_ >= .6) {
            press_ = Press::blocked;
            return true;
        }
        if (!down) {
            right.click = press_ == Press::down;
            press_ = Press::ready;
        } else if (press_ == Press::ready) {
            press_ = Press::down;
            since_ = now;
        }
        return false;
    }
};

class VrControls {
    VrSwing swing_;
    VrGestures gestures_;
    VrPlace previous_ = VrPlace::blocked;
    std::uint32_t blocked_ = 0, held_ = 0, pending_ = 0;
    bool stroke_ = false, aim_ = false;
    bool aiming_ = false, attacking_ = false, ready_ = false;
    bool left_handed_ = false, reaching_ = false, pending_use_ = false;
    enum class Grip { released, normal, social };
    std::array<Grip, 2> grips_{};
    std::array<bool, 2> trigger_down_{}, trigger_blocked_{};
    bool dual_ = false;
    int grip_hand_ = -1, attack_hand_ = -1, tick_hand_ = -1;
    bool touch_b_held_ = false, touch_b_blocked_ = false;
    unsigned controllers_ = 0;
    // A vertical flick must not also turn, even if the stick passes
    // diagonally through the horizontal range on its way back.
    enum class Look { neutral, turning, spent };
    Look look_ = Look::spent;
    VrTurn turn_ = VrTurn::snap;
    float snap_ = 0.f, smooth_ = 0.f;
    double last_read_ = 0;

    static PadStick stick(const VrHand& hand) {
        const float length = std::hypot(hand.stick_x, hand.stick_y);
        if (!hand.connected || !std::isfinite(length) || length < .18f) return {};
        const float gain = std::min(1.f, (length - .18f) / .82f) / length;
        return {hand.stick_x * gain, hand.stick_y * gain};
    }

public:
    void reset() { *this = {}; }

    HostPadInput read(const std::array<VrHand, 2>& hands, const engine::Mat4& head, double now, VrPlace place,
                      const VrComfort& cfg = {}, bool can_interact = false, bool technique_panel = false,
                      bool social_enabled = false, const std::function<std::uint32_t(int)>& holster = {},
                      bool firing_weapon = false) {
        namespace key = pad_button;
        const auto& left = hands[0];
        const auto& right = hands[1];
        if (!left.connected && !right.connected) {
            reset();
            return {};
        }
        HostPadInput pad;
        pad.stick = stick(left);
        const auto look = stick(right);
        auto& buttons = pad.buttons;
        const unsigned mask = unsigned(left.connected) | (unsigned(right.connected) << 1);
        const bool walking = place == VrPlace::field || place == VrPlace::lobby;
        if (walking && cfg.hand_movement) {
            if (const auto yaw = vr_hand_heading(hands[cfg.left_handed ? 1 : 0], head)) {
                const float c = std::cos(*yaw), s = std::sin(*yaw);
                pad.stick = {pad.stick.x * c - pad.stick.y * s, pad.stick.x * s + pad.stick.y * c};
            }
        }
        // A grip starts as either a panel command or a social action.
        // Moving the hand while holding it must never change that choice.
        for (std::size_t i = 0; i < hands.size(); ++i) {
            auto& g = grips_[i];
            if (!hands[i].connected || !(hands[i].grip > .45f)) g = Grip::released;
            else if (hands[i].grip > .6f && g == Grip::released) {
                const bool social = walking && social_enabled && (i ? vr_pointing(hands, head) :
                                               cfg.voice_chat && vr_speaking(hands, head));
                g = social ? Grip::social : Grip::normal;
            }
            if (g == Grip::normal) buttons |= i ? key::r : key::l;
        }
        const bool social = grips_[0] == Grip::social || grips_[1] == Grip::social;
        const bool was_walking = previous_ == VrPlace::field || previous_ == VrPlace::lobby;
        const bool swap = walking && cfg.left_handed;
        const bool dual = cfg.dual_triggers && firing_weapon && place == VrPlace::field;
        const bool change = swap != (was_walking && left_handed_) || dual != dual_;
        if (change || mask != controllers_) grip_hand_ = -1;
        const bool fresh_grip = grip_hand_ < 0;
        bool firing = false;
        for (std::size_t i = 0; i < hands.size(); ++i) {
            const bool down = hands[i].connected && hands[i].trigger > .55f;
            if (!down) trigger_blocked_[i] = false;
            else if (trigger_down_[i] && change) trigger_blocked_[i] = true;
            trigger_down_[i] = down;
            if (!down || trigger_blocked_[i]) continue;
            if (dual) {
                // A simultaneous squeeze starts just one native attack.
                if (fresh_grip && (grip_hand_ < 0 || (i == 0) == swap)) grip_hand_ = int(i);
                firing = true;
            } else buttons |= (i == 0) == swap ? key::a : key::b;
        }
        if (!firing) grip_hand_ = -1;
        else {
            // An overlap cannot steal aim or feed an extra attack during
            // cooldown. Let the original hand release A (including its
            // charge), then pass control to the other still-held trigger
            // only after a real input tick has seen that release and idle.
            if (!trigger_down_[grip_hand_] || trigger_blocked_[grip_hand_]) {
                const int next = 1 - grip_hand_;
                if (can_interact || buttons || blocked_) trigger_blocked_[next] = true;
                else if (attack_hand_ < 0 && ready_) grip_hand_ = next;
            }
            if (trigger_down_[grip_hand_] && !trigger_blocked_[grip_hand_]) buttons |= key::a;
        }
        dual_ = dual;
        // The same physical B changes from jump to cancel. Wait for its own
        // release on transitions, independently of left X and the guard trigger.
        const bool touch_b = right.connected && right.secondary;
        if (!touch_b) touch_b_blocked_ = false;
        else if (mask != controllers_ || previous_ == VrPlace::blocked || place == VrPlace::blocked ||
                 (touch_b_held_ && place != previous_)) touch_b_blocked_ = true;
        touch_b_held_ = touch_b;
        if (left.connected) {
            if (left.primary) buttons |= key::x;
            if (left.secondary) buttons |= key::y;
            if (left.click) buttons |= key::start;
        }
        if (right.connected) {
            if (right.primary) buttons |= key::a;
            if (touch_b && !touch_b_blocked_) buttons |= walking ? key::x : key::b;
            if (right.click) buttons |= key::z;
        }
        const double elapsed = now - last_read_;
        last_read_ = now;
        smooth_ = 0.f;
        if (mask != controllers_ || place != previous_ || turn_ != cfg.turn || change) {
            turn_ = cfg.turn;
            if (mask != controllers_ || previous_ == VrPlace::blocked) blocked_ |= buttons;
            left_handed_ = cfg.left_handed;
            controllers_ = mask;
            previous_ = place;
            pending_ = 0;
            aim_ = stroke_ = aiming_ = attacking_ = ready_ = pending_use_ = false;
            attack_hand_ = tick_hand_ = -1;
            look_ = Look::spent;
            snap_ = 0.f;
            swing_.reset();
            gestures_.reset();
        }
        if (place == VrPlace::blocked) {
            blocked_ = buttons;
            held_ = 0;
            return {};
        }
        blocked_ &= buttons;
        buttons &= ~blocked_;
        // These two prompts only accept Start. Consume a fresh Touch
        // confirm until release so it cannot also pick Game Start or a box.
        if (place == VrPlace::start_prompt && (buttons & key::a)) {
            if (!(held_ & key::a)) buttons |= key::start;
            blocked_ |= key::a;
            buttons &= ~key::a;
        }
        const float ax = std::abs(look.x), ay = std::abs(look.y);
        const bool horizontal = ax > ay;
        if (!walking) {
            if (std::max(ax, ay) >= .65f)
                buttons |= horizontal ? (look.x > 0 ? key::right : key::left) : (look.y > 0 ? key::up : key::down);
        } else if (std::hypot(look.x, look.y) < (cfg.turn == VrTurn::smooth ? .08f : .3f)) {
            look_ = Look::neutral;
        } else {
            if (look_ == Look::neutral) {
                if (horizontal && cfg.turn == VrTurn::smooth && ax > .08f)
                    look_ = Look::turning;
                else if (std::max(ax, ay) >= .65f) {
                    look_ = Look::spent;
                    if (!horizontal) {
                        if (place == VrPlace::lobby) buttons |= look.y > 0 ? key::up : key::down;
                        else buttons |= look.y > 0 ? key::right : key::left;
                    } else if (cfg.turn == VrTurn::snap)
                        snap_ = (look.x > 0 ? -1.f : 1.f) * float(cfg.snap_angle) * std::numbers::pi_v<float> / 180.f;
                }
            }
            // One step per display frame, independent of the 60 Hz simulation,
            // rollback or a network stall. Never pay back a tracking gap.
            if (look_ == Look::turning && horizontal && elapsed > 0 && elapsed <= .1) {
                const float speed = std::clamp((ax - .08f) / .92f, 0.f, 1.f);
                const float radians = float(cfg.turn_speed) * std::numbers::pi_v<float> / 180.f;
                smooth_ = -std::copysign(speed * (.45f + .55f * speed), look.x) * radians *
                          float(std::min(elapsed, 1.0 / 30.0));
            }
        }
        // Confirm only a reachable prompt or a selected technique. Cancel a
        // pending reach if the panel/target disappears before the input tick.
        const bool reaching = (walking && can_interact && cfg.environment_gestures) ||
                              (place == VrPlace::quick && technique_panel && cfg.tech_gestures);
        if (reaching != reaching_) {
            reaching_ = reaching;
            gestures_.reset();
            if (pending_use_) pending_ &= ~key::a;
            pending_use_ = false;
        }
        VrGestures::Action gesture;
        if (buttons || blocked_ || touch_b_blocked_ || social || (!reaching && place != VrPlace::field)) {
            gestures_.reset();
        } else {
            gesture = gestures_.update(hands, head, now, cfg, place == VrPlace::field, reaching);
            buttons |= gesture.button;
            if (gesture.holster >= 0 && holster) buttons |= holster(gesture.holster);
            if (gesture.button == key::a) pending_use_ = true;
        }
        // A swing cannot confirm a conversation, use a disk, buy an item,
        // or enter an exit. Suppress new motion while operating the pad.
        if (!cfg.swing_attacks || place != VrPlace::field || buttons || blocked_ || touch_b_blocked_ ||
            social || gesture.busy || can_interact) {
            swing_.reset();
            stroke_ = false;
        } else if (swing_.update(hands, head, now, cfg)) {
            stroke_ = true;
        }
        // A short tap can fall entirely between two simulation ticks.
        const auto pressed = buttons & ~held_;
        if (place == VrPlace::field && !can_interact && (pressed & key::a)) {
            aim_ = true;
            attack_hand_ = grip_hand_;
        }
        pending_ |= pressed;
        held_ = buttons;
        pad.buttons |= pending_;
        return pad;
    }

    float take_smooth_turn() { return std::exchange(smooth_, 0.f); }
    bool aiming() const { return aiming_; }
    int shooting_hand() const { return aiming_ ? tick_hand_ : grip_hand_; }

    // Called on the local input clock, before the stage camera transform.
    float sample(PadSample& pad, bool can_fight, bool advance, bool charge_release = false,
                 bool attack_ready = true) {
        aiming_ = false;
        if (!advance) return 0.f;
        pending_ = 0;
        pending_use_ = false;
        const bool stroke = std::exchange(stroke_, false);
        const bool aim = std::exchange(aim_, false);
        const bool holding = (held_ & pad_button::a) != 0;
        const bool allowed = can_fight && previous_ == VrPlace::field &&
            !(pad.buttons & (pad_button::b | pad_button::start | pad_button::x | pad_button::l | pad_button::r | pad_button::z));
        const bool releasing = charge_release && attacking_ && !holding;
        const bool repeat = attack_ready && !ready_ && holding && attacking_;
        ready_ = attack_ready;
        attacking_ = allowed && holding && (aim || attacking_);
        if (allowed && (releasing || repeat || (attack_ready && (stroke || aim)))) {
            if (stroke) pad.buttons |= pad_button::a;
            // Before the camera transform, forward always means the HMD
            // (or the selected controller for guns). Only take the stick
            // on a strike tick, never throughout a cooldown or charge.
            aiming_ = true;
            tick_hand_ = stroke ? -1 : attack_hand_;
            pad.left = {0.f, .8f};
        }
        if (!holding) attack_hand_ = -1;
        return std::exchange(snap_, 0.f);
    }
};

} // namespace dw4::game
