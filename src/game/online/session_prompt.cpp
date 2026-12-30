// Round I1b, the arrival prompt in the client session (docs/SEAMLESS.md 19.7).
//
// The gate form (19.7.4): while the engine names the departure the own
// player's next confirming press would start (Engine::pending_departure_
// choice: the lobby gate's destination select, the return mat), that press is
// kept out of the pad stream (the engine sees neutral pads), PLAN goes and
// OPTIONS is awaited. No candidate (or an automatic co-arrival only): the
// press goes out at once, one round trip after it was made. Candidates: the
// overlay opens over the frozen game, without a time limit. A on a row or on
// New instance: CHOICE goes, then the held press in the next pad, and the
// departure's BARRIER names the plan. B: a B press goes to the game (the
// original cancel closes the menu; the player stands at the gate). No
// OPTIONS within plan_wait: the press goes out anyway and the barrier
// is decided as a loading-screen arrival. The connection lost while it holds:
// the press is dropped, the menu closed by B, "Connection lost. Try the gate
// again in a moment.".
//
// The loading-screen form (19.7.5): BARRIER_WAIT *choice* with OPTIONS at a
// held barrier; the five-second rule does not fire meanwhile; A answers with
// CHOICE join / new, B with *Back to the lobby* (the relay's DISSOLVE
// redirect); a lost connection closes it (the relay forgot the hold).
//
// Round 026's JT4 (join design 1.3): A on an instance row opens its second
// step in the same window, *Go to <host>* (the travel, preselected when it
// can be chosen) and *Enter at <arrival place>* (the walk-in); A there sends
// CHOICE travel / join, B goes back to the list. The loading screen's boss
// question (BARRIER_WAIT boss lock) reads A (wait) and B (alone; a travel's B
// enters where the player walked in) through prompt_input too.
//
// The simulation sees an A press later, the same in every replay: the lobby
// is a solo hub instance that is never joined and sends no LOG.
#include "session.hpp"

#include <algorithm>
#include <cctype>
#include <cinttypes>

namespace dw4::game::online {
namespace w = wire;

const char* travel_word(w::TravelState state) noexcept {
    switch (state) {
    case w::TravelState::now: return "";
    case w::TravelState::boss_fight: return "boss fight: waits";
    case w::TravelState::reconnecting: return "reconnecting: waits";
    case w::TravelState::busy: return "busy: waits";
    case w::TravelState::other_quest: return "other quest";
    case w::TravelState::too_long: return "too far to catch up";
    case w::TravelState::hub: return "saving";
    case w::TravelState::ultimate_randomizer: return "server blocked this Randomizer run";
    case w::TravelState::ultimate_level: return "reach level 85 first";
    }
    return "not possible";
}

const char* travel_word(const w::OptionRow& row) noexcept {
    // (Decision of 0.2.6, 19.9.3: *Go to* ends at a dungeon's first floor. The relay's answer is the quest's, the reason is not.)
    if (row.travel == w::TravelState::other_quest && row.state != w::RowState::other_quest && later_floor(row.host_stage)) return "on a later floor";
    return travel_word(row.travel);
}

bool later_floor(std::string_view stage) noexcept {
    const auto lower = [&](std::size_t i) { return char(std::tolower(static_cast<unsigned char>(stage[i]))); };
    if (stage.size() < 7 || lower(0) != 'd' || lower(1) != 'n' || lower(2) != 'g') return false;
    const std::size_t at = lower(3) == 'q' ? 5 : 6;
    if (lower(at) != 'b' && lower(at) != 'f') return false;
    int floor = 0;
    for (std::size_t i = at + 1; i < stage.size() && std::isdigit(static_cast<unsigned char>(stage[i])); ++i) floor = floor * 10 + (stage[i] - '0');
    return floor > 1;
}

bool row_openable(const w::OptionRow& row) noexcept {
    if (row.state == w::RowState::ultimate_level || row.travel == w::TravelState::ultimate_level ||
        row.state == w::RowState::ultimate_randomizer || row.travel == w::TravelState::ultimate_randomizer) return false;
    return w::choosable(row.state) || (row.state != w::RowState::full && w::travel_choosable(row.travel));
}

namespace {

PadSample neutral(const PadSample& in) {
    PadSample n;
    n.connected = in.connected;
    return n;
}

const char* state_text(w::RowState s) {
    switch (s) {
    case w::RowState::joinable: return "joinable";
    case w::RowState::boss_fight: return "boss";
    case w::RowState::loading: return "loading";
    case w::RowState::host_away: return "host_away";
    case w::RowState::full: return "full";
    case w::RowState::arriving: return "arriving";
    case w::RowState::other_quest: return "other_quest";
    case w::RowState::story_not_here: return "story_not_here";
    case w::RowState::too_long: return "too_long";
    case w::RowState::ultimate_randomizer: return "ultimate_randomizer";
    case w::RowState::ultimate_level: return "ultimate_level";
    }
    return "?";
}

const char* visibility_word(w::Visibility v) {
    return v == w::Visibility::friends ? "friends" : v == w::Visibility::private_ ? "private" : "public";
}

w::PlanPurpose purpose_of(engine::DepartureChoice::Purpose p) {
    switch (p) {
    case engine::DepartureChoice::Purpose::gate: return w::PlanPurpose::gate;
    case engine::DepartureChoice::Purpose::return_mat: return w::PlanPurpose::return_mat;
    default: return w::PlanPurpose::other;
    }
}

} // namespace

void Session::sample_pass(const PadSample& local, double now) {
    if (!rollback_active() || !rollback_pass_ || rollback_sampled_) return;
    rollback_sampled_ = true;
    rollback_sample_step_ = steps_;
    now_ = now;
    last_own_ = quantize_pad(menu_yield(gate_filter(local, now), now));
    for (const auto& own : frontier_.sample(last_own_)) {
        if (!rollback_active()) break; // a send may lose the link
        send_pad(own.tick, own.pad);
    }
    flush_late_pads(); // the ring must contain the pads as sent before a guess
}

std::array<PadSample, 4> Session::before_step(const PadSample& local, double now) {
    if (rollback_active()) {
        sample_pass(local, now);
        return step_pads(local, now);
    }
    if (!lead_pads_.empty()) return step_pads(local, now);
    return step_pads(menu_yield(gate_filter(local, now), now), now);
}

PadSample Session::gate_filter(const PadSample& local, double now) {
    PadSample out = local;
    if (follow_prompt_ && follow_prompt_->arrival && gate_phase_ == GatePhase::open && !engine_.pending_departure_choice()) {
        withdraw_plan(prompt_plan_, "menu closed");
        close_prompt("menu closed");
        gate_phase_ = GatePhase::idle;
        last_departure_.reset();
    }
    if (follow_prompt_ || follow_release_) {
        // (Protocol 58: the follow popup's buttons never reach the lobby, nor the press that answered it. The D-pad is one
        // of them since 0.3.2: the popup's cursor, and in the lobby the fast travel's button and the weapon change.)
        constexpr auto kCursor = pad_button::up | pad_button::down | pad_button::left | pad_button::right;
        if (!follow_prompt_ && !(local.buttons & (pad_button::a | pad_button::b | pad_button::start | kCursor))) follow_release_ = false;
        else {
            engine_a_ = false;
            return neutral(local);
        }
    }
    const bool a_held = (local.buttons & pad_button::a) != 0;
    switch (gate_phase_) {
    case GatePhase::idle:
        if (a_held && !engine_a_ && hub_ && hello_done_ && transport_ && member_id_ != 0) {
            const auto target = engine_.pending_departure_choice();
            if (target && target->reader == slot_) {
                // (Remembered for *Back to the lobby*: the point next to the mat the departure started from, 19.7.5.)
                last_departure_ = *target;
                last_departure_at_ = now;
            }
            if (target && target->reader == slot_ && config_.gate_form) {
                // (The confirming press of a departure from home: held, PLAN, OPTIONS awaited.)
                gate_target_ = *target;
                gate_phase_ = GatePhase::waiting;
                gate_since_ = now;
                gate_plan_ = 0;
                departure_plan_ = 0;
                chosen_join_ = false;
                chosen_here_ = false;
                chosen_travel_ = false;
                chosen_host_.clear();
                trace("prompt hold stage=%s point=%d menu=%s cursor=%d", target->stage.c_str(), target->point, target->menu.c_str(), target->cursor);
                send_plan(now);
                out = neutral(local);
            }
        }
        break;
    case GatePhase::waiting:
        out = neutral(local);
        if (gate_plan_ == 0) send_plan(now); // (PLAN's throttle: a second confirm within the second waits for it)
        if (gate_plan_ != 0 && now - gate_since_ > config_.plan_wait) {
            // It never sticks: the press goes out, the barrier is decided as a loading-screen arrival.
            trace("prompt plan-timeout plan=%u", unsigned(gate_plan_));
            log("no answer to the gate's plan within %.1f s: the departure goes on", config_.plan_wait);
            withdraw_plan(gate_plan_, "timeout"); // (a late OPTIONS opens nothing; the relay closes the plan)
            departure_plan_ = 0;
            gate_phase_ = GatePhase::release;
        }
        break;
    case GatePhase::open: out = neutral(local); break;
    case GatePhase::release:
        out = neutral(local);
        out.buttons = pad_button::a; // (the held press, a rising edge after the neutral pads)
        gate_phase_ = GatePhase::idle;
        break;
    case GatePhase::cancel:
        out = neutral(local);
        out.buttons = pad_button::b; // (the gate's own cancel closes the destination menu)
        gate_phase_ = GatePhase::idle;
        last_departure_.reset(); // (no departure came of that press)
        break;
    }
    if ((gate_phase_ == GatePhase::waiting || gate_phase_ == GatePhase::open) && !engine_.pending_departure_choice()) {
        // (The menu went otherwise: nothing to depart from any more. The relay closes the plan: no refreshes for an overlay
        // that is gone, round I1b's review.)
        trace("prompt hold dropped (the menu closed)");
        if (gate_phase_ == GatePhase::open) withdraw_plan(prompt_plan_, "menu closed");
        else if (gate_plan_ != 0) withdraw_plan(gate_plan_, "menu closed");
        if (prompt_ && prompt_->form == PromptForm::gate) close_prompt("menu closed");
        gate_phase_ = GatePhase::idle;
        last_departure_.reset();
    }
    engine_a_ = (out.buttons & pad_button::a) != 0;
    return out;
}

void Session::send_plan(double now) {
    if (now - plan_sent_at_ < 1.0 || !transport_) return;
    plan_sent_at_ = now;
    gate_since_ = now; // (the wait counts from the PLAN, not from a press the throttle held back)
    gate_plan_ = next_plan_;
    next_plan_ = std::uint16_t(next_plan_ >= 0xFFFE ? 1 : next_plan_ + 1);
    w::Plan plan;
    plan.plan = gate_plan_;
    plan.purpose = purpose_of(gate_target_.purpose);
    plan.stage = gate_target_.stage;
    plan.point = std::uint8_t(std::clamp(gate_target_.point, 0, 255));
    plan.context = engine_.session_context_hash();
    plan.group = 1;
    send(w::Type::plan, w::encode(plan));
    trace("prompt plan=%u stage=%s point=%u", unsigned(plan.plan), plan.stage.c_str(), unsigned(plan.point));
}

void Session::withdraw_plan(std::uint16_t plan, const char* why) {
    // CHOICE back for a plan whose press went otherwise (the relay forgets it, as after the gate form's B).
    if (plan == 0 || !transport_) return;
    w::PromptChoice c;
    c.plan = plan;
    c.choice = w::ChoiceKind::back;
    send(w::Type::choice, w::encode(c));
    trace("prompt plan withdrawn plan=%u (%s)", unsigned(plan), why);
}

void Session::on_options(const w::Options& o, double now) {
    if (o.plan != 0) {
        if (gate_phase_ == GatePhase::open && o.plan == prompt_plan_ && prompt_ && prompt_->form == PromptForm::gate) {
            open_prompt(PromptForm::gate, o, now); // (a refresh: the cursor stays on its instance)
            return;
        }
        if (gate_phase_ != GatePhase::waiting || o.plan != gate_plan_) return;
        if ((o.flags & (w::Options::starting | w::Options::nothing)) != 0 || o.rows.empty()) {
            // Nothing to choose, or an automatic co-arrival: the press goes out now.
            trace("prompt none plan=%u flags=%u", unsigned(o.plan), unsigned(o.flags));
            departure_plan_ = o.plan;
            gate_phase_ = GatePhase::release;
            return;
        }
        prompt_plan_ = o.plan;
        gate_phase_ = GatePhase::open;
        open_prompt(PromptForm::gate, o, now);
        return;
    }
    // A held barrier's (the loading-screen form).
    if (mode_ != Mode::parked || o.inst != inst_ || o.visit != visit_) return;
    prompt_hold_ = true;
    if ((o.flags & w::Options::nothing) != 0 || o.rows.empty()) {
        close_prompt("no more destinations");
        // (An undecodable OPTIONS: nothing to choose, so a new instance with the default visibility.)
        w::PromptChoice c;
        c.inst = inst_;
        c.visit = visit_;
        c.choice = w::ChoiceKind::new_instance;
        c.visibility = o.visibility;
        send(w::Type::choice, w::encode(c));
        return;
    }
    open_prompt(PromptForm::loading, o, now);
}

void Session::open_prompt(PromptForm form, const w::Options& o, double now) {
    const bool refresh = prompt_ && prompt_->form == form;
    // A refresh keeps the cursor the player moved on the same instance (or on New instance). An unmoved cursor takes the
    // refresh's preselection: the relay's decision 40 decides it again, so a row that lost its players at the arrival stage
    // (or its party / friend claim) is never kept under a quick A (round I1b's second review).
    std::optional<std::uint32_t> kept;
    bool kept_new = false;
    bool moved = false;
    w::Visibility visibility = o.visibility;
    bool details = false;
    double opened_at = now;
    std::optional<std::uint32_t> step_wid; // JT4: the second step's row (kept through a refresh while it can be opened)
    std::size_t step_cursor = 0;
    bool step_moved = false;
    if (refresh) {
        moved = prompt_->moved;
        if (moved) {
            if (prompt_->new_instance()) kept_new = true;
            else kept = prompt_->rows[prompt_->cursor].wid;
        }
        visibility = prompt_->visibility;
        details = prompt_->details;
        opened_at = prompt_->opened_at;
        if (prompt_->in_step()) {
            step_wid = prompt_->rows[std::size_t(prompt_->step)].wid;
            step_cursor = prompt_->step_cursor;
            step_moved = prompt_->step_moved;
        }
    }
    PromptView v;
    v.form = form;
    v.stage = o.stage;
    v.rows = o.rows;
    v.visibility = visibility;
    v.details = details;
    v.opened_at = opened_at;
    v.rtt_ms = o.rtt ? int(o.rtt) : -1;
    v.moved = moved;
    if (o.notice != 0 && !o.notice_name.empty()) {
        v.notice = o.notice == 1 ? o.notice_name + "'s instance is full now."
                   : o.notice == 4 ? "Check the Randomizer rules before joining " + o.notice_name + "."
                   : o.notice == 2 ? "Couldn't join " + o.notice_name + ": the instance has ended."
                                   : "Couldn't join " + o.notice_name + ": it is not open to you any more.";
        v.notice_host = o.notice_name;
    } else if (refresh && !prompt_->notice.empty()) {
        // (A refresh carries no line: the old one stays while no row of the instance it names can be chosen; once one can, it is
        // out of date and goes.)
        const auto& host = prompt_->notice_host;
        const bool choosable_again = std::any_of(v.rows.begin(), v.rows.end(), [&](const w::OptionRow& r) {
            return r.host_name == host && w::choosable(r.state);
        });
        if (!choosable_again) {
            v.notice = prompt_->notice;
            v.notice_host = host;
        }
    }
    v.cursor = o.preselected < v.rows.size() ? o.preselected : v.rows.size();
    if (kept_new) v.cursor = v.rows.size();
    else if (kept)
        for (std::size_t i = 0; i < v.rows.size(); ++i)
            if (v.rows[i].wid == *kept) v.cursor = i;
    if (step_wid)
        for (std::size_t i = 0; i < v.rows.size(); ++i)
            if (v.rows[i].wid == *step_wid && row_openable(v.rows[i])) {
                // (The step stays on its row, the list's cursor with it; a row that went or can no longer be opened: the list.)
                v.cursor = i;
                v.step = int(i);
                v.step_cursor = step_cursor;
                v.step_moved = step_moved;
                fill_step(v);
            }
    if (refresh && step_wid && !v.in_step()) trace("prompt step closed by the refresh wid=%u", *step_wid);
    if (follow_prompt_ && follow_prompt_->arrival) {
        const auto& q = *follow_prompt_;
        if (v.new_instance() || !row_openable(v.rows[v.cursor]) || !(v.rows[v.cursor].settings & w::OptionRow::ask_rules) ||
            v.rows[v.cursor].wid != q.wid || v.rows[v.cursor].host != q.host ||
            v.rows[v.cursor].rules != q.rules || v.rows[v.cursor].options != q.options ||
            (q.travel ? !w::travel_choosable(v.rows[v.cursor].travel) : !w::choosable(v.rows[v.cursor].state)))
            follow_hide(now);
    }
    prompt_ = std::move(v);
    trace("prompt %s form=%s stage=%s rows=%zu cursor=%s preselected=%s rows=[%s]", refresh ? "refresh" : "open",
          form == PromptForm::gate ? "gate" : "loading", prompt_->stage.c_str(), prompt_->rows.size(),
          prompt_->new_instance() ? "new" : std::to_string(prompt_->cursor).c_str(),
          o.preselected < o.rows.size() ? std::to_string(o.rows[o.preselected].wid).c_str() : "new", prompt_rows_text().c_str());
    if (!refresh) {
        log("arrival prompt (%s form) for %s: %zu instance(s)", form == PromptForm::gate ? "gate" : "loading-screen", prompt_->stage.c_str(),
            prompt_->rows.size());
        auto_now_ = config_.auto_choice;
        if (!config_.auto_sequence.empty()) {
            auto_now_ = config_.auto_sequence.front();
            if (config_.auto_sequence.size() > 1) config_.auto_sequence.erase(config_.auto_sequence.begin());
        }
        if (auto_now_ != AutoChoice::none) auto_answer_at_ = now + config_.auto_choice_delay;
    }
}

std::string Session::prompt_rows_text() const {
    std::string text;
    if (!prompt_) return text;
    for (const auto& r : prompt_->rows) {
        if (!text.empty()) text += ",";
        text += std::to_string(r.wid) + ":" + r.host_name + ":" + state_text(r.state) + ":" + std::to_string(r.here) + ":" + r.host_stage;
    }
    return text;
}

void Session::fill_step(PromptView& v) const {
    if (!v.in_step()) return;
    const auto& r = v.rows[std::size_t(v.step)];
    v.step_header = r.host_name + "'s instance";
    if (!r.host_stage.empty()) v.step_header += " - " + r.host_name + " is in " + floor_title(r.host_stage);
    const std::string word = travel_word(r);
    v.go_to = "Go to " + r.host_name + (word.empty() ? std::string() : " (" + word + ")");
    v.go_to_choosable = w::travel_choosable(r.travel);
    v.enter_at = w::choosable(r.state) ? "Enter at " + floor_title(v.stage) : std::string();
    // (*Go to* preselected when it can be chosen; a moved cursor stays while its line can be chosen.)
    const auto can = [&](std::size_t line) { return line == 0 ? v.go_to_choosable : !v.enter_at.empty(); };
    if (!v.step_moved || !can(v.step_cursor)) v.step_cursor = v.go_to_choosable || v.enter_at.empty() ? 0 : 1;
}

void Session::prompt_input(std::uint32_t buttons, double now) {
    if (follow_prompt_) {
        follow_input(buttons, now);
        return;
    }
    const std::uint32_t pressed = buttons & ~prompt_buttons_;
    prompt_buttons_ = buttons;
    if (pressed == 0) return;
    if (!prompt_) {
        // (JT4: the loading screen's boss question, a press and not a hold: the A that answered the prompt never answers it.)
        if (boss_choice_) boss_press((pressed & pad_button::a) != 0, (pressed & pad_button::b) != 0);
        return;
    }
    auto& v = *prompt_;
    if (v.in_step()) {
        // The second step (JT4): up / down between its choosable lines, A chooses, B back to the list (the cursor on the row).
        const auto can = [&](std::size_t line) { return line == 0 ? v.go_to_choosable : !v.enter_at.empty(); };
        if (pressed & (pad_button::up | pad_button::down)) {
            if (can(1 - v.step_cursor)) {
                v.step_cursor = 1 - v.step_cursor;
                v.step_moved = true;
            }
        } else if (pressed & pad_button::a) {
            if (can(v.step_cursor)) answer_prompt(false, now, v.step_cursor == 0);
        } else if (pressed & pad_button::b) {
            trace("prompt step back wid=%u", v.rows[std::size_t(v.step)].wid);
            v.step = -1;
            v.step_moved = false;
        }
        return;
    }
    if (pressed & pad_button::up) {
        if (v.cursor > 0) {
            --v.cursor;
            v.moved = true;
        }
    } else if (pressed & pad_button::down) {
        if (v.cursor < v.rows.size()) {
            ++v.cursor;
            v.moved = true;
        }
    } else if ((pressed & (pad_button::left | pad_button::right)) && v.new_instance()) {
        const int step = (pressed & pad_button::right) ? 1 : 2;
        v.visibility = w::Visibility((int(v.visibility) + step) % 3);
        v.moved = true; // (the player set up New instance: a refresh keeps him there)
    } else if (pressed & pad_button::x) {
        v.details = !v.details;
    } else if (pressed & pad_button::a) {
        if (v.new_instance()) {
            answer_prompt(false, now);
            return;
        }
        if (!row_openable(v.rows[v.cursor])) return; // (a greyed row)
        // JT4: the row's second step.
        v.step = int(v.cursor);
        v.step_moved = false;
        v.details = false;
        fill_step(v);
        trace("prompt step wid=%u travel=%u enter_at=%d cursor=%zu", v.rows[v.cursor].wid, unsigned(v.rows[v.cursor].travel),
              int(!v.enter_at.empty()), v.step_cursor);
    } else if (pressed & pad_button::b) {
        answer_prompt(true, now);
    }
}

void Session::answer_prompt(bool back, double now, bool travel, bool accepted) {
    if (!prompt_) return;
    const auto v = *prompt_;
    w::PromptChoice c;
    if (v.form == PromptForm::gate) c.plan = prompt_plan_;
    else {
        c.inst = inst_;
        c.visit = visit_;
    }
    if (back) {
        c.choice = w::ChoiceKind::back;
        // The loading-screen form's *Back to the lobby*: next to the mat this departure started from when the census named it
        // (the press within the last minute, to this stage), else the relay's default (stagML11 point 3).
        if (v.form == PromptForm::loading && last_departure_ && last_departure_->back_point >= 0 && now - last_departure_at_ < 60.0 &&
            std::equal(last_departure_->stage.begin(), last_departure_->stage.end(), v.stage.begin(), v.stage.end(),
                       [](char x, char y) { return std::tolower((unsigned char)x) == std::tolower((unsigned char)y); }))
            c.back_point = std::uint8_t(last_departure_->back_point);
    } else if (v.new_instance()) {
        c.choice = w::ChoiceKind::new_instance;
        c.visibility = v.visibility;
    } else {
        c.choice = travel ? w::ChoiceKind::travel : w::ChoiceKind::join;
        const auto& row = v.rows[v.cursor];
        c.wid = row.wid;
        if ((row.settings & w::OptionRow::ask_rules) && !accepted) {
            follow_prompt_ = FollowPrompt{row.wid, row.host_name, row.host_stage, 1, now, 0, 0, false,
                                          row.rules, row.options, row.wid, row.host, 0, true, travel};
            return;
        }
        if (accepted) c.flags |= w::PromptChoice::rules_accepted;
    }
    send(w::Type::choice, w::encode(c));
    trace("prompt answer choice=%s wid=%u visibility=%s form=%s back_point=%d",
          back                                     ? "back"
          : c.choice == w::ChoiceKind::travel      ? "travel"
          : c.choice == w::ChoiceKind::join        ? "join"
                                                   : "new",
          c.wid, visibility_word(c.visibility), v.form == PromptForm::gate ? "gate" : "loading", c.back_point == 0xFF ? -1 : int(c.back_point));
    chosen_join_ = !back && (c.choice == w::ChoiceKind::join || c.choice == w::ChoiceKind::travel);
    // (An *Arriving now* row, decision 46: its players are on their way to the stage and the arrival joins them there. A
    // travel joins the host where he is.)
    chosen_here_ = chosen_join_ && (c.choice == w::ChoiceKind::travel || v.rows[v.cursor].here > 0 || v.rows[v.cursor].state == w::RowState::arriving);
    chosen_host_ = chosen_join_ ? v.rows[v.cursor].host_name : std::string();
    chosen_travel_ = c.choice == w::ChoiceKind::travel && !back;
    if (v.form == PromptForm::gate) {
        // A: CHOICE first, then the held press in the next pad (the BARRIER names the plan); B: a B press to the game.
        departure_plan_ = back ? 0 : prompt_plan_;
        gate_phase_ = back ? GatePhase::cancel : GatePhase::release;
        close_prompt(back ? "back" : "answered");
        return;
    }
    // The loading-screen form: the relay answers with BARRIER_OK, a join's hold or a refreshed prompt.
    // (19.5.3: "Joining <host>..." only for a row with players at that stage; elsewhere he starts the stage as a guest.)
    if (chosen_here_) loading_ = "Joining " + chosen_host_ + "...";
    close_prompt(back ? "back" : "answered");
}

void Session::close_prompt(const char* why) {
    if (!prompt_) return;
    if (follow_prompt_ && follow_prompt_->arrival) follow_hide(now_);
    trace("prompt closed (%s)", why);
    prompt_.reset();
    auto_answer_at_ = -1;
}

void Session::auto_answer(double now) {
    auto_answer_at_ = -1;
    if (!prompt_) return;
    auto& v = *prompt_;
    switch (auto_now_) {
    case AutoChoice::none: return;
    case AutoChoice::back: answer_prompt(true, now); return;
    case AutoChoice::new_instance: v.cursor = v.rows.size(); break;
    case AutoChoice::enter:
        // (TR3: a player who could go to the host and enters where the arrival walked in: A on the row, Down to *Enter at*, A;
        // the presses go through prompt_input, the second step's own path.)
        for (std::size_t i = 0; i < v.rows.size(); ++i)
            if (w::travel_choosable(v.rows[i].travel) && w::choosable(v.rows[i].state)) {
                v.cursor = i;
                v.moved = true;
                for (const std::uint32_t keys : {0u, pad_button::a, 0u, pad_button::down, 0u, pad_button::a, 0u}) {
                    if (!prompt_) return;
                    prompt_input(keys, now);
                }
                return;
            }
        [[fallthrough]];
    case AutoChoice::travel:
        for (std::size_t i = 0; i < v.rows.size(); ++i)
            if (w::travel_choosable(v.rows[i].travel)) {
                v.cursor = i;
                answer_prompt(false, now, true);
                return;
            }
        [[fallthrough]]; // (no row to travel to: as first)
    case AutoChoice::first: {
        // The first choosable row by 19.7.3's order, wherever the cursor is (New instance when none).
        v.cursor = v.rows.size();
        for (std::size_t i = 0; i < v.rows.size(); ++i)
            if (w::choosable(v.rows[i].state)) {
                v.cursor = i;
                break;
            }
        break;
    }
    case AutoChoice::cursor: break; // (the preselection: A at once)
    }
    answer_prompt(false, now);
}

void Session::prompt_lost(double now) {
    (void)now;
    if (gate_phase_ == GatePhase::waiting || gate_phase_ == GatePhase::open) {
        // The held press is dropped and the menu closed (the player stands at the gate as after B).
        close_prompt("connection lost");
        gate_phase_ = GatePhase::cancel;
        departure_plan_ = 0;
        notice("Connection lost. Try the gate again in a moment.");
    } else if (prompt_) {
        close_prompt("connection lost");
    }
    prompt_hold_ = false;
}

} // namespace dw4::game::online
