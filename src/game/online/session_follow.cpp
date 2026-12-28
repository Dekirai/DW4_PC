// Protocol 58 (docs/SEAMLESS.md 6.3 "Round 026"): party follow, and a lone
// member's START window that makes way for a member that joins.
//
// Nothing here reaches the engine but the own pad (the window is backed out of
// with ordinary presses, recorded like any other press; neutral pads while the
// popup shows) and the home departure of the own, never joined lobby engine.
#include "session.hpp"

#include <algorithm>

namespace dw4::game::online {
namespace w = wire;

namespace {
constexpr double kFollowGuard = 0.5;     // the popup's presses and clicks count from here
constexpr double kFollowSeconds = 20.0;  // an offer without its seconds
} // namespace

bool Session::hub_free() const {
    if (!is_hub_stage(engine_.stage()) || is_ui_stage(engine_.stage()) || !engine_.membership_safe() ||
        engine_.present_mask() != (1u << slot_) || !(engine_.alive_mask() & (1u << slot_)))
        return false;
    const auto p = engine_.presence(slot_);
    return p.in_stage && !p.defeated && !p.busy && !p.figure_hidden;
}

void Session::follow_clear() {
    answered_rules_ = 0;
    if (follow_prompt_) follow_release_ = true;
    follow_offer_.reset();
    follow_prompt_.reset();
    follow_request_.reset();
    follow_quiet_ = false;
}

// The popup goes without an answer; the offer keeps the seconds it has left.
void Session::follow_hide(double now) {
    if (!follow_prompt_) return;
    if (follow_offer_) follow_offer_->left = std::max(0.0, follow_prompt_->until - now);
    follow_prompt_.reset();
    follow_release_ = true;
}

void Session::on_follow(const w::Follow& m, double now) {
    if (m.member != 0 && !m.name.empty()) names_[m.member] = m.name;
    switch (m.op) {
    case w::FollowOp::ask: {
        if (m.visit == answered_rules_) break;
        if (follow_prompt_ && (follow_prompt_->arrival || (follow_prompt_->rules && follow_prompt_->id == m.visit))) break;
        if (m.id && (!follow_request_ || follow_request_->id != m.id)) break;
        follow_offer_.reset();
        follow_prompt_ = FollowPrompt{m.visit, m.name, m.stage, 1, now, now + 120.0, 120.0, false,
                                      m.rules, m.options, m.inst, m.member, m.id, false, false};
        break;
    }
    case w::FollowOp::offer: {
        if (follow_prompt_ && follow_prompt_->rules) break;
        if (m.id == 0) break;
        trace("follow offer id=%u member=%u stage=%s seconds=%u", m.id, m.member, m.stage.c_str(), unsigned(m.seconds));
        if (follow_offer_ && follow_offer_->id == m.id) break; // (the same one again: its clock runs here)
        if (follow_prompt_) follow_release_ = true;
        follow_prompt_.reset();
        const double seconds = m.seconds ? double(m.seconds) : kFollowSeconds;
        follow_offer_ = FollowOffer{m.id, m.member, m.name.empty() ? member_name(m.member) : m.name, m.stage, seconds, seconds};
        tick_follow(now);
        break;
    }
    case w::FollowOp::offer_closed:
        if (!follow_offer_ || follow_offer_->id != m.id) break;
        trace("follow offer closed id=%u reason=%u", m.id, unsigned(m.reason));
        if (follow_prompt_) follow_release_ = true;
        follow_offer_.reset();
        follow_prompt_.reset();
        break;
    case w::FollowOp::status: {
        if (m.id == 0) break;
        const auto state = w::FollowState(m.state);
        if (!follow_request_ || follow_request_->id != m.id || follow_request_->state != state)
            trace("follow status id=%u member=%u state=%u stage=%s", m.id, m.member, unsigned(m.state), m.stage.c_str());
        if (!follow_request_ || follow_request_->id != m.id) follow_quiet_ = false;
        follow_request_ = FollowRequest{m.id, m.member, m.name.empty() ? member_name(m.member) : m.name, m.stage, state, int(m.seconds)};
        break;
    }
    case w::FollowOp::end: {
        if (follow_prompt_ && follow_prompt_->rules && !follow_prompt_->arrival && follow_prompt_->request == m.id)
            follow_hide(now);
        if (m.id != 0 && follow_request_ && follow_request_->id != m.id) break; // (an older request's)
        const bool own = m.id != 0 && follow_request_;
        const std::string name = !m.name.empty() ? m.name : own ? follow_request_->name : m.member ? member_name(m.member) : std::string("That player");
        trace("follow end id=%u member=%u reason=%u", m.id, m.member, unsigned(m.reason));
        log("follow: request %u ended (reason %u)", m.id, unsigned(m.reason));
        if (own) {
            // (The relay's END comes before the answer that ends the join on its way.)
            if (m.reason != w::FollowReason::arrived && !follow_request_->cancellable()) follow_quiet_ = true;
            follow_request_.reset();
        }
        if (const auto text = follow_end_text(m.reason, name, m.id == 0); !text.empty()) {
            notice(text);
            chat_system(text, now);
        }
        break;
    }
    case w::FollowOp::depart: {
        // Leave this lobby now, as the admin /tp does: the home departure of
        // the own hub engine; the relay answers its barrier with the JOIN.
        const bool here = follow_request_ && follow_request_->id == m.id && m.inst == inst_ && m.visit == visit_ && mode_ == Mode::solo && hub_ &&
                          gate_phase_ == GatePhase::idle && !prompt_ && !engine_.pending_stage() && hub_free();
        const bool gone = here && engine_.depart_home();
        trace("follow depart id=%u inst=%u visit=%u %s", m.id, m.inst, m.visit, gone ? "departs" : "moved");
        if (gone) follow_hide(now);
        else if (m.id != 0) party_send({w::PartyOpKind::follow_moved, m.id, {}});
        break;
    }
    case w::FollowOp::knock:
        // (Somebody waits for this member's START window, 5.2; told again every 2 s while it lasts.)
        if (m.inst != inst_ || m.visit != visit_) break;
        if (now - knock_at_ >= kKnockAge) trace("knock inst=%u visit=%u member=%u waiting=%u", m.inst, m.visit, m.member, unsigned(m.state));
        knock_inst_ = m.inst;
        knock_visit_ = m.visit;
        knock_name_ = m.name;
        knock_at_ = now;
        break;
    default: break; // (an op of a later relay)
    }
}

void Session::tick_follow(double now) {
    if (follow_prompt_ && follow_prompt_->rules) {
        if (!follow_prompt_->arrival && now >= follow_prompt_->until) answer_rules(false, now);
        return;
    }
    if (!follow_offer_) return;
    if (!follow_popup_ && connected()) {
        follow_answer(false);
        return;
    }
    const bool can_show = connected() && mode_ == Mode::solo && hub_ && !follow_request_ && !follow_blocked_ && gate_phase_ == GatePhase::idle &&
                          !prompt_ && !boss_choice_ && !engine_.pending_stage() && hub_free();
    if (!can_show) {
        follow_hide(now);
    } else if (!follow_prompt_) {
        const auto& o = *follow_offer_;
        follow_prompt_ = FollowPrompt{o.id, o.name, o.stage, 0, now, now + o.left, o.seconds, false};
        trace("follow popup id=%u left=%.1f", o.id, o.left);
    } else if (now >= follow_prompt_->until) {
        follow_answer(false);
    }
}

void Session::follow_input(std::uint32_t buttons, double now) {
    const std::uint32_t pressed = buttons & ~prompt_buttons_;
    prompt_buttons_ = buttons;
    auto& v = *follow_prompt_;
    if (now - v.shown_at < kFollowGuard) return;
    if (!v.released) {
        // (A held button never answers: first a pass with A and B both up.)
        if (!(buttons & (pad_button::a | pad_button::b))) v.released = true;
        return;
    }
    if (v.rules) {
        if (pressed & pad_button::b) answer_rules(false, now);
        else if (pressed & pad_button::a) answer_rules(v.cursor == 0, now);
        else if (pressed & (pad_button::up | pad_button::left)) v.cursor = 1;
        else if (pressed & (pad_button::down | pad_button::right)) v.cursor = 0;
        return;
    }
    if (pressed & pad_button::a) follow_answer(v.cursor == 0);
    else if (pressed & pad_button::b) follow_answer(false);
    else if (pressed & (pad_button::up | pad_button::left)) v.cursor = 0;
    else if (pressed & (pad_button::down | pad_button::right)) v.cursor = 1;
}

bool Session::follow_click(bool follow, double now) {
    if (!follow_prompt_ || now - follow_prompt_->shown_at < kFollowGuard) return false;
    return follow_prompt_->rules ? answer_rules(follow, now) : follow_answer(follow);
}

bool Session::answer_rules(bool join, double now) {
    if (!follow_prompt_ || !follow_prompt_->rules || now - follow_prompt_->shown_at < kFollowGuard) return false;
    const auto q = *follow_prompt_;
    follow_hide(now);
    if (!q.arrival) {
        if (!party_send({join ? w::PartyOpKind::rules_yes : w::PartyOpKind::rules_no, q.id, {}})) return false;
        answered_rules_ = q.id;
        return true;
    }
    if (!join) return true;
    if (!prompt_ || prompt_->new_instance()) return false;
    const auto& row = prompt_->rows[prompt_->cursor];
    if (!row_openable(row) || !(row.settings & w::OptionRow::ask_rules) ||
        row.wid != q.wid || row.host != q.host || row.rules != q.rules || row.options != q.options ||
        (q.travel ? !w::travel_choosable(row.travel) : !w::choosable(row.state))) return false;
    answer_prompt(false, now, q.travel, true);
    return true;
}

bool Session::follow_answer(bool follow) {
    if (!follow_offer_) return false;
    const auto offer = *follow_offer_;
    if (!party_send({follow ? w::PartyOpKind::follow_yes : w::PartyOpKind::follow_no, offer.id, {}})) return false;
    log("follow offer %u: %s", offer.id, follow ? "follow" : "stay");
    if (follow_prompt_) follow_release_ = true;
    follow_offer_.reset();
    follow_prompt_.reset();
    if (!follow) {
        const std::string place = config_.area_name ? config_.area_name(offer.stage) : stage_title(offer.stage);
        chat_system(offer.name + " left for " + place + ". Join any time on the Party page or with /follow.", now_);
    }
    return true;
}

bool Session::follow_join(std::uint32_t member) {
    if (member == 0 || member == kNoMember || member == member_id_ || !in_party() || !party_join_grey(member).empty()) return false;
    return party_send({w::PartyOpKind::follow_join, member, {}});
}

bool Session::follow_join_leader() {
    if (!in_party()) return false;
    return party_send({w::PartyOpKind::follow_join, 0, {}});
}

bool Session::follow_cancel() {
    if (!follow_request_ || !follow_request_->cancellable()) return false;
    return party_send({w::PartyOpKind::follow_cancel, 0, {}});
}

std::string Session::follow_line() const {
    if (!follow_request_ || !connected()) return {};
    const auto& r = *follow_request_;
    const std::string head = "Following " + r.name + ". ";
    switch (r.state) {
    case w::FollowState::rules: return head + "Check the Randomizer rules.";
    case w::FollowState::boss: return head + "Waiting for the end of the boss fight...";
    case w::FollowState::menu: return head + "Waiting for " + r.name + "'s START menu...";
    case w::FollowState::leaving:
    case w::FollowState::joining: return "On the way to " + r.name + "...";
    case w::FollowState::no_slot: return head + "Waiting for a free place...";
    case w::FollowState::nobody_alive: return head + "Everyone there is defeated...";
    default: return head + "Waiting until the way is free...";
    }
}

std::string Session::follow_end_text(w::FollowReason reason, const std::string& name, bool refused) {
    using R = w::FollowReason;
    switch (reason) {
    case R::none:
    case R::arrived:
    case R::cancelled: return {};
    case R::not_in_party: return refused ? "That player is not in your party." : "You're no longer in a party with " + name + ".";
    case R::not_out: return name + " is not out in a field or dungeon.";
    case R::offline: return name + " is offline.";
    case R::full: return name + "'s instance is full.";
    case R::removed: return "You were removed from that instance. Try again later.";
    case R::other_data: return "Your game data differs from " + name + "'s.";
    case R::already_there: return "You're already in " + name + "'s instance.";
    case R::others_with_you: return "Others play in your instance. Go back to the lobby first.";
    case R::guest_elsewhere: return "Leave this instance first.";
    case R::busy: return "You can't travel right now.";
    case R::timed_out: return name + " could not take you in time. Try Join again.";
    case R::too_long: return name + " has been on this floor too long. Join after the next stage change.";
    case R::failed: return "Joining " + name + " failed.";
    case R::moved_on: return name + " moved on. Try Join again.";
    case R::stayed: return "You stayed in your game.";
    case R::yourself: return "You can't follow yourself.";
    default: return "You can't join " + name + " right now."; // (8, and a later relay's)
    }
}

std::string Session::party_join_grey(std::uint32_t member) const {
    if (!connected()) return "Wait for the connection.";
    const auto it = std::find_if(party_.rows.begin(), party_.rows.end(), [&](const w::PartyRow& r) { return r.member == member; });
    if (it == party_.rows.end()) return follow_end_text(w::FollowReason::not_in_party, {}, true);
    if (wid_ != 0) {
        if (it->wid == wid_) return follow_end_text(w::FollowReason::already_there, it->name, false);
        if (!is_host()) return follow_end_text(w::FollowReason::guest_elsewhere, {}, false);
        if (instance_players() > 1) return follow_end_text(w::FollowReason::others_with_you, {}, false);
    }
    if (follow_request_ && follow_request_->member != member) return "You're already following someone.";
    return {};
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
        if (yield_steps_ % 30 < 3) out.buttons = pad_button::b;
        // A 144 Hz picture without a free input tick must not speed up
        // the automatic answers or create a press on a stopped clock.
        if (!rollback_active() || frontier_.pad_due()) ++yield_steps_;
        if (start_held) yield_start_up_ = false;
    } else if (start_held) {
        out.buttons &= ~pad_button::start;
        yield_start_up_ = false;
    }
    return out;
}

} // namespace dw4::game::online
