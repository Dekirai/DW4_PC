// Protocol 62 (docs/SEAMLESS.md 6.3 "Round 040", 12.2): the stage group's
// gestures, and the members' rows of a dungeon's result. The session carries them between the game (gesture_link.hpp) and
// the relay and remembers what a new engine or a new connection has to be told
// again. It looks at no figure and touches no engine: nothing here is
// simulation, nothing of it is in a pad, a snapshot or a fingerprint.
#include "session.hpp"
#include "vr_wire.hpp"

namespace dw4::game::online {
namespace w = wire;

bool Session::social_ready() const {
    return config_.protocol >= 68 && connected() && !resume_after_lost_ && !departing_ && gestures_shared();
}

void Session::send_social(w::SocialKind kind, std::span<const std::uint8_t> body) {
    if (!social_ready() || !w::social_valid(kind, body)) return;
    w::Writer msg;
    msg.u32(inst_);
    msg.u32(visit_);
    msg.u8(std::uint8_t(kind));
    msg.raw(body);
    send(w::Type::social, msg.out);
}

void Session::on_social(std::span<const std::uint8_t> bytes, double now) {
    if (!social_ready() || bytes.size() < 13) return;
    w::Reader r{bytes};
    const auto member = r.u32();
    if (member == member_id_ || r.u32() != inst_ || r.u32() != visit_) return;
    const auto kind = w::SocialKind(r.u8());
    if (!w::social_valid(kind, bytes.subspan(r.at)) || (kind >= w::SocialKind::Listen && kind <= w::SocialKind::Off)) return;
    for (int s = 0; s < 4; ++s) {
        if (slot_member(s) != member || !(present_ & (1u << s))) continue;
        if (social_.size() == 24) social_.erase(social_.begin());
        social_.push_back({member, inst_, visit_, kind, r.rest(), now});
        break;
    }
}

bool Session::gestures_shared() const { return mode_ == Mode::sealed && !hub_ && inst_ != 0 && (present_ & ~(1u << slot_)) != 0; }

void Session::send_vr_pose(const VrPose& tracking) {
    if (config_.protocol < 68 || !connected() || !inst_ || resume_after_lost_ ||
        (mode_ != Mode::solo && mode_ != Mode::sealed)) return;
    if (tracking.mask && (departing_ || (hub_ && (!presence_sent_ || presence_sent_->stage.empty())))) return;
    send(w::Type::vr_pose, w::encode_vr({0, inst_, visit_, tracking}, false));
}

void Session::on_vr_pose(std::span<const std::uint8_t> bytes, double now) {
    const auto m = w::decode_vr(bytes, true);
    if (!m || m->member == member_id_ || !inst_) return;
    if (hub_) {
        // Hub figures have their own instance. A pose alone may never
        // create a figure, make an invisible member visible or move one.
        const auto it = remote_.find(m->member);
        if (it == remote_.end()) return;
        const auto& p = it->second.presence;
        if (!p.version || p.inst != m->inst || p.stage.empty() || !p.hp) return;
    } else {
        if (m->inst != inst_ || m->visit != visit_) return;
        bool here = false;
        for (int s = 0; s < 4; ++s) if (slot_member(s) == m->member) here = true;
        if (!here) return;
    }
    if (!m->tracking.mask) {
        vr_members_.erase(m->member);
        return;
    }
    if (vr_members_.size() >= 128 && !vr_members_.contains(m->member)) {
        std::erase_if(vr_members_, [now](const auto& pair) { return !pair.second.track.sample(now); });
        if (vr_members_.size() >= 128) return;
    }
    auto& remote = vr_members_[m->member];
    if (remote.inst != m->inst || remote.visit != m->visit) remote = {m->inst, m->visit, {}};
    remote.track.push(m->tracking, now);
}

std::optional<VrPose> Session::vr_pose(std::uint32_t member, double now) const {
    const auto it = vr_members_.find(member);
    if (it == vr_members_.end() || !connected() || departing_) return {};
    const auto& sample = it->second;
    if (!hub_ && (sample.inst != inst_ || sample.visit != visit_)) return {};
    return sample.track.sample(now, hub_ ? PresenceTracks::kDelay2 : .065);
}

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
    remote_styles_.clear();
    gesture_news_ = {};
    own_gesture_.reset();
    run_totals_.clear();
}

} // namespace dw4::game::online
