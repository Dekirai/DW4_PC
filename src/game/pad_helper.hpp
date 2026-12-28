#pragma once

// Optional local shortcuts. Their output is an ordinary pad sample, so every
// peer, replay and save state sees the same sequence of real game inputs.
#include "dw4/engine/managers.hpp"
#include "dw4/pad.hpp"

#include <algorithm>
#include <cmath>

namespace dw4::game {

class PadHelper {
public:
    // Only the last simulated picture is available, even on a delayed link.
    struct View {
        bool blocked{}, standing{};
        bool release_for_swing{};
    };

    static const engine::ModelCtrlManager::ModelRam* ready_player(const engine::Engine& engine, int slot) {
        if (slot < 0 || slot >= 4) return nullptr;
        const auto* models = engine.get<engine::ModelCtrlManager>();
        const auto* actor = models ? models->player(slot) : nullptr;
        const auto* windows = engine.get<engine::SubWindowManager>();
        if (!actor || !engine.stage_active() || engine.loading() || !engine.pad_input_enabled() || engine.main_lobby() ||
            engine.own_input_held(slot) || (windows && (windows->shared_window_open() || windows->own_window_open(slot))) ||
            actor->panel_open || !actor->control_enabled || actor->hp <= 0 || actor->frozen ||
            actor->seq_name.find("DMG") != std::string::npos || actor->seq_name == "SQ_STUN" || actor->seq_name == "SQ_SLEP")
            return nullptr;
        return actor;
    }

    void step(PadSample& pad, const engine::Engine& engine, int slot, bool rapid, bool easy, int delay, bool advance = true) {
        View view;
        const auto* actor = ready_player(engine, slot);
        view.blocked = !actor;
        if (actor) {
            view.standing = actor->seq_name == "SQ_WAIT" || actor->seq_name == "SQ_WALK";
            // The one-handed dagger can reach Atck01 on the next pulse.
            // Leave A up until that wait has seen a release for this swing.
            // A previous swing's combo_released survives until phase 1.
            view.release_for_swing = actor->seq_name == "SQ_ATCK1" && !(actor->combo_phase && actor->combo_released);
        }
        apply(pad, view, rapid, easy, delay, advance);
    }

    void apply(PadSample& pad, View view, bool rapid, bool easy, int delay, bool advance = true) {
        namespace b = pad_button;
        // A refresh between two due INPUTs can start a slam, cancel it
        // or request a panel. Only a due pad advances the button rhythm.
        const auto buttons = pad.buttons;
        const bool guard = (buttons & b::b) != 0;
        const bool attack = (buttons & b::a) != 0;
        const bool new_attack = attack && !held_;
        held_ = attack;
        if (!attack) consumed_ = false;
        // A menu key may already be on the way to the simulation. Stop
        // locally now and wait for a closed panel plus the input delay.
        constexpr auto menu = b::l | b::r | b::z | b::y | b::start | b::buffs | b::heal_technique | b::down;
        if (!pad.connected || view.blocked || (buttons & menu)) {
            cooldown_ = std::clamp(delay, 0, 120) + 10;
            phase_ = guard_frames_ = 0;
            slam_ = consumed_ = guarding_ = false;
            return;
        }
        if (cooldown_) {
            if (advance) --cooldown_;
            return;
        }
        if (consumed_) pad.buttons &= ~b::a;
        if (!guard || !easy || (buttons & b::x)) {
            guard_frames_ = 0;
            slam_ = guarding_ = false;
        } else {
            // Game control is suspended for the guard itself (about 23
            // frames). Stick taps sent before control returns do not count.
            if (!guard_frames_) guarding_ = view.standing;
            // A direction is required for the Slam shortcut. With the stick
            // at rest, pass both buttons through exactly as they were pressed.
            if (!slam_ && new_attack && (view.standing || (guarding_ && guard_frames_ < kGuardFrames)) &&
                std::hypot(pad.left.x, pad.left.y) >= 0.4f) {
                slam_ = consumed_ = true;
                pad.buttons &= ~b::a;
                phase_ = 0;
                direction_ = pad.left;
            }
            if (guard_frames_ < kGuardFrames) {
                if (advance) ++guard_frames_;
            } else if (slam_) {
                pad.left = phase_ % 4 < 2 ? PadStick{} : direction_;
                if (advance && ++phase_ == 8) slam_ = false;
            }
            return;
        }
        if (rapid && !guard && !consumed_ && !(buttons & b::x)) {
            pad.buttons &= ~b::a;
            if (!view.release_for_swing && phase_ % 4 < 2) pad.buttons |= b::a;
            if (advance) phase_ = (phase_ + 1) % 4;
        } else phase_ = 0;
    }

private:
    // A guard may end on step 24. Control reads the stick on the next step.
    static constexpr int kGuardFrames = 26;
    int cooldown_{}, phase_{}, guard_frames_{};
    bool slam_{}, guarding_{}, held_{}, consumed_{};
    PadStick direction_{};
};

} // namespace dw4::game
