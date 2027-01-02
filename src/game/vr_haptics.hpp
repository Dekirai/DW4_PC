#pragma once

#include "vr_comfort.hpp"
#include "vr_hand.hpp"
#include "dw4/engine/managers.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <utility>

namespace dw4::game {

// Local feedback only. Several presents may see one simulation frame, and
// several confirmed hits may arrive between presents. Play the strongest
// cue per hand once and never vibrate in response to a raw trigger press.
class VrHaptics {
public:
    struct State {
        std::uint64_t load{}, frame{};
        std::uint32_t life{}, sequence{};
        int hp{};
        bool shot{}, blocked{}, charged{};
    };

private:
    State last_{};
    int slot_ = -1;
    double previous_ = -1;
    std::array<double, 2> next_{};
    bool hit_ = false, crit_ = false;

public:
    void reset() { *this = {}; }

    void observe(std::span<const engine::PortEvent> events, int slot) {
        if (slot < 0 || slot != slot_) return;
        using Kind = engine::PortEvent::Kind;
        for (const auto& event : events) {
            if (event.slot != slot) continue;
            if (event.kind == Kind::critical_hit) crit_ = true;
            if ((event.kind == Kind::damage_dealt || event.kind == Kind::practice_damage) &&
                event.value > 0) hit_ = true;
        }
    }

    template<class Output>
    void present(const State& state, int slot, const std::array<VrHand, 2>& hands, const VrComfort& cfg,
                 double now, Output output) {
        if (!cfg.haptics || slot < 0 || slot >= 4 || !std::isfinite(now) || now < 0) {
            reset();
            return;
        }
        const auto old = std::exchange(last_, state);
        const auto dt = now - std::exchange(previous_, now);
        const bool crit = std::exchange(crit_, false), hit = std::exchange(hit_, false);
        // Establish a fresh baseline after a pause, map load, rollback,
        // character change, clock reset or loss of headset focus.
        if (std::exchange(slot_, slot) != slot || state.load != old.load || state.life != old.life ||
            state.frame < old.frame || dt < 0 || dt > .20) {
            next_ = {};
            return;
        }
        const bool start = state.sequence != old.sequence;
        const std::size_t main = cfg.left_handed ? 0 : 1;
        const auto pulse = [&](std::size_t side, float seconds, float hz, float strength) {
            if (!hands[side].connected || !hands[side].tracked || now < next_[side]) return;
            output(side, seconds, hz, strength);
            next_[side] = now + .025;
        };
        if (state.hp < old.hp) {
            pulse(0, .055f, 68.f, .60f);
            pulse(1, .055f, 68.f, .60f);
        } else if (start && state.blocked) {
            pulse(1 - main, .055f, 100.f, .65f);
        }
        if (crit) pulse(main, .070f, 170.f, .86f);
        else if (hit) pulse(main, .035f, 120.f, .47f);
        else if (state.charged && !old.charged) pulse(main, .060f, 215.f, .40f);
        else if (start && state.shot) pulse(main, .024f, 155.f, .35f);
    }

    template<class Touch, class System>
    void update(const engine::Engine& game, int slot, const std::array<VrHand, 2>& hands,
                const VrComfort& cfg, double now, Touch& touch, System& system, int trigger_hand = -1) {
        const auto* models = game.get<engine::ModelCtrlManager>();
        const auto* players = game.get<engine::GameSystem>();
        const auto* model = models && slot >= 0 && slot < 4 ? models->player(slot) : nullptr;
        if (!model || !players || !game.stage_active() || game.loading() || game.held() || game.replay()) {
            reset();
            return;
        }
        const auto& player = players->players[std::size_t(slot)];
        const auto* stage = game.stage_snapshot();
        const bool attack = model->seq_name == "SQ_ATCK1";
        const State state{
            stage ? stage->serial : 0, game.frame(), model->life, model->sequence_serial, player.hp,
            attack && player.stats.weapon_skill_no == 4,
            model->seq_name == "SQ_GUARDR",
            attack && model->wait_name && *model->wait_name == "Atck03"
        };
        auto local = cfg;
        if (trigger_hand == 0 || trigger_hand == 1) local.left_handed = trigger_hand == 0;
        present(state, slot, hands, local, now, [&](std::size_t side, float seconds, float hz, float strength) {
            touch.vibrate(system, side, seconds, hz, strength);
        });
    }
};

} // namespace dw4::game
