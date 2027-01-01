#pragma once

// The clock of a session with rollback (stage E, docs/ROLLBACK_E.md): which sealed ticks to run, how far the picture may
// run ahead of them on guesses, which own pads to send, and what to guess. It knows no engine, no session and no time of
// its own: the caller brings the seconds, the sealed ticks and the measured costs.
//
// Every tick number here is the NEXT one, as Session::tick() counts: "confirmed() == 100" means tick 99 has run.
//
//   confirmed()  the sealed ticks that have run: the state a restore goes back to
//   clock()      the ticks the playout clock has passed. It runs on when SEALED is late, at most kFreeRunTicks
//   shown()      the ticks in the picture: clock() + p, at most kMaxDepth ahead of confirmed(), or less at a hold
//   an own pad that is read as the clock passes tick t is sent for tick t + the input delay
//
// With p equal to the delay a press runs in the pass that read it. With p 0 nothing is guessed: the delayed mode, in which
// the picture stays a little behind the clock, so that as many ticks wait for it as without rollback. p moves by one tick in
// kSlewTicks, so the picture runs an eighth faster or slower for a moment and neither jumps nor stands.
//
// One pass of the host, in this order:
//
//   const auto plan = frontier.pass({elapsed, sealed});
//   for (const auto& own : frontier.sample(pad)) send INPUT (a backlog: late() first);
//   if (plan.confirm > 0) {
//       if (frontier.guessing()) { restore the engine; frontier.restored(); }
//       run plan.confirm sealed ticks, frontier.confirm(...) after each; commit;
//   }
//   while (const auto guess = frontier.next_guess(the hold of the state the engine shows)) run guess->pads;
//   frontier.end_pass(ms);
#include "pacing.hpp"
#include "pad_stream.hpp"
#include "rollback_line.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace dw4::game::online {

inline constexpr int kMaxInputDelay = 15;   // DELAY and JOIN_REQ: 1..15
inline constexpr int kMaxDepth = 20;        // ceiling during a gap in SEALED, including the measured reserve
inline constexpr int kFreeRunTicks = 30;    // the clock without a sealed tick: half a second, then it waits
static_assert(kMaxDepth >= kMaxInputDelay && kMaxDepth <= kFreeRunTicks);
inline constexpr int kSlewTicks = 8;        // p, and the lead of the pads when the delay falls: a tick per this many
inline constexpr int kKeptFields = 8;       // how long to remember a pass with no pad due while the clock stands
inline constexpr std::size_t kOwnPads = 64; // more than kFreeRunTicks + kMaxInputDelay, the farthest pad sent ahead

// Why the picture may not go past the state the engine shows: the next step would do what a restore must not repeat, or
// what a guess cannot know.
enum class Hold : std::uint8_t {
    none,
    gate,    // a stage change waits for the group
    loading, // the stage is not ready
    fork,    // the group parts in this tick
    movie,   // a movie or its still runs
    card,    // the memory card is busy
};
const char* hold_name(Hold hold) noexcept;

// The pads of a tick, and who is there.
struct TickPads {
    std::uint8_t present{};
    std::array<WirePad, 4> pads{};
    bool operator==(const TickPads&) const = default;
};
struct OwnPad {
    std::uint32_t tick{};
    WirePad pad;
    bool operator==(const OwnPad&) const = default;
};

// What the way back to the delayed mode is taken for.
enum class DelayedBy : std::uint8_t {
    nothing,
    cost,       // this machine is too slow for a guess worth having, until it has been fast enough for a while
    exceptions, // three guessed steps failed within a minute, until the next stage
    resyncs,    // the second resync of a stage that ran on guesses, until the next stage
};
const char* delayed_by_name(DelayedBy reason) noexcept;

// How many ticks ahead this machine can afford. Milliseconds in, a limit for p out.
class CostCap {
public:
    // Measured in the delayed mode as well: every sealed tick steps and commits there too, so the way back needs no trial.
    void step(double ms);    // one step with its traversal, sealed or guessed
    void commit(double ms);
    void restore(double ms);
    // Once per pass, the times above taken in: the real seconds since the last one, the display's frame time, and what the
    // pass's restore, steps and commit took together (0: it had no restore).
    void pass(double elapsed, double frame_ms, double total_ms);

    // The largest p, 0 in the delayed mode.
    int limit() const { return delayed() == DelayedBy::nothing ? affordable_ : 0; }
    // A gap in SEALED can exhaust the usual 15 even with p unchanged. Only spend the reserve
    // while the whole normal lead fits and the measured pass times have not tripped the guard.
    int depth_limit() const { return kMaxInputDelay + (limit() == kMaxInputDelay ? reserve_ : 0); }
    int affordable() const { return affordable_; } // ... as the costs alone allow it
    DelayedBy delayed() const { return stage_ != DelayedBy::nothing ? stage_ : slow_ ? DelayedBy::cost : DelayedBy::nothing; }
    std::uint64_t falls() const { return falls_; }
    double wait_seconds() const { return wait_; }  // of steady speed before the next way back

    void failed();    // a guessed step threw
    void resynced();  // a RESYNC came while p was above 0
    void new_stage();

private:
    void judge(double elapsed);
    void remeasure();
    // The newest `size` values; the median and the 95th percentile of them.
    struct Recent {
        std::vector<float> values;
        std::size_t next{}, size{};
        void add(double value);
        double quantile(double share) const;
    };
    Recent steps_{{}, 0, 300}, commits_{{}, 0, 300}, restores_{{}, 0, 60}, totals_{{}, 0, 300}; // (restores: in commits)
    double last_commit_{};
    double frame_ms_ = 1000.0 / 60.0;
    int by_cost_{}, guard_{}, affordable_{}, reserve_{};
    double settle_{};
    double since_judged_{}, fits_for_{}, slow_for_{}, fast_for_{}, wait_{}, time_{};
    bool slow_{};              // the delayed mode because of the costs
    int slow_falls_{};
    DelayedBy stage_ = DelayedBy::nothing; // ... until the next stage
    std::uint64_t falls_{};
    int resyncs_{};
    std::array<double, 3> failures_{-60.0, -60.0, -60.0};
};

class Frontier {
public:
    // Without rollback the clock is PaceController's, tick for tick, p is 0 and every pad goes out as before stage E.
    explicit Frontier(bool rollback);

    // ---- the beginnings and the end of a shared stretch
    struct Start {
        std::uint32_t tick{};     // the first tick that comes sealed
        int delay = 1;
        int own_slot{};
        bool member = true;       // false: an observer, it sends no pads and guesses nothing
        TickPads last;            // the pads before it, what the first guess repeats
        bool goes_on{};           // the same ticks go on (a resync, a load): a DELAY told for `tick` or a later one still
                                  // counts. Else (another instance) what was told is forgotten
    };
    // p is 0 and grows. The clock waits for two sealed ticks, as the playout buffer always did.
    void begin(const Start& start);
    // The pads of the first `delay` ticks: `pad` for each, to send at once (after a load, a resync).
    std::vector<OwnPad> fill(const WirePad& pad);
    // The own JOIN is applied in tick confirmed(): from the next one on this member plays. The clock runs on.
    std::vector<OwnPad> join(int delay, const WirePad& pad);
    // Told after begin(): a pad sent before it for a tick from its start on (the solo leader's, between JOIN_REQ and the
    // join). In order, without a gap.
    void sent(const OwnPad& own);
    // Hand the stream over intact, including as yet unsent edges and flicks.
    void inherit(const PadStream& leader);
    PadStream reclaim(std::uint32_t from, const WirePad& played) const;
    // The own pads of the shown ticks from `from` on (LEAD_FROM): the leader plays them again alone, and nothing jumps. The
    // list ends where the last pass left the picture, so it never leads through a hold the picture stands at.
    std::vector<OwnPad> shown_own(std::uint32_t from) const;
    // DELAY for the own slot, as soon as its SEALED came. It counts when the clock passes its tick.
    void delay_event(std::uint32_t tick, int delay);

    // ---- one pass
    struct Pass {
        double elapsed{};        // real seconds since the last one
        std::uint32_t sealed{};  // one past the newest tick that came without a gap
        bool ends{};             // a LEAD_FROM is among the waiting ticks: nothing comes after them
    };
    struct Plan {
        int confirm{};           // sealed ticks to run now
        bool backlog{};          // ... at once, without pictures
        std::uint32_t passed{};  // the ticks the clock passed in this pass
    };
    Plan pass(const Pass& pass);
    // Pass the own slot of each incoming SEALED to PadStream as it comes in,
    // before sampling a backlog, even if the tick will run much later.
    void sealed_pad(std::uint32_t tick, const WirePad& pad) { stream_.sealed(tick, pad.buttons); }
    // The pads to send now, in order. With rollback, sample every pass (even
    // if plan.confirm is zero). Without it, sample once per step with its tick
    // in upto. A shrinking delay can leave no pad due in that step.
    std::vector<OwnPad> sample(const WirePad& live, std::uint32_t upto = 0xFFFFFFFFu);
    // Session's backlog flush: the same contiguous batch as on the wire, or
    // a single pad after the batch. Keep the final buttons for guesses too.
    void late(std::uint32_t first, std::span<WirePad> pads);

    bool guessing() const { return live_ > confirmed_; } // the engine shows a guess
    // A host that restores immediately after drawing can also keep the
    // previous picture without rerunning its guesses on a fast display.
    bool reusable() const;
    void reuse();
    void restored();                                     // it is back at confirmed()
    // The sealed tick confirmed() ran. `event`: it brought one, which no guess knows. Whether the picture had it wrong.
    bool confirm(const TickPads& sealed, bool event);
    struct Guess {
        std::uint32_t tick{};
        TickPads pads;
    };
    // The next guessed step, or nothing: the picture is where it belongs, or `hold` stands in its way. Asked before every
    // step, with the state the last one left.
    std::optional<Guess> next_guess(Hold hold, const TickPads* direct = nullptr);
    // The step next_guess gave threw: the caller restores, and the picture stays at confirmed() for this pass.
    void failed();
    // A disconnected member keeps the send cursor and the sealed stream,
    // but no picture that the host has discarded or stale unsampled taps.
    void suspend();
    // Counts the pass. `total_ms`: what the restore, the steps and the commit took together.
    void end_pass(double total_ms);

    // ---- where it stands
    std::uint32_t confirmed() const { return confirmed_; }
    std::uint32_t clock() const { return clock_; }
    std::uint32_t shown() const { return reused_ ? settled_ : live_; }
    std::uint32_t settled() const { return settled_; }
    std::uint64_t window_ticks() const { return window_.ticks; }
    bool pad_due() const { return !dues_.empty(); }
    std::uint32_t input_next() const { return input_next_; } // the next tick without an own pad
    int depth() const { return int(live_ - confirmed_); }
    int delay() const { return delay_; }
    double p() const { return p_ > 0 ? p_ : 0; }
    Hold held() const { return held_; }
    // The step rate against the relay's, for the sound device as well (PaceController::ratio).
    double ratio() const;
    // Where this pass stands between the last shown tick and the next, 0 to 1 (PaceController::phase).
    double phase() const;
    // For the link's log lines, since begin(). Without rollback PaceController's own numbers. With it: the ticks the clock
    // passed before they came sealed, the ticks it was moved forward by, and how many sealed ones lie before it as a pass
    // begins (the mean of two seconds, long stalls left out).
    std::size_t starved() const { return rollback_ ? starved_ : pace_.starved(); }
    std::size_t drained() const { return rollback_ ? drained_ : pace_.drained(); }
    double level() const { return rollback_ ? level_ : pace_.level(); }

    CostCap& cost() { return cost_; }
    const CostCap& cost() const { return cost_; }
    RollbackWindow take_window();

private:
    void pass_delayed(const Pass& in, Plan& plan);
    void pass_rollback(const Pass& in, Plan& plan);
    void steer(double fields, bool arrived);
    void pass_ticks(int ticks);
    void want_pads(std::uint32_t tick);
    void apply_delays(std::uint32_t passed); // those before the tick `passed`
    void add_dues(std::uint32_t end, std::uint32_t at);
    void slew(double fields);
    std::uint32_t due_end() const; // one past the last tick the clock wants a pad for
    std::uint32_t due_shown() const;
    double behind() const; // how far behind the clock the picture belongs where nothing is guessed
    WirePad own_pad(std::uint32_t tick, const WirePad& otherwise) const;

    bool rollback_;
    bool member_{};
    int slot_{};
    CostCap cost_;

    std::uint32_t confirmed_{}, clock_{}, live_{}, sealed_{}, input_next_{};
    std::uint32_t target_{};  // where the picture goes in this pass
    std::uint32_t raw_{};     // ... and where the clock and p want it
    std::uint32_t settled_{}; // where the last pass left it
    bool at_target_ = true;
    Hold held_ = Hold::none;
    bool held_confirmed_{};   // ... and the sealed state itself is held
    bool nothing_guessed_ = true; // the delayed mode, an observer, a hold of the sealed state
    bool drifts_{};           // ... and the picture has come to its place behind the clock
    double late_at_{};        // when a tick was not there for it (time_)

    // The playout clock: whole ticks in clock_, the rest here (below 0: it waits that long).
    double part_{};
    double ratio_ = 1.0;
    bool primed_{};
    double time_{};              // fields since begin()
    std::vector<double> leads_;  // the newest arrivals: sealed ticks less time_
    std::size_t lead_next_{};
    double pass_fields_ = 0.5;   // how long a pass is, the mean of a second
    double ahead_for_{}, behind_for_{};
    double level_;
    std::size_t starved_{}, drained_{};
    PaceController pace_;        // the clock without rollback

    double p_{}, lead_{};        // the picture's and the pads' distance from the clock (p_ below 0: behind it)
    int delay_ = 1;
    std::vector<std::pair<std::uint32_t, int>> delays_; // DELAY events the clock has not passed

    struct Due {
        std::uint32_t tick{}, at{}; // (at: the clock tick it is due with)
    };
    std::vector<Due> dues_;
    std::uint32_t sampled_to_{};
    int fields_{};               // the whole fields that went by with this pass
    double beat_{};
    PadStream stream_; // as in Session: the clock decides when, the stream decides what
    // The clock can stop (no SEALED). Only recent samples go into the stream
    // when it starts again. Repeating an unchanged sample refreshes its age.
    struct Waiting {
        double at{};
        WirePad pad;
    };
    std::vector<Waiting> waiting_;

    struct Slot {
        std::uint32_t tick = 0xFFFFFFFFu;
        TickPads pads;
    };
    std::array<OwnPad, kOwnPads> own_{};
    std::array<Slot, kOwnPads> guesses_{};
    TickPads last_sealed_;

    RollbackWindow window_;
    std::array<std::uint32_t, kMaxDepth + 1> depths_{};
    std::vector<float> totals_;
    std::uint64_t falls_told_{};
    bool restored_{};
    bool reused_{};
};

} // namespace dw4::game::online
