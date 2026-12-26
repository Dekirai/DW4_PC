// Protocol 62 (docs/SEAMLESS.md 6.3 "Round 040", 12.2): the stage group's
// gestures, and the members' rows of a dungeon's result. The session carries them between the game (gesture_link.hpp) and
// the relay and remembers what a new engine or a new connection has to be told
// again. It looks at no figure and touches no engine: nothing here is
// simulation, nothing of it is in a pad, a snapshot or a fingerprint.
#include "session.hpp"

namespace dw4::game::online {
namespace w = wire;

bool Session::gestures_shared() const { return mode_ == Mode::sealed && !hub_ && inst_ != 0 && (present_ & ~(1u << slot_)) != 0; }

void Session::send_gesture(GestureOp op, int id, std::uint32_t tick) {
    // (A lobby's figures come with PRESENCE2, and an engine that plays on alone
    // has nobody to tell. From the barrier on the visit is over: the relay
    // forgets what stayed in it, and so did take_decision.)
    if ((mode_ != Mode::solo && mode_ != Mode::sealed) || hub_ || inst_ == 0) return;
    if (op == GestureOp::stays) own_gesture_ = OwnGesture{id, tick};
    else own_gesture_.reset();
    // (Between the loss of the connection and the RESUME: told after it.)
    if (!resume_after_lost_) tell_gesture(op, id, tick);
}

void Session::tell_gesture(GestureOp op, int id, std::uint32_t tick) {
    trace("gesture op=%u id=%d inst=%u visit=%u tick=%u at=%u", unsigned(op), id, inst_, visit_, tick, tick_);
    send(w::Type::gesture, w::encode(w::GestureWire{std::uint8_t(op), std::uint8_t(id), inst_, visit_, tick}));
}

void Session::on_gesture_of(const w::GestureOf& m) {
    // (It may come before this member's first own step: kept until the engine
    // is there. After a fork the child's new id came first, in REASSIGN.)
    if (m.inst == 0 || m.inst != inst_ || m.visit != visit_) return;
    trace("gesture_of slot=%u op=%u id=%u inst=%u visit=%u tick=%u reason=%u at=%u", unsigned(m.slot), unsigned(m.op), unsigned(m.gesture), m.inst,
          m.visit, m.tick, unsigned(m.reason), tick_);
    if (m.op == w::GestureOf::refused) {
        // The own picture goes on either way. Too many at once: the game's own
        // limit is lower, so it was a stalled line, and nobody needs to know.
        if (m.reason == w::GestureOf::not_available) notice("The others can't see this gesture.");
        return;
    }
    if (int(m.slot) == slot_ || m.member == member_id_) return;
    gesture_news_[m.slot] = GestureNews{{int(m.slot), GestureOp(m.op), int(m.gesture), m.tick}, true};
}

std::vector<GestureMessage> Session::take_gestures() {
    std::vector<GestureMessage> out;
    if (mode_ != Mode::solo && mode_ != Mode::sealed && mode_ != Mode::observing) return out;
    // (One whose JOIN has not applied yet: with it. One who is gone: never.)
    for (auto& news : gesture_news_)
        if (news && news->due && (present_ & (1u << news->message.slot))) {
            news->due = false;
            out.push_back(news->message);
        }
    return out;
}

// RESUME went out: the relay tells this member what stays of the others, and
// this member tells its own again. With its first tick, so that a gesture the
// others show all the time does not begin anew.
void Session::gestures_after_resume() {
    if (hub_ || inst_ == 0) return;
    if (own_gesture_) tell_gesture(GestureOp::stays, own_gesture_->id, own_gesture_->tick);
    else tell_gesture(GestureOp::stop, 0, tick_);
}

void Session::send_run_totals(w::RunTotals row) {
    // (Nobody else is in this stage group. Without a connection a group stands still: no run ends then.)
    if (!gestures_shared()) return;
    row.inst = inst_;
    row.visit = visit_;
    trace("run_totals %s ticks=%u damage=%u defeated=%u best=%u inst=%u visit=%u at=%u", row.dungeon.c_str(), row.ticks, row.damage, row.defeated, row.best_hit,
          inst_, visit_, tick_);
    send(w::Type::run_totals, w::encode(row));
}

void Session::on_run_totals_of(w::RunTotalsOf m) {
    if (hub_ || m.row.inst == 0 || m.row.inst != inst_ || m.row.visit != visit_ || int(m.slot) == slot_ || m.member == member_id_) return;
    trace("run_totals_of member=%u %s ticks=%u damage=%u defeated=%u best=%u at=%u", m.member, m.row.dungeon.c_str(), m.row.ticks, m.row.damage, m.row.defeated,
          m.row.best_hit, tick_);
    // (Its newest alone, and never more than the instance has members.)
    std::erase_if(run_totals_, [&](const w::RunTotalsOf& other) { return other.member == m.member; });
    if (run_totals_.size() < 4) run_totals_.push_back(std::move(m));
}

// Another engine takes this one's place in the same visit (a resync), before
// tick_ counts anew: what the own player showed went with the old one, and the
// new one has not heard of the others' yet.
void Session::gestures_new_engine() {
    if (own_gesture_ && !hub_ && inst_ != 0 && !resume_after_lost_) tell_gesture(GestureOp::stop, own_gesture_->id, tick_);
    own_gesture_.reset();
    for (auto& news : gesture_news_)
        if (news) news->due = true;
}

// The slot's player is gone, or another one takes it: what was told of the slot
// for a step before `before` was the last one's. (The next one's first message
// may be here already, long before the JOIN applies.)
void Session::drop_gestures(int slot, std::uint32_t before) {
    auto& news = gesture_news_[std::size_t(slot & 3)];
    if (news && news->message.tick < before) news.reset();
}

void Session::clear_gestures() {
    gesture_news_ = {};
    own_gesture_.reset();
    run_totals_.clear();
}

} // namespace dw4::game::online
