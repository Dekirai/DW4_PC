#include "session.hpp"

#include <cmath>

namespace dw4::game::online {
namespace t = dw4::engine::timed;
namespace w = wire;

void Session::on_run_state(const w::RunState& m) {
    const t::Rules rules{t::Kind(m.kind), m.course, m.difficulty, m.cap, m.players,
                         m.id, m.week, m.seed, m.enemies};
    // The next week's offer and an outstanding party invitation are
    // independent. Neither adjusts the rules of an active visit.
    if (m.state == 0) timed_week_end_ = m.week ? now_ + m.milliseconds / 1000.0 : 0;
    else timed_offer_end_ = m.state == 1 || m.state == 2 ? now_ + m.milliseconds / 1000.0 : 0;
    if (!m.text.empty()) chat_system(m.text, now_, m.state != 0);
    if (m.state == 1) chat_system("D-pad Down in the lobby, then Challenges to answer.", now_, true);
    if (m.state == 3) {
        if (timed_id_ == m.id && engine_.timed_run()) return;
        // GO is an order in our private lobby. It must not move a character
        // in a shared instance or one already on the way out.
        if (!hub_ || mode_ != Mode::solo || !rules.valid() || !engine_.timed_start(rules)) {
            send(w::Type::run_op, w::encode(w::RunOp{5, m.kind, m.id}));
            chat_system("Challenge could not start. Return to the lobby and try again.", now_, true);
            return;
        }
        timed_id_ = m.id;
        weekly_target_id_ = m.id;
        weekly_target_ms_ = rules.kind == t::Kind::weekly ? m.milliseconds : 0;
        timed_leave_sent_ = false;
        timed_index_ = timed_phase_ = 0;
        departure_plan_ = 0;
        chosen_join_ = chosen_travel_ = false;
    }
    // A finish/cancellation notice is informational. Only DISSOLVE can
    // release the local story, after the final save and slot remap.
    engine_.timed_notice(rules, m.state);
}

void Session::timed_after_step(std::uint32_t executed) {
    const auto* r = engine_.timed_run();
    if (!r) {
        if (hub_ && mode_ == Mode::solo) {
            timed_id_ = 0;
            // Only the private menu sees these rounded, monotonic countdowns.
            // The server alone decides whether to accept a request.
            const auto left = [&](double until, double unit) {
                return until > now_ ? std::uint32_t(std::ceil((until - now_) / unit)) : 0u;
            };
            engine_.timed_clock(left(timed_week_end_, 60), left(timed_offer_end_, 1));
            const auto pick = engine_.timed_choice();
            if (pick.action) send(w::Type::run_op, w::encode(w::RunOp{pick.action, std::uint8_t(pick.kind), pick.id}));
        }
        return;
    }
    if (hub_ || !timed_id_ || r->rules.id != timed_id_) return;
    // Catch-up can cross the threshold without a live after_step. A
    // continuing hold saturates at kLeave + 1. Act once on this machine's
    // first confirmed observation, never during prediction or replay.
    if (slot_ >= 0 && slot_ < 4) {
        const auto held = r->leave[std::size_t(slot_)];
        if (held < t::kLeave) timed_leave_sent_ = false;
        else if (!timed_leave_sent_ && held <= t::kLeave + 1 && r->phase != t::Phase::departing &&
                 r->phase != t::Phase::returning && connected()) {
            send(w::Type::run_op, w::encode(w::RunOp{5, std::uint8_t(r->rules.kind), timed_id_}));
            timed_leave_sent_ = connected();
        }
    }

    // Practice returns through the normal barrier, without any ranking marks.
    if (r->rules.practice()) return;

    // This is the committed frontier, before the next BARRIER. A predicted
    // kill or a load-state replay must never generate a mark.
    if (timed_index_ != r->index) {
        timed_index_ = r->index;
        timed_phase_ = 0;
    }
    auto phase = t::Mark::none;
    if (r->invalid) phase = t::Mark::invalid;
    else if (r->phase == t::Phase::returning && !r->cleared) phase = t::Mark::failed;
    else if (r->phase == t::Phase::won) phase = t::Mark::won;
    else if (r->finals() && r->phase == t::Phase::fight) phase = t::Mark::control;
    if (std::uint8_t(phase) <= timed_phase_) return;
    timed_phase_ = std::uint8_t(phase);
    // The Shrine may request a stage change in the very step that sets the
    // goal. Report its context before both the mark and park(), which would
    // otherwise suppress the ordinary end-of-step STATE.
    if (phase == t::Mark::won && r->rules.kind == t::Kind::weekly) report_state(now_, true);
    send(w::Type::run_mark, w::encode(w::RunMark{timed_id_, inst_, visit_, executed, r->index,
                                                 timed_phase_, r->falls, engine_.net_fingerprint()}));
}
} // namespace dw4::game::online
