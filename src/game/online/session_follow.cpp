// Protocol 58 (docs/SEAMLESS.md 6.3 "Round 026"): a lone member's START window
// makes way for a member that joins.
//
// Nothing here reaches the engine but the own pad: the window is backed out of
// with ordinary presses, recorded like any other press.
#include "session.hpp"

#include <algorithm>
#include <cmath>

namespace dw4::game::online {
namespace w = wire;

void Session::on_follow(const w::Follow& m, double now) {
    switch (m.op) {
    case w::FollowOp::knock:
        // (Somebody waits for this member's START window, 5.2; told again every 2 s while it lasts.)
        if (m.inst != inst_ || m.visit != visit_) break;
        if (now - knock_at_ >= kKnockAge) trace("knock inst=%u visit=%u member=%u waiting=%u", m.inst, m.visit, m.member, unsigned(m.state));
        knock_inst_ = m.inst;
        knock_visit_ = m.visit;
        knock_name_ = m.name;
        knock_at_ = now;
        if (!m.name.empty() && m.member != 0) names_[m.member] = m.name;
        break;
    default: break; // (an op of a later relay)
    }
}

// ---- the START window

std::string Session::waited_for() const {
    for (int s = 0; s < 4; ++s)
        if (s != slot_ && (present_ & (1u << s)) && slot_members_[std::size_t(s)] != kNoMember) return slot_name(s);
    return "the others";
}

PadSample Session::menu_yield(const PadSample& local, double now) {
    PadSample out = local;
    const bool start_held = (local.buttons & pad_button::start) != 0;
    if (!start_held) yield_start_up_ = true;
    const bool knocked = knock_inst_ == inst_ && knock_visit_ == visit_ && now - knock_at_ < kKnockAge;
    const bool alone = (mode_ == Mode::solo || mode_ == Mode::sealed) && !hub_ && present_ == std::uint8_t(1u << slot_);
    if (!alone || !(knocked || event_held_) || config_.test_no_yield) {
        // (The START press that came while it was masked opens nothing afterwards.)
        if (!yield_start_up_) out.buttons &= ~pad_button::start;
        if (yield_since_ >= 0 && now - yield_wanted_at_ >= kYieldRest) yield_since_ = -1;
        return out;
    }
    yield_wanted_at_ = now;
    if (yield_since_ < 0) {
        yield_since_ = now;
        yield_steps_ = 0;
        yield_told_ = false;
        trace("menu yield inst=%u visit=%u tick=%u knock=%d held=%d", inst_, visit_, tick_, int(knocked), int(event_held_));
    }
    if (now - yield_since_ > kYieldLimit) return out; // (a page that ignores B: the player's pad again)
    const bool open = engine_.shared_status_open();
    if (!yield_told_ && (open || start_held) && (knocked || join_held_)) {
        // (Why the menu closes or does not open; a held JOIN names nobody.)
        yield_told_ = true;
        notice((knocked && !knock_name_.empty() ? knock_name_ : std::string("A player")) + " is joining you.");
    }
    if (open) {
        // The rhythm that leaves every page of the window: B in 3 of 30 steps.
        out = PadSample{};
        out.connected = local.connected;
        if (yield_steps_++ % 30 < 3) out.buttons = pad_button::b;
        if (start_held) yield_start_up_ = false;
    } else if (start_held) {
        out.buttons &= ~pad_button::start;
        yield_start_up_ = false;
    }
    return out;
}

} // namespace dw4::game::online
