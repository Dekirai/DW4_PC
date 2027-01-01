#include "frontier.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace dw4::game::online {

namespace {
// The playout buffer: so many ticks wait on the average as a pass begins, before it runs any. PaceController keeps one and a
// half. With less the pads go out earlier: none comes later to the relay than without rollback, whatever the display, the
// jitter and the loss (measured: docs/ROLLBACK_E.md). Still less gains nothing and costs guesses.
constexpr double kWaitingTicks = 0.75;
// The clock's place is judged by the median arrival of the last second, so neither a stall nor what comes at once after
// it moves the clock. It is moved by a whole tick when it was wrong by one for half a second.
constexpr std::size_t kArrivals = 60;
constexpr double kWrongFields = 30;
constexpr double kAheadLimit = 0.75, kBehindLimit = 1.0;
// Where nothing is guessed a tick that is not there when it is due makes the picture stand. So there it stays behind the
// clock, as PaceController's does: so that one and a half ticks wait (more behind where the sealed ones come in pairs), and
// after a tick that came late by just that much. It comes back slowly, or by a tick in kSlewTicks when it is kFarBehind off
// and none was late for two seconds.
constexpr double kDelayedWaiting = double(kPlayoutTicks) + 0.5, kLongestBehind = 3, kFarBehind = 0.75;
constexpr double kLevelFields = 120; // the mean of the waiting ticks, as long as PaceController's

// CostCap
constexpr double kBudgetMs = 8.0, kBudgetShare = 0.6;   // of the display's frame time
constexpr double kGuardShare = 0.9;                     // ... that 95 of 100 passes with a restore keep
constexpr double kJudgeSeconds = 0.25;
constexpr double kSettleSeconds = 2;                    // until p has followed another limit
constexpr double kRaise = 0.2;                          // of a guess to spare before the limit rises: it does not flicker
constexpr std::size_t kFirstSteps = 8;
constexpr double kFirstRestore = 4;                     // of a commit, before one was measured
// Keep even a partial lead. Requiring four spare ticks to leave fallback
// locks high-refresh displays into the entire relay delay after a CPU spike.
constexpr double kSlowSeconds = 5, kFitSeconds = 6, kFirstWait = 3, kLongestWait = 12;
constexpr double kFailureSeconds = 60;
} // namespace

const char* hold_name(Hold hold) noexcept {
    switch (hold) {
    case Hold::none: return "none";
    case Hold::gate: return "gate";
    case Hold::loading: return "loading";
    case Hold::fork: return "fork";
    case Hold::movie: return "movie";
    case Hold::card: return "card";
    }
    return "?";
}

const char* delayed_by_name(DelayedBy reason) noexcept {
    switch (reason) {
    case DelayedBy::nothing: return "nothing";
    case DelayedBy::cost: return "cost";
    case DelayedBy::exceptions: return "exceptions";
    case DelayedBy::resyncs: return "resyncs";
    }
    return "?";
}

// ---- what this machine can afford
void CostCap::Recent::add(double value) {
    if (values.size() < size) {
        values.push_back(float(value));
        return;
    }
    values[next] = float(value);
    next = (next + 1) % size;
}

double CostCap::Recent::quantile(double share) const {
    if (values.empty()) return 0;
    auto sorted = values;
    const auto at = std::min(sorted.size() - 1, std::size_t(share * double(sorted.size())));
    std::nth_element(sorted.begin(), sorted.begin() + std::ptrdiff_t(at), sorted.end());
    return sorted[at];
}

void CostCap::step(double ms) { steps_.add(ms); }
void CostCap::commit(double ms) {
    commits_.add(ms);
    last_commit_ = ms;
}
// Only passes with guesses have a restore. In the delayed mode what it cost of a commit stays, not its milliseconds: those of
// the slow moment that ended the guesses would bar the way back for good.
void CostCap::restore(double ms) {
    if (last_commit_ > 0) restores_.add(ms / last_commit_);
}

void CostCap::pass(double elapsed, double frame_ms, double total_ms) {
    time_ += elapsed;
    if (frame_ms > 0) frame_ms_ = frame_ms;
    if (settle_ > 0) settle_ -= elapsed;
    else if (total_ms > 0) totals_.add(total_ms);
    since_judged_ += elapsed;
    if (since_judged_ >= kJudgeSeconds) judge(std::exchange(since_judged_, 0.0));
}

void CostCap::judge(double elapsed) {
    if (steps_.values.size() < kFirstSteps) return;
    const double step = std::max(steps_.quantile(0.5), 0.001);
    const double commit = commits_.quantile(0.5);
    const double restore = restores_.values.empty() ? kFirstRestore : restores_.quantile(0.5);
    const double base = commit * (1.0 + restore) + step;
    const double budget = std::min(kBudgetMs, kBudgetShare * frame_ms_);
    // Keep the normal lead and its hysteresis independent of the reserve. Fluctuations in the
    // spare time must not keep resetting the guard's window of actual pass times.
    const double room = std::clamp((budget - base) / step, 0.0, double(kMaxDepth) + kRaise);
    reserve_ = std::max(0, int(room - kRaise) - kMaxInputDelay);
    const double guesses = std::min(room, double(kMaxInputDelay) + kRaise);
    if (const int fits = int(guesses) <= by_cost_ ? int(guesses) : std::max(by_cost_, int(std::max(guesses - kRaise, 0.0))); fits != by_cost_) {
        by_cost_ = fits;
        remeasure();
    }

    const double allowed = kGuardShare * frame_ms_;
    const bool measured = totals_.values.size() == totals_.size;
    const double now = measured && !slow_ ? totals_.quantile(0.95) : base + double(affordable_) * step;
    if (measured && !slow_ && now > allowed) {
        guard_ = std::min(guard_ + 1, kMaxInputDelay);
        fits_for_ = 0;
        remeasure();
    } else if (guard_ > 0 && now + step <= allowed) {
        fits_for_ += elapsed;
        if (fits_for_ >= kFitSeconds) {
            --guard_;
            fits_for_ = 0;
            remeasure();
        }
    } else {
        fits_for_ = 0;
    }
    affordable_ = std::max(0, by_cost_ - guard_);

    if (!slow_) {
        slow_for_ = affordable_ == 0 ? slow_for_ + elapsed : 0;
        if (slow_for_ >= kSlowSeconds) {
            wait_ = slow_falls_++ == 0 ? kFirstWait : std::min(2 * wait_, kLongestWait);
            slow_ = true;
            slow_for_ = fast_for_ = 0;
            ++falls_;
            remeasure();
        }
    } else {
        // A single long stall is never proof of sustained recovery.
        fast_for_ = affordable_ > 0 ? fast_for_ + std::min(elapsed, 2 * kJudgeSeconds) : 0;
        if (fast_for_ >= wait_) {
            slow_ = false;
            slow_for_ = fast_for_ = 0;
        }
    }
}

// The passes measured so far had another number of guesses.
void CostCap::remeasure() {
    totals_.values.clear();
    totals_.next = 0;
    settle_ = kSettleSeconds;
}

void CostCap::failed() {
    std::shift_left(failures_.begin(), failures_.end(), 1);
    failures_.back() = time_;
    if (stage_ == DelayedBy::nothing && time_ - failures_.front() < kFailureSeconds) {
        stage_ = DelayedBy::exceptions;
        ++falls_;
    }
}

void CostCap::resynced() {
    if (++resyncs_ >= 2 && stage_ == DelayedBy::nothing) {
        stage_ = DelayedBy::resyncs;
        ++falls_;
    }
}

void CostCap::new_stage() {
    stage_ = DelayedBy::nothing;
    resyncs_ = 0;
    failures_.fill(-kFailureSeconds);
}

// ---- the beginnings and the end of a shared stretch
Frontier::Frontier(bool rollback) : rollback_(rollback), level_(kWaitingTicks) {}

void Frontier::begin(const Start& start) {
    Frontier fresh(rollback_);
    fresh.cost_ = std::move(cost_);
    fresh.window_ = window_;
    fresh.depths_ = depths_;
    fresh.totals_ = std::move(totals_);
    fresh.falls_told_ = falls_told_;
    if (start.goes_on) {
        fresh.delays_ = std::move(delays_);
        std::erase_if(fresh.delays_, [&](const auto& event) { return event.first < start.tick; }); // (start.delay knows them)
    }
    *this = std::move(fresh);
    confirmed_ = clock_ = live_ = settled_ = target_ = raw_ = sealed_ = input_next_ = sampled_to_ = start.tick;
    delay_ = std::clamp(start.delay, 1, kMaxInputDelay);
    lead_ = delay_;
    slot_ = start.own_slot & 3;
    member_ = start.member;
    last_sealed_ = start.last;
    stream_.start(start.tick);
}

std::vector<OwnPad> Frontier::fill(const WirePad& pad) {
    std::vector<OwnPad> out;
    for (const auto end = confirmed_ + std::uint32_t(delay_); input_next_ < end;) {
        out.push_back({input_next_, pad});
        sent(out.back());
    }
    return out;
}

std::vector<OwnPad> Frontier::join(int delay, const WirePad& pad) {
    member_ = true;
    delay_ = std::clamp(delay, 1, kMaxInputDelay);
    lead_ = delay_;
    dues_.clear();
    waiting_.clear();
    p_ = std::min(p_, 0.0);
    std::vector<OwnPad> out;
    input_next_ = confirmed_ + 1;
    stream_.start(input_next_, pad);
    for (int k = 0; k < delay_; ++k) {
        out.push_back({input_next_, pad});
        sent(out.back());
    }
    // (A DELAY from before the join was for whoever had the slot then. The ticks after it that this pass runs want pads.)
    std::erase_if(delays_, [&](const auto& event) { return event.first < confirmed_; });
    if (!rollback_)
        for (auto tick = confirmed_; tick < clock_; ++tick) want_pads(tick);
    return out;
}

void Frontier::sent(const OwnPad& own) {
    if (own.tick != input_next_ || stream_.next() != own.tick) throw std::logic_error("frontier: gap in initial pads");
    // A leader can already have sent some of the first pads. Start the
    // stream with their actual edges, as if we had sampled them here.
    stream_.sample(own.tick, 0, own.pad, [this](std::uint32_t tick, const WirePad& pad) { own_[tick % kOwnPads] = {tick, pad}; });
    ++input_next_;
}

void Frontier::inherit(const PadStream& leader) {
    for (; input_next_ < leader.next(); ++input_next_) {
        const auto pad = leader.handed(input_next_);
        if (!pad) throw std::logic_error("frontier: gap in leader pads");
        own_[input_next_ % kOwnPads] = {input_next_, *pad};
    }
    stream_ = leader;
}

PadStream Frontier::reclaim(std::uint32_t from, const WirePad& played) const {
    PadStream out = stream_;
    // These already shown ticks are about to run alone: their presses
    // have a home and must not be queued a second time by take_back.
    for (auto tick = confirmed_; tick < from; ++tick) out.sealed(tick, own_pad(tick, played).buttons);
    out.take_back(from, played);
    for (const auto& w : waiting_)
        if (time_ - w.at <= double(kKeptFields)) out.take(w.pad);
    return out;
}

std::vector<OwnPad> Frontier::shown_own(std::uint32_t from) const {
    // (The restore before the sealed ticks took live_ back. Not up to target_, where the clock wants the picture in this pass:
    // nobody has asked yet whether a hold lies before it.)
    std::vector<OwnPad> out;
    WirePad pad = last_sealed_.pads[std::size_t(slot_)];
    for (auto tick = from; tick < settled_; ++tick) {
        pad = own_pad(tick, pad);
        out.push_back({tick, pad});
    }
    return out;
}

void Frontier::delay_event(std::uint32_t tick, int delay) {
    const std::pair event{tick, std::clamp(delay, 1, kMaxInputDelay)};
    delays_.insert(std::upper_bound(delays_.begin(), delays_.end(), event, [](const auto& a, const auto& b) { return a.first < b.first; }), event);
}

WirePad Frontier::own_pad(std::uint32_t tick, const WirePad& otherwise) const {
    const auto& own = own_[tick % kOwnPads];
    return own.tick == tick && tick < input_next_ ? own.pad : otherwise;
}

// ---- one pass
Frontier::Plan Frontier::pass(const Pass& in) {
    Plan plan;
    const auto before = clock_;
    dues_.clear();
    restored_ = false;
    reused_ = false;
    beat_ += std::max(in.elapsed, 0.0) / kFieldSeconds;
    fields_ = int(std::min(beat_, 1e6));
    beat_ -= fields_;
    if (rollback_) pass_rollback(in, plan);
    else pass_delayed(in, plan);
    plan.passed = clock_ - before;
    return plan;
}

void Frontier::pass_delayed(const Pass& in, Plan& plan) {
    sealed_ = std::max(sealed_, in.sealed);
    const std::size_t waiting = sealed_ - confirmed_;
    int due = pace_.due_steps(in.elapsed, waiting);
    if (due == 0 && waiting > 0 && in.ends && !pace_.primed()) due = 1; // (nothing will fill the playout buffer)
    pass_ticks(due);
    ratio_ = pace_.ratio();
    plan.confirm = due;
    plan.backlog = pace_.catching_up();
    raw_ = target_ = clock_;
}

void Frontier::pass_rollback(const Pass& in, Plan& plan) {
    const bool arrived = in.sealed > sealed_;
    sealed_ = std::max(sealed_, in.sealed);
    const double fields = std::max(in.elapsed, 0.0) / kFieldSeconds;
    time_ += fields;
    if (arrived) {
        if (leads_.size() < kArrivals) leads_.push_back(double(sealed_) - time_);
        else {
            leads_[lead_next_] = double(sealed_) - time_;
            lead_next_ = (lead_next_ + 1) % kArrivals;
        }
    }
    if (primed_) {
        if (const auto waiting = std::int64_t(sealed_) - std::int64_t(clock_); waiting >= -std::int64_t(kBacklogTicks))
            level_ += (double(waiting) - level_) * std::min(1.0, fields / kLevelFields);
        part_ += std::min(fields, 1.0 / kFieldSeconds) * ratio_;
        steer(fields, arrived);
        slew(fields);
    } else if (sealed_ - confirmed_ > kPlayoutTicks) {
        primed_ = true;
        part_ = 1.0; // the first tick at once
    } else if (in.ends && sealed_ > confirmed_) {
        part_ = 1.0;
    }
    // Without SEALED the clock runs on, but not for ever.
    int ticks = part_ >= 1.0 ? int(part_) : 0;
    if (const auto room = std::int64_t(sealed_) + kFreeRunTicks - std::int64_t(clock_); ticks > room) {
        ticks = int(std::max<std::int64_t>(room, 0));
        part_ = double(ticks);
    }
    part_ -= double(ticks);
    const auto from = clock_;
    pass_ticks(ticks);
    if (clock_ > sealed_) starved_ += clock_ - std::max(from, sealed_);
    if (!primed_) part_ = 0;

    raw_ = due_shown();
    const auto front = std::max(raw_, settled_);
    const auto sealed = std::min(sealed_, front);
    plan.confirm = sealed > confirmed_ ? int(sealed - confirmed_) : 0;
    const auto after = confirmed_ + std::uint32_t(plan.confirm);
    if (primed_ && nothing_guessed_ && p_ <= 0 && raw_ > std::max(settled_, after)) {
        // The tick that is due did not come. It runs as soon as it is there, and the ones after it a field each: later by as
        // much, instead of standing again and again. After a real stall the picture is where it was. (A little less than due:
        // a pass of just a field would run it and the next one at once.)
        const double late = double(std::max(settled_, after)) + 0.98 - double(clock_) - part_;
        p_ = late >= -kLongestBehind ? std::min(p_, late) : -behind();
        late_at_ = time_;
    }
    target_ = std::max(settled_, std::min(raw_, p_ > 0 ? after + std::uint32_t(cost_.depth_limit()) : after));
    plan.backlog = target_ - settled_ > kBacklogTicks;
}

void Frontier::steer(double fields, bool arrived) {
    const double place = double(clock_) + part_;
    // How far the clock lies behind a tick as it comes in: by the length of a pass less than what waits as the pass begins.
    pass_fields_ += (std::min(fields, 1.0) - pass_fields_) * std::min(1.0, fields / 60.0);
    const double ahead = kWaitingTicks - pass_fields_;
    // A tick cannot come early: one that is this far ahead of the clock shows that the clock is late.
    if (const double lead = double(sealed_) - place; arrived && lead > ahead + double(kBacklogTicks)) {
        part_ += std::floor(lead - ahead);
        drained_ += std::size_t(lead - ahead);
        ahead_for_ = behind_for_ = 0;
        return;
    }
    if (leads_.empty()) return;
    auto sorted = leads_;
    const auto middle = sorted.begin() + std::ptrdiff_t(sorted.size() / 2);
    std::nth_element(sorted.begin(), middle, sorted.end());
    const double wrong = *middle + time_ - place - ahead; // above 0: the clock is late
    ratio_ = 1.0 + std::clamp(wrong, -1.0, 1.0) * kMaxPaceDeviation;
    ahead_for_ = wrong >= kAheadLimit ? ahead_for_ + fields : 0;
    behind_for_ = wrong <= -kBehindLimit ? behind_for_ + fields : 0;
    if (ahead_for_ >= kWrongFields) {
        part_ += 1;
        ++drained_;
        ahead_for_ = 0;
    } else if (behind_for_ >= kWrongFields) {
        // (It waits. Far off, the way down has become longer or the relay has waited: all of it at once.)
        part_ -= wrong < -double(kBacklogTicks) ? std::floor(-wrong) : 1.0;
        behind_for_ = 0;
    }
}

void Frontier::slew(double fields) {
    const double step = fields / kSlewTicks;
    if (lead_ > delay_) lead_ = std::max(double(delay_), lead_ - step);
    const int guesses = member_ && !held_confirmed_ ? std::min(delay_, cost_.limit()) : 0;
    nothing_guessed_ = guesses == 0;
    const double goal = nothing_guessed_ ? -behind() : guesses;
    if (!nothing_guessed_) drifts_ = false;
    if (drifts_ && (std::abs(goal - p_) < kFarBehind || time_ - late_at_ < kLevelFields)) {
        // (With the clock's own rate still within 0.1 %: a display of 60.000 Hz is as much slower than the ticks, and a faster
        // picture would step twice in a pass whenever it is exactly due.)
        const double rate = std::clamp(ratio_ + (goal - p_) * kMaxPaceDeviation, 1.0 - kMaxPaceDeviation, 1.0 + kMaxPaceDeviation);
        p_ += (rate - ratio_) * fields;
    } else if (p_ > goal) p_ = std::max(goal, p_ - step);
    else if (p_ < goal && at_target_) p_ = std::min(goal, p_ + step);
    drifts_ = nothing_guessed_ && (drifts_ || p_ <= goal);
    p_ = std::min(p_, lead_);
}

void Frontier::pass_ticks(int ticks) {
    if (rollback_) {
        // DELAY counts from the tick it is stamped at, or at once when the clock has passed that already.
        apply_delays(clock_);
        for (int k = 0; k < ticks; ++k) apply_delays(++clock_);
        add_dues(due_end(), clock_);
    } else {
        for (int k = 0; k < ticks; ++k) want_pads(clock_++);
    }
}

// Without rollback: the pads that go out as a tick runs.
void Frontier::want_pads(std::uint32_t tick) {
    apply_delays(tick + 1);
    add_dues(tick + 1 + std::uint32_t(delay_), tick);
}

void Frontier::apply_delays(std::uint32_t passed) {
    while (member_ && !delays_.empty() && delays_.front().first < passed) {
        delay_ = delays_.front().second;
        delays_.erase(delays_.begin());
        // With rollback the lead grows at once and falls slowly (slew).
        // Without it want_pads asks for exactly the free ticks through
        // tick + delay, even if a rise follows a fall before those run out.
        lead_ = rollback_ ? std::max(lead_, double(delay_)) : double(delay_);
    }
}

void Frontier::add_dues(std::uint32_t end, std::uint32_t at) {
    if (!member_) return;
    for (; input_next_ < end; ++input_next_) dues_.push_back({input_next_, at});
}

std::uint32_t Frontier::due_end() const { return std::uint32_t(std::int64_t(clock_) + std::int64_t(std::floor(part_ + lead_))); }
std::uint32_t Frontier::due_shown() const { return std::uint32_t(std::max<std::int64_t>(std::int64_t(clock_) + std::int64_t(std::floor(part_ + p_)), 0)); }
double Frontier::behind() const { return std::clamp(kDelayedWaiting - level_, 0.0, kLongestBehind); }

std::vector<OwnPad> Frontier::sample(const WirePad& live, std::uint32_t upto) {
    std::vector<OwnPad> out;
    if (!member_) return out;
    const auto end = upto >= clock_ ? clock_ : upto + 1;
    const bool step = end > sampled_to_;
    sampled_to_ = std::max(sampled_to_, end);
    std::size_t taken = 0;
    while (taken < dues_.size() && (rollback_ || dues_[taken].at <= upto)) ++taken;
    if (rollback_) std::erase_if(waiting_, [this](const Waiting& w) { return time_ - w.at > double(kKeptFields); });
    if (!taken) {
        // The delayed session samples only on a step. A fall in delay can
        // leave several such steps without a free tick, even more than eight.
        if (!rollback_) {
            if (step) stream_.take(live);
        } else if (!waiting_.empty() && waiting_.back().pad == live) {
            waiting_.back().at = time_;
        } else {
            waiting_.push_back({time_, live});
        }
        return out;
    }

    // Consume every change, including brief stick pushes between ticks.
    // On a rise in delay the new sample fills the gap. A button can still
    // have several changes due, one per tick, just as on the solo clock.
    if (stream_.next() != dues_.front().tick) throw std::logic_error("frontier: pad stream out of step");
    for (const auto& w : waiting_) stream_.take(w.pad);
    waiting_.clear();
    out.reserve(taken);
    stream_.sample(dues_[taken - 1].tick, 0, live, [&](std::uint32_t tick, const WirePad& pad) {
        own_[tick % kOwnPads] = {tick, pad};
        out.push_back({tick, pad});
    });
    dues_.erase(dues_.begin(), dues_.begin() + std::ptrdiff_t(taken));
    return out;
}

void Frontier::late(std::uint32_t first, std::span<WirePad> pads) {
    stream_.late(pads);
    for (const auto& pad : pads) {
        auto& own = own_[first % kOwnPads];
        if (own.tick == first) own.pad = pad; // a long backlog may already have wrapped the ring
        ++first;
    }
}

bool Frontier::reusable() const {
    if (target_ != settled_ || settled_ <= confirmed_ || guessing() || held_ != Hold::none) return false;
    // A new sample could have changed the fallback pad of an old guess.
    for (auto tick = confirmed_; tick < settled_; ++tick) {
        const auto& g = guesses_[tick % kOwnPads];
        if (g.tick != tick || g.pads.pads[std::size_t(slot_)] != own_pad(tick, last_sealed_.pads[std::size_t(slot_)])) return false;
    }
    return true;
}

void Frontier::reuse() {
    if (!reusable()) throw std::logic_error("frontier: changed picture");
    reused_ = true;
}

void Frontier::restored() {
    if (guessing()) {
        ++window_.restores;
        restored_ = true;
    }
    live_ = confirmed_;
}

bool Frontier::confirm(const TickPads& sealed, bool event) {
    if (guessing()) throw std::logic_error("frontier: a sealed tick ran on a guess");
    bool wrong = false;
    auto& guess = guesses_[confirmed_ % kOwnPads];
    if (guess.tick == confirmed_) {
        wrong = event || guess.pads.present != sealed.present;
        for (int slot = 0; slot < 4; ++slot)
            if ((sealed.present >> slot & 1) && guess.pads.pads[std::size_t(slot)] != sealed.pads[std::size_t(slot)]) {
                wrong = true;
                if (slot == slot_) ++window_.own;
            }
        if (wrong) ++window_.corrected;
        guess.tick = 0xFFFFFFFFu;
    }
    ++window_.ticks;
    last_sealed_ = sealed;
    live_ = ++confirmed_;
    return wrong;
}

std::optional<Frontier::Guess> Frontier::next_guess(Hold hold, const TickPads* direct) {
    held_ = hold;
    if (!guessing()) held_confirmed_ = hold != Hold::none;
    if (!rollback_ || reused_ || hold != Hold::none || live_ >= target_) return std::nullopt;
    Guess guess{live_, last_sealed_};
    // At most a hint for this exact tick. Never create a player or replace
    // our own input. Record the resulting guess for the usual SEAL comparison.
    if (direct) {
        for (int i = 0; i < 4; ++i)
            if (i != slot_ && (direct->present & guess.pads.present & (1u << i)))
                guess.pads.pads[std::size_t(i)] = direct->pads[std::size_t(i)];
    }
    if (guess.pads.present >> slot_ & 1) {
        auto& own = guess.pads.pads[std::size_t(slot_)];
        own = own_pad(live_, own);
    }
    guesses_[live_ % kOwnPads] = {live_, guess.pads};
    ++window_.rerun;
    ++live_;
    return guess;
}

void Frontier::failed() {
    restored();
    target_ = confirmed_;
    cost_.failed();
    if (cost_.delayed() == DelayedBy::exceptions) p_ = 0; // (not another two seconds of them)
}

void Frontier::suspend() {
    restored();
    settled_ = target_ = raw_ = confirmed_;
    reused_ = false;
    guesses_.fill({});
    waiting_.clear();
}

void Frontier::end_pass(double total_ms) {
    // A held picture is still a displayed tick. At the depth limit the
    // headless host can reuse it while the clock wants to go further:
    // count the same stall a drawing host sees, without inventing work.
    const auto picture = shown();
    if (picture != settled_) ++depths_[std::size_t(std::clamp(depth(), 0, kMaxDepth))];
    // Also count passes on a host that restores after end_pass (the
    // restore time is included in its measured work on the following pass).
    if (!reused_ && (restored_ || guessing()) && total_ms > 0) totals_.push_back(float(total_ms));
    if (rollback_) {
        if (fields_ > 0 && held_ == Hold::none && picture == settled_ && raw_ > picture)
            window_.stood += std::uint64_t(std::min<std::int64_t>(fields_, raw_ - picture));
        // At a hold the picture stands and the clock comes nearer: p is what is left, so that it goes on from there.
        if (held_ != Hold::none) p_ = std::min(p_, std::max(double(picture) - double(clock_) - part_, -behind()));
    }
    at_target_ = picture >= raw_;
    settled_ = picture;
}

// ---- where it stands
double Frontier::ratio() const { return ratio_; }

double Frontier::phase() const {
    if (!rollback_) return pace_.phase();
    const double past = double(clock_) + part_ + p_ - double(shown());
    return past < 0 || past > 1 ? 1.0 : past;
}

RollbackWindow Frontier::take_window() {
    auto w = std::exchange(window_, {});
    w.p = int(std::lround(p()));
    w.delay = delay_;
    std::uint64_t shown = 0, sum = 0;
    for (std::size_t d = 0; d < depths_.size(); ++d) {
        shown += depths_[d];
        sum += depths_[d] * d;
        if (depths_[d]) w.depth_max = int(d);
    }
    if (shown) w.depth_avg = double(sum) / double(shown);
    for (std::uint64_t d = 0, seen = 0; d < depths_.size(); ++d)
        if (seen += depths_[d]; seen * 100 >= shown * 95) {
            w.depth_p95 = int(d);
            break;
        }
    depths_.fill(0);
    if (!totals_.empty()) {
        std::sort(totals_.begin(), totals_.end());
        w.cost_median = totals_[totals_.size() / 2];
        w.cost_p95 = totals_[std::min(totals_.size() - 1, totals_.size() * 95 / 100)];
        w.cost_max = totals_.back();
        totals_.clear();
    }
    w.falls = cost_.falls() - std::exchange(falls_told_, cost_.falls());
    return w;
}

} // namespace dw4::game::online
