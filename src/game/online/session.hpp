#pragma once

#include "look.hpp"

// The DW4R2 client (docs/SEAMLESS.md 3.4, 6.3-6.10; round I1a's world, 19):
// one world session per account, over one relay connection, across all of the
// member's stage groups (the wire's "instances", `inst`) at home and in the
// instances (the user's instances, `wid`) it joins.
//
//   solo        a one-member instance: the member steps on its own clock with
//               input delay 0 and streams the pads it applied (LOG, every
//               100 ms; hub stages are not logged);
//   sealed      two or more members: every machine executes only the ticks
//               the server sealed (SEALED), its own pad included, at its own
//               59.94 Hz pace within +-0.1 % of the server's; it sends its pad
//               d ticks ahead (INPUT);
//   parked      after the barrier tick B (the step that executed NEXTSTAGE)
//               until BARRIER_OK (5 s for a solo group, then NEW on its own);
//   transition  the module reload, held fields and the load step, with the
//               pads of B for the present slots; they consume no ticks;
//   waiting_state / catching_up / observing
//               a mid-stage join or co-arrival: the own load snapshot is kept
//               as the fallback, the instance's snapshot restored and the log
//               replayed as an observer (no pictures, no port events, the
//               music position kept), READY within ten ticks of the newest,
//               then live ticks until the JOIN event spawns the member;
//   lost        the relay connection broke: a sealed member freezes ("Connection
//               lost, reconnecting..."), a solo member plays on.
//
// Live steps run in the host loop: before_step() gives the pads of the step
// (and applies the membership events that are due, between steps, where the
// instance allows them), the host steps the engine, after_step() reports
// (LOG, NETFP every 60 ticks, STATE, SPLIT, BARRIER). Catch-up steps run in
// poll().
#include "chat.hpp"
#include "chat_page.hpp"
#include "engine_link.hpp"
#include "direct.hpp"
#include "frontier.hpp"
#include "net_log.hpp"
#include "net_stats.hpp"
#include "pacing.hpp"
#include "pad_stream.hpp"
#include "presence.hpp"
#include "prompt_wire.hpp"
#include "transport.hpp"
#include "wire.hpp"
#include "../vr_pose.hpp"
#include "social_wire.hpp"
#include "style_wire.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <span>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dw4::game::online {

// How long the game shows a session notice (take_notices): 5 seconds, a long
// sentence up to 10, about eight characters a second. (The level sync's
// arrival sentence comes when the player gets control and is the longest one.)
constexpr int notice_seconds(std::string_view text) { return std::clamp(int((text.size() + 7) / 8), 5, 10); }

// Round I1b (19.24): development builds answer the arrival prompt without a
// person (DW4_ONLINE_AUTOCHOICE): first = the first choosable row by 19.7.3's
// order (New instance when none), new = New instance, cursor = the
// preselection, back = B; travel (protocol 55) = *Go to <host>* of the first
// row whose travel is choosable (CHOICE 4), else as first.
enum class AutoChoice : std::uint8_t { none, first, new_instance, cursor, back, travel, enter };

struct SessionConfig {
    std::string ticket;
    std::uint32_t protocol = 0;
    std::uint64_t data_hash = 0, settings_hash = 0;
    std::string own_name;
    std::uint32_t rate = 3000;          // replay steps per second until measured (RATE)
    double barrier_timeout = 5.0;       // a solo group goes on as NEW without an answer (3.4)
    double barrier_pass_limit = 0.5;    // of a longer pass of this machine only this much counts toward it (0.2.1)
    double replay_budget = 0.05;        // seconds of catch-up per poll (0: until caught up); the loading screen
                                        // still gets about 15 pictures a second
    double presence_interval = 0.2;     // PRESENCE five times per second
    double presence_moving_interval = 0.1; // PRESENCE2 ten times per second while the figure moves
    double log_interval = 0.1;          // LOG batches every 100 ms
    std::size_t state_limit = 64u << 20; // largest state transfer accepted
    bool trace = false;                 // DW4_ONLINE_TRACE: decisions, membership, NETFP lines on stdout (test runs)
    std::uint32_t max_replay_rate = 0;  // DW4_ONLINE_RATE (test runs): replay steps per second at most (0: as fast as it goes)
    double story_check_interval = 1.0;  // the pending set is looked at once a second (sent when it changed)
    double story_interval = 10.0;       // and sent again every ten seconds while it is not empty (8.3)
    double story_retry_interval = 3.0;  // after a wait / not_member answer: sent again this soon (8.7)
    // Round I1a (19.8.7, 19.18): the member's own settings (its Game Start's
    // difficulty, its Online > Settings cheats), sent with every BARRIER; the
    // bound box (the own story owner key is (member id, box)).
    wire::Settings own_settings;
    engine::randomizer::Run character_run{};
    std::uint8_t box = 1;
    // DW4_ONLINE_AUTOCHOICE=new (development builds, 19.24): a BARRIER that
    // leaves a hub stage asks for a new instance (plan id 0xFFFF).
    bool plan_new_instance = false;
    // DW4_ONLINE_TEST_IGNORE_HOME=1 (development builds, round I1b's W10c): a
    // JOIN_REQ kind home goes unanswered, as from a modified client that
    // keeps playing after its removal; the relay then detaches the group.
    bool test_ignore_home = false;
    // DW4_ONLINE_TEST_NO_YIELD (development builds): menu_yield off, so a lone
    // host's START window holds a join as long as it is open.
    bool test_no_yield = false;
    // DW4_ONLINE_TEST_BARRIER_STALL=SECONDS (development builds, 0.2.1's W4bs): at the
    // first barrier the relay holds, the client's pass stalls this long and
    // the relay's holds that came meanwhile are dropped, as from a relay that
    // stalled with it (W4b's machine-wide stall of 0.2.0).
    double test_stall = 0;
    // Round I1b, the arrival prompt (19.7.4): the gate form holds the own
    // player's confirming press while the engine names a departure from home
    // (off: every arrival gets the loading-screen form, DW4_ONLINE_TEST_GATE_
    // FORM=0, W11b); the wait after which a held press goes out
    // without an answer; the development builds' automatic answer and its
    // delay (a picture of the prompt in a test run).
    bool gate_form = true;
    double plan_wait = 1.0;
    AutoChoice auto_choice = AutoChoice::none;
    // A sequence instead (DW4_ONLINE_AUTOCHOICE=back,first): each prompt
    // takes the next answer, the last one stays (W30c: B, then the first row).
    std::vector<AutoChoice> auto_sequence;
    double auto_choice_delay = 0;
#ifdef DW4_ONLINE_DEV
    std::vector<std::uint8_t> test_rules;
#endif
    // A stage folder as the player reads it ("Dry Land: Mummy Desert"; the
    // game's area table). Unset: the folder.
    std::function<std::string(std::string_view)> stage_name;
    // A stage as the Party page names it, with its region (area_line; unset: stage_name).
    std::function<std::string(std::string_view)> area_name;
    // Round I1b's go along (19.30.5-19.30.7): a dungeon or boss stage (the
    // area table's kind; unset: none), a stage with its floor as the go-along
    // texts read it ("Ancient Ruins B2"; unset: stage_name), and a dungeon's
    // name ("Ancient Ruins"; unset: stage_name).
    std::function<bool(std::string_view)> dungeon_stage;
    std::function<std::string(std::string_view)> floor_name;
    std::function<std::string(std::string_view)> dungeon_name;
    // Round J (6.13): a checkpoint's compression (the app's zstd); unset:
    // the bytes go raw. A payload starts with its codec byte (0 raw, 1 this).
    std::function<std::vector<std::uint8_t>(std::span<const std::uint8_t>)> compress, decompress;
    bool test_account = false; // presentation only, the server authorizes commands
    std::uint32_t checkpoint_period = 600; // STATEHASH at the first state-safe tick at or after every multiple
};

enum class Mode : std::uint8_t { connecting, solo, sealed, parked, transition, waiting_state, catching_up, observing, lost, closed };
const char* mode_name(Mode mode) noexcept;

// The network facts of this member's session (the in-game indicator, F1 >
// Online, saves/online.log): what the relay reports and what this machine
// measured. Negative: not known (yet).
struct NetView {
    double rtt_ms = -1;           // round trip to the relay (the relay's NETSTAT, else the socket's TCP estimate)
    // How long a PING waits here for this game's next pass (half the time
    // between the passes it came between, the median of the newest 31): the
    // relay's round trip holds it, the network's does not (at 60 pictures a
    // second about 8 ms; round 62 review: "Ping 34 ms" at 24 ms of network).
    double pass_wait_ms = -1;
    double rtt_spread_ms = -1;    // its spread (p95 - median) as the relay saw it
    int suggested_delay = 0;      // the relay's suggestion (PING) for the next sealed start
    int margin_ms = 0;            // the relay's arrival margin of this member's pads (0.1 % quantile, PING)
    std::uint64_t late = 0, filled = 0, sealed = 0; // this member's pads in the current sealed stream (NETSTAT)
    bool from_relay = false;      // the relay sent NETSTAT (a server of this round or later)
    double tcp_rtt_ms = -1;       // the socket's TCP round-trip estimate (the network alone)
    long long tcp_loss = -1;      // TCP loss episodes on the connection (fast retransmissions, timeouts)
    int reconnects = 0;           // connections lost in this session
    int resyncs = 0;              // RESYNCs this member went through
    int skipped_frames = 0;       // server frames of a known type that did not decode and were skipped (informational only)
    // The network's round trip as a ping would show it: the relay's minus the
    // wait for this game's pass, or the socket's TCP estimate; negative: not known.
    double network_rtt_ms() const {
        if (rtt_ms < 0) return rtt_ms;
        return from_relay && pass_wait_ms > 0 ? std::max(0.0, rtt_ms - pass_wait_ms) : rtt_ms;
    }
};

struct RemoteMember {
    std::string name;
    wire::Presence presence;
    double received_at = -1;
};

struct Overlay {
    std::string loading;        // the loading screen's line (barrier holds, catch-up)
    float progress = -1;        // catch-up progress 0..1 (-1: none)
    bool connection_lost = false;
    bool waiting_for_server = false; // sealed: no tick for more than half a second
    bool slow_uplink = false;   // the server fills this member's pads
    std::array<bool, 4> lagging{};
    bool boss_choice = false;   // "Wait for <names>" / "Go alone" on the loading screen
    // A running line while the game plays on (19.5.5: "Kim lost the
    // connection. Waiting for Kim... 52 s", counting down).
    std::string status;
    // Round I1b (19.30.7): a GO's barrier held over 10 s ("Waiting for Kim's
    // floor..."): B takes the member back to the lobby (its *Leave instance*;
    // the host's ends the instance after his question). go_back_line is the
    // control hint the screen adds: "B: Back to the lobby", for the host
    // after his B "End the instance for everyone?   A: Yes   B: No".
    bool go_back = false;
    std::string go_back_line;
};

// Round I1b, the arrival prompt as the overlay draws it (19.5.3, 19.7.3-19.7.5):
// the gate form over the frozen game where the gate's list was, or the
// loading-screen form on the own loading screen of a held barrier. The rows
// come in the relay's order (decision 40); `cursor` == rows.size() is *New
// instance*.
enum class PromptForm : std::uint8_t { gate, loading };
struct PromptView {
    PromptForm form = PromptForm::gate;
    std::string stage;                  // the arrival stage (folder)
    std::vector<wire::OptionRow> rows;
    std::size_t cursor = 0;
    // The player moved the cursor (up / down) or changed *New instance*'s
    // visibility since the prompt opened: a refresh keeps the cursor he moved
    // on its instance (or on *New instance*); an unmoved cursor takes the
    // refresh's preselection (decision 40: a row that lost its claim to it is
    // never kept preselected; round I1b's second review).
    bool moved = false;
    wire::Visibility visibility = wire::Visibility::public_; // *New instance*'s (Left / Right)
    bool details = false;               // X
    std::string notice;                 // "Kim's instance is full now."
    std::string notice_host;            // the host the notice names: kept through refreshes while no row of his is choosable
    int rtt_ms = -1;                    // the own round trip (the header's "Your ping"); -1 unknown
    double opened_at = 0;
    // Round 026's JT4 (join design 1.3): A on an instance row opens its
    // second step in the same window: *Go to <host>* (the travel, CHOICE 4)
    // and *Enter at <arrival place>* (the walk-in, CHOICE 1); B goes back to
    // the list. `step` is that row's index while it shows (-1: the list; the
    // cursor stays on the row). The session fills the lines, also after a
    // refresh: "Kim's instance - Kim is in Ancient Ruins B2", "Go to Kim" or
    // with the travel's state "Go to Kim (boss fight: waits)", "Enter at
    // Goblin Pass" (empty: the row's walk-in cannot be chosen, e.g. *Story
    // not here yet*: only *Go to*). The cursor rests on a choosable line
    // only; *Go to* is preselected when it can be chosen.
    int step = -1;
    std::size_t step_cursor = 0;        // 0 *Go to*, 1 *Enter at*
    bool step_moved = false;            // the player moved it (a refresh keeps it)
    std::string step_header, go_to, enter_at;
    bool go_to_choosable = false;
    bool new_instance() const { return cursor >= rows.size(); }
    bool in_step() const { return step >= 0; }
};
// JT4: the words of a row's travel in its *Go to* line: "" (possible now),
// "boss fight: waits", "reconnecting: waits", "busy: waits", "other quest",
// "too far to catch up", "saving".
const char* travel_word(wire::TravelState state) noexcept;
// ... and of the row: "on a later floor" where the host's floor is the reason
// (3.7, 19.9.3), not a quest.
const char* travel_word(const wire::OptionRow& row) noexcept;
// A dungeon's floor after its first: dng101b2, dng103f2, dngq1b2e.
bool later_floor(std::string_view stage) noexcept;
// A row opens its second step when its walk-in or its travel can be chosen
// (a *Story not here yet* row by its travel alone); a full row never (the
// seats are the travel's too).
bool row_openable(const wire::OptionRow& row) noexcept;
// Round I1b (docs/SEAMLESS.md 19.30.5-19.30.6): a go-along offer as this
// member sees it (OFFER), with its notice.
struct GoOffer {
    std::uint16_t id{};
    std::vector<std::uint32_t> entrants;  // the first entrant first
    std::string stage;                    // where the first entrant still in the dungeon is
    std::string first_stage;              // the stage it opened with (a deeper floor reads "... now.")
    std::uint8_t flags{};                 // the relay's last flags for this member (wire::Offer)
    bool open = true;
    std::string closing;                  // its closing line while it shows (3 s, greyed)
    double closed_at = -1;
    bool notice_due = false;              // a notice waits (the member's scene, a demo, defeated, a barrier)
    bool late = false;                    // the notice names where the entrants are now
    std::string notice_stage;             // the stage its notice came with (shown later after a move: the late form)
    bool closed_by_b = false;             // B in the box: no further notice for this offer
    double notice_at = -1;                // its notice shows since (-1: not shown)
    double notice_seconds = 20;
    double opened_at = 0;                 // (newest first)
};
// The member's own go-along request (19.30.7): sent (no answer yet), waiting
// for the target (its floor loads or is busy), waiting for a boss fight's
// end, stamped (the GO comes), going (the GO's departure ran).
enum class GoState : std::uint8_t { none, asked, waiting, boss, stamped, going };

class Session {
public:
    Session(EngineLink& engine, SessionConfig config);

    // A connected transport (the first one, or after a reconnect with a new
    // ticket): the hello line goes out, a reconnect sends RESUME after OK.
    void attach(std::unique_ptr<Transport> transport, double now, std::string ticket = {});
    // Network in, messages, catch-up steps, timers. Call every loop pass.
    void poll(double now);
    // How many live steps the host runs now: `host_steps` is what its own
    // clock would run, `elapsed` the real seconds since the last pass.
    int steps_allowed(int host_steps, double elapsed);

    // Select before entering the game. A solo player, an observer and a
    // catch-up use their ordinary clocks. Only a member predicts.
    void set_direct(bool enabled) { direct_requested_ = enabled; }
    bool direct_enabled() const { return direct_requested_ && rollback_enabled_; }
    std::uint8_t direct_mask() const { return direct_open_ && connected() && rollback_active() ?
        std::uint8_t(direct_.active_mask() & present_ & ~(1u << slot_)) : 0; }
    void set_rollback(bool enabled) { rollback_enabled_ = enabled; }
    bool rollback_active() const { return rollback_started_ && mode_ == Mode::sealed; }
    // Once after steps_allowed, even on a pass with no sealed step. Apply
    // the same UI masks to local as for before_step. Only real steps call
    // before_step/after_step, with the engine at its confirmed frontier.
    void sample_pass(const PadSample& local, double now);
    bool rollback_pad_due() const { return rollback_active() && rollback_pass_ && frontier_.pad_due(); }
    // After the sealed steps: run these pads in the driver's disposable
    // picture, or reuse an identical prior picture on a subfield pass.
    std::optional<std::array<PadSample, 4>> next_guess(Hold hold, std::optional<double> execution = {});
    std::uint32_t rollback_shown() const { return rollback_active() ? frontier_.shown() : tick_; }
    bool rollback_redraw() const;
    void rollback_reuse();
    void rollback_failed();
    CostCap& rollback_cost() { return frontier_.cost(); }
    int prediction_ticks() const;
    std::string delay_details() const;
    std::uint32_t weekly_target(std::uint32_t run) const { return run == weekly_target_id_ ? weekly_target_ms_ : 0; }
    // Count the picture before the host restores for the next pass.
    void rollback_end_pass(double elapsed, double frame_ms, double work_ms, double diagnostic_ms = 0);
    void rollback_restored() { frontier_.restored(); }

    // The session paces the steps (sealed / observing): the host keeps no
    // accumulator of its own.
    bool paces() const { return mode_ == Mode::sealed || mode_ == Mode::observing; }
    // The next live step may run now (the host checks it before each step of
    // a pass: a barrier, a missing sealed tick or a restore stops the pass).
    bool step_ready() const;
    std::array<PadSample, 4> before_step(const PadSample& local, double now);
    void after_step(double now);

    // saves/online.log (net_log.hpp): the session's events and its link every
    // ten seconds (nothing secret). Not owned; null: none.
    void set_log(OnlineLog* log) { online_log_ = log; }
    // A picture was presented (the input latency of the ticks that ran since the last one).
    void presented(double now) { stats_.presented(now); }
    const NetStats& stats() const { return stats_; }
    // Measured on this machine, never used to set the delay or approve an input.
    struct LinkSample {
        std::uint64_t pads{}, ticks{}, corrected{};
        double execution_seconds{};
    };
    LinkSample take_link_sample() {
        auto sample = link_sample_;
        link_sample_ = {};
        return sample;
    }
    const NetView& net() const { return net_; }
    // Steps the pacing ran without a picture (backlogs) and steps that found
    // no sealed tick when due (diagnostics).
    std::size_t backlog_runs() const { return backlog_runs_; }
    std::size_t starved_steps() const { return rollback_active() ? frontier_.starved() : pace_.starved(); }
    std::size_t drained_steps() const { return rollback_active() ? frontier_.drained() : pace_.drained(); }
    double playout_level() const { return rollback_active() ? frontier_.level() : pace_.level(); }

    // Presentation.
    bool backlog_run() const { return rollback_active() ? rollback_backlog_ : pace_.catching_up(); } // no pictures for these steps
    double audio_ratio() const { return rollback_active() ? frontier_.ratio() : paces() ? pace_.ratio() : 1.0; }
    // Smooth motion's place of this pass's picture between the previous step
    // and the last one, in fields (0..1): while the session paces the steps
    // (sealed / observing, where the host keeps no accumulator of its own)
    // the pace's phase, else 0. Presentation only: the steps, the ticks and
    // the pads never read it.
    double present_phase() const;
    // What present_scene takes as its accumulator (seconds since the last
    // step): present_phase() in seconds while the session paces, the host's
    // own `host_accumulator` in solo and transition (the host's clock runs
    // the steps). Release 0.2.7: a group's pictures all stood at the
    // previous step before (alpha 0 in every pass: held two or three
    // refreshes at 144 Hz, one step later). In a mode that runs no steps
    // (connecting, parked, waiting_state, catching_up, lost, closed) the
    // value of the last call holds: the host's accumulator runs on there
    // while the engine stands, and a blend over it rocked the frozen scene
    // back and forth by one step's motion (a lost connection's overlay).
    // Call once per picture.
    double present_accumulator(double host_accumulator);
    bool take_engine_replaced();
    // For the counters of the host (achievements, the Lexicon, the results).
    // Whether the last step was this member's own play, its own load
    // included, an observer's not. Asked after the step, when mode() may be
    // another one already: the step that asks for the next stage ends parked,
    // an observer's too.
    bool own_step() const { return own_step_; }
    // The visits this session has begun: one more with every stage load. A
    // resync is none, it brings another engine into the same visit.
    std::uint64_t visits() const { return visits_; }
    std::vector<std::string> take_notices(); // (each shown for notice_seconds)
    // Release 0.2.6 (GM4b): the ids of the own slot's staff ops the engine
    // applied that are data ops (1-5, 7, 8, 13-17), live and replayed steps
    // alike (a replay repeats an id: CharacterSync keeps each once), oldest
    // first, since the last call (at most kStaffApplied, the oldest dropped).
    // The online character's uploads name them (CharacterSync::staff_applied).
    // A live kit changes the played record directly. It has no separate
    // database edit to name in the list of merge operation IDs.
    bool take_kit_change() { return std::exchange(kit_changed_, false); }
    std::vector<std::uint32_t> take_staff_applied() { return std::exchange(staff_applied_, {}); }
    Overlay overlay(double now) const;
    const std::map<std::uint32_t, RemoteMember>& remote() const { return remote_; }
    // Name tags of room members outside the own instance, interpolated (and
    // in the hub stages their ghost figures, from PRESENCE2).
    std::vector<RemoteSample> remote_tags(double now) const { return tracks_.sample(now); }
    // The hub takes PRESENCE2 (its WELCOME said so): this member sends it.
    bool presence_v2() const { return presence_v2_; }
    std::string member_name(std::uint32_t member) const;
    // The member id of a name this session heard (MEMBER_INFO, WORLD_NOTICE),
    // case-insensitive; 0xFFFFFFFF when none (the test scripts' remove / report).
    std::uint32_t member_by_name(std::string_view name) const;
    // The relation flags of a member's last PRESENCE / MEMBER_INFO (wire::
    // MemberInfo: 1 friend, 2 party, 4 staff tag, 8 in the own instance).
    std::uint8_t member_flags(std::uint32_t member) const;
    bool can_inspect_enemy() const {
        return connected() && member_id_ != 0 && (member_flags(member_id_) & wire::MemberInfo::enemy_stats) != 0;
    }
    std::uint32_t own_style() const { return style(member_id_); }
    GestureAccess gesture_access() const {
        const auto style = own_style();
        if (style & look::staff_extras) return GestureAccess::staff;
        return style & look::extras ? GestureAccess::booster : GestureAccess::online;
    }
    std::uint32_t style(std::uint32_t member) const {
        const auto it = styles_.find(member);
        return it == styles_.end() ? 0u : it->second;
    }
    std::vector<std::uint32_t> take_entrances() {
        std::vector<std::uint32_t> result;
        result.swap(entrances_);
        return result;
    }
    // Release 0.2.6 (the name tags): the member in a GameSystem slot of the
    // own instance (nullopt: none known yet), and a member's account name as
    // this session heard it (MEMBER_INFO, a notice, chat, the party; empty:
    // not yet, unlike member_name's "Player N").
    std::optional<std::uint32_t> slot_member(int slot) const;
    std::string heard_name(std::uint32_t member) const;
    // This member's own account name, for its own name tag (the others hear
    // it as this member's MEMBER_INFO). It needs no slot: slot_member speaks
    // for the other slots, which name_slots checks.
    const std::string& own_name() const { return config_.own_name; }
    // Release 0.3.0, the AFK mark (presentation only). This machine's player
    // gave no input for five minutes (IdleTracker; the loop sets it every
    // pass before poll): PRESENCE2's away flag, sent at once when it changes.
    void set_away(bool away) { away_ = away; }
    bool away() const { return away_; }
    // Whether another member of the own instance is away, as the newest
    // INSTANCE_INFO says (for the members in this engine's slots, whose
    // PRESENCE never comes; the others' is RemoteSample::away). Never the own
    // member: that is away(), which the relay's answer would trail.
    bool member_away(std::uint32_t member) const { return away_members_.contains(member); }
    // Round I1a: the own instance as the relay last described it
    // (INSTANCE_INFO; wid 0 = home), and the instance this engine is in
    // (BARRIER_OK's wid; 0 = home).
    const std::optional<wire::InstanceInfo>& instance() const { return instance_; }
    std::uint32_t wid() const { return wid_; }
    bool in_instance() const { return wid_ != 0; }
    bool is_host() const { return wid_ != 0 && host_ == member_id_; }
    std::uint32_t host() const { return host_; }
    bool mixed_world() const { return wid_ != 0 && visit_settings_.run.active(); }
    // The instance's members for the Discord party and the F1 page: the
    // players of INSTANCE_INFO (1 at home).
    int instance_players() const;
    // The relay no longer knows this engine's instance (19.6.10): the engine
    // takes the home departure itself at the next membership-safe step.
    bool going_home() const { return instance_gone_; }
    // The story owner key of the current visit (19.8.4: the host's in an
    // instance, the own at home; {0xFFFFFFFF, 0} while the engine holds a
    // story whose owner key is no longer known, after a server restart or a
    // lost instance, until the DISSOLVE's replace) and whether the engine
    // holds the member's own story.
    std::pair<std::uint32_t, std::uint8_t> visit_owner() const { return visit_owner_; }
    bool holds_own_story() const { return visit_owner_ == std::make_pair(member_id_, own_box_); }

    // Facts.
    Mode mode() const { return mode_; }
    bool connected() const { return hello_done_ && transport_ != nullptr; }
    bool closed() const { return mode_ == Mode::closed; }
    std::string close_reason() const { return close_reason_; }
    // The relay closed the session because a newer connection of the same
    // account took its place (another PC pressed Play), or the account may
    // not play (locked, banned, deleted): no reconnect either way.
    bool replaced() const { return close_code_ == wireCloseReplaced; }
    // The relay opened another box than the one that was entered (0.4.0): the session is closed, and nothing that was
    // played may go up for it.
    bool wrong_box() const { return wrong_box_; }
    // Blocks until the relay answered the HELLO (true), refused it or the
    // connection was lost (false, closed() tells), or `timeout` seconds passed
    // (false). Frames after the answer wait for the next poll.
    bool await_hello(double timeout);
    // The initial GET and WELCOME must agree. A running game may gain its
    // first earned form from the relay at the next stage placement.
    bool check_kuzuhamon_grant(bool granted);
    bool take_earned_kuzuhamon() { return std::exchange(earned_kuzuhamon_, false); }
    std::uint32_t member_id() const { return member_id_; }
    int own_slot() const { return slot_; }
    std::uint8_t present() const { return present_; }
    std::uint32_t inst() const { return inst_; }
    std::uint32_t visit() const { return visit_; }
    std::uint32_t tick() const { return tick_; }
    // The tick at which this member's own JOIN applied in this visit (none
    // until then, none in a visit it did not join), and whether its engine
    // came from a checkpoint (6.13.5) that no classic state replaced since.
    std::optional<std::uint32_t> joined_tick() const { return joined_tick_; }
    bool from_checkpoint() const { return from_checkpoint_; }
    int delay() const { return delay_; }
    bool hub() const { return hub_; }
    std::uint32_t measured_rate() const { return config_.rate; }
    // The member's own confirmed story (19.8.4: the keeper with the own owner
    // key; STORY_ACK after WELCOME and on every revision, a DISSOLVE's
    // replace). Nothing until the server sent one. The title applies it at
    // game_started (8.5): a Game Start is always at home.
    const std::optional<engine::RoomStory>& confirmed_story() const { return own_confirmed_; }
    // The confirmed story of the current visit's owner (the host's in an
    // instance, the own at home): the pending set's base.
    const std::optional<engine::RoomStory>& visit_story() const { return confirmed_; }
    // The Game Start's hold (round G-core, 8.8): no live step while set (the
    // title is a solo instance: as a loading hitch), the loading line "Loading
    // the room story..." meanwhile. The host sets it when a Game Start finds no
    // confirmed story and clears it once the story came.
    void hold_for_story(bool on) { story_hold_ = on; }
    bool story_held() const { return story_hold_; }
    // The host must supply a new connection (lost, reconnecting).
    bool wants_transport() const { return mode_ == Mode::lost || (resume_after_lost_ && !transport_); }

    // Round I1b: the arrival prompt (19.7), open in either form; nothing while
    // none is open. prompt_input takes the own pad's held buttons once per
    // picture (its presses: D-pad / stick up and down the rows, left and
    // right the visibility on *New instance*, A choose, B back, X details);
    // the game gets neutral pads while the gate form holds its press.
    const std::optional<PromptView>& prompt() const { return prompt_; }
    void prompt_input(std::uint32_t buttons, double now);
    // The gate form holds a press (waiting for OPTIONS, the overlay open, or
    // its answer going out); before_step gives the engine neutral pads
    // meanwhile. An observer (the session tests).
    bool holding_press() const { return gate_phase_ != GatePhase::idle; }

    // The member's own choices.
    void choose_boss(wire::Choice choice);
    void send_intent(wire::IntentKind kind, int argument);
    // Round I1a: *Leave instance* (INTENT 3: the relay stamps HOME for the own
    // slot; for the host it ends the instance) and the host's visibility
    // (INSTANCE_OP 1). False outside an instance. While the INTENT cannot go
    // (a barrier, a load, a catch-up, an engine playing on apart from its
    // instance after a reconnect, whose INTENT the relay would ignore) the
    // wish is kept and sent once it can, with a notice.
    // An idle return never queues across a stage change. The relay checks
    // the host's seats again in case a guest joined since INSTANCE_INFO.
    bool can_leave_now() const;
    bool leave_instance(bool idle = false);
    bool leave_pending() const { return leave_wanted_; }
    bool set_visibility(wire::Visibility visibility);
    // Round I1b (moderation, 19.6.6): the host (or staff playing in the
    // instance) removes a member (INSTANCE_OP 2): it goes home and cannot see
    // or join the instance for a while. False when this
    // member may not (not the host or staff, outside an instance, the own id,
    // not connected).
    bool remove_member(std::uint32_t member);
    // Whether this member may remove others from its instance (the host, or
    // staff playing in it as INSTANCE_INFO's own role says).
    bool may_remove() const;
    // *Report player* (19.16): REPORT about a member with a reason from the
    // fixed list; the relay answers with WORLD_NOTICE 14 ("Report sent. Thank
    // you."). The wid is the instance both share (0 when not). False when the
    // world session is not connected or the member is the own.
    bool report(std::uint32_t member, wire::ReportReason reason);

    // ---- Release 0.2.6: the chat (the chat design 4-5; chat.hpp). Presentation
    // only: never sealed, never near the engine's state or the fingerprints.
    // The log: CHAT lines, the answers to the own lines (CHAT_RESULT as text,
    // "Not sent." after kChatAnswerSeconds without one), the WORLD_NOTICE
    // toasts as system lines, the client's own refusals.
    const chat::Log& chat_log() const { return chat_log_; }
    // Counts the lines sent from this machine (it starts anywhere, only a
    // change says something): input for the AFK mark (IdleTracker).
    std::uint32_t chat_lines_sent() const { return chat_req_; }
    chat::Context chat_context() const;
    // [chat] global (Addendum G): off refuses /g and drops arriving Global
    // lines on this machine (the app sets it every frame).
    void set_chat_global(bool on) { chat_global_ = on; }
    const chat::Current& chat_channel() const { return chat_current_; }
    // The input line's label for what is typed now ("Lobby", "Goblin Pass", "To kim").
    std::string chat_label(std::string_view typed) const { return chat::label_of(typed, chat_context(), chat_current_); }
    // Enter on a typed line: CHAT_SEND, a new channel for the line or a
    // system line. False when there was nothing to do (an empty line).
    bool chat_enter(std::string_view typed, double now);
    // The same with what the line did (the input line: a send closes it, a
    // prefix empties it, a refusal keeps the text for a fix).
    chat::Action chat_submit(std::string_view typed, double now);
    // The gesture a typed word asked for ("/wave"), once: the host plays it
    // (Gestures::request). Nothing of it goes out as chat.
    std::optional<int> take_gesture_ask() { return std::exchange(gesture_ask_, std::nullopt); }
    // ---- Protocol 62: the stage group's gestures (session_gestures.cpp;
    // gesture_link.hpp has the loop's order). Drawing only.
    // Whether other members see this machine's player as a figure of their own
    // engine now: a start lies kGestureLead steps ahead then.
    bool gestures_shared() const;
    // The own player's start or stop at a step of this visit, between the
    // engine's step and after_step. Also from a member who leads alone: the
    // relay tells whoever joins later what stays. Nothing goes from a lobby or
    // from an engine that plays on alone.
    void send_gesture(GestureOp op, int id, std::uint32_t tick);
    // Presentation only, keyed by relay member, never by a transient game slot.
    void send_vr_pose(const VrPose& tracking);
    bool social_ready() const;
    void send_social(wire::SocialKind kind, std::span<const std::uint8_t> body = {});
    std::vector<wire::Social> take_social() { std::vector<wire::Social> events; events.swap(social_); return events; }
    std::optional<VrPose> vr_pose(std::uint32_t member, double now) const;
    // Refreshed by the wearer. A missing or expired look uses native art.
    void send_style(const wire::Style& style);
    std::optional<wire::Style> style(std::uint32_t member, double now) const;
    // What the other members told since the last call, the newest message of
    // each present slot; after an engine was replaced (take_engine_replaced)
    // all of the visit again. Nothing before the visit's engine is there.
    std::vector<GestureMessage> take_gestures();
    // The own row of a dungeon's result, once at its end, to the others of the
    // stage group (run_totals_link.hpp; the session fills in the visit), and
    // theirs since the last call. Shown only.
    void send_run_totals(wire::RunTotals row);
    std::vector<wire::RunTotalsOf> take_run_totals() { return std::exchange(run_totals_, {}); }

    // Tab: a name in a "/command"'s first argument (again: the next one),
    // else the next channel; returns the line. Any other key ends a run of
    // Tabs (chat_tab_reset).
    std::string chat_tab(std::string_view typed);
    void chat_tab_reset() { chat_tab_ = {}; }
    // The names this session heard (MEMBER_INFO, WORLD_NOTICE, CHAT), the own left out.
    std::vector<std::string> chat_names() const;
    static constexpr double kChatAnswerSeconds = 5.0;
    // CH4 (the pad's chat page, the Thor's Chat tab, chat_page.hpp): Y and
    // the channel buttons (the place's channel, Instance, the last whisper
    // partner: chat::channels), the card's Whisper (the line's channel is a
    // whisper to `name` now), Block ("/block name" to the relay's command
    // table) and Report (REPORT reason 5, offensive chat).
    void chat_cycle() { chat_current_ = chat::cycle(chat_current_, chat_context()); }
    void chat_set_channel(const chat::Current& current) { chat_current_ = current; }
    std::vector<chat::Current> chat_channels() const { return chat::channels(chat_context()); }
    void chat_whisper(std::string_view name);
    chat::Action chat_block(std::string_view name, double now);
    bool chat_report(std::uint32_t member) { return report(member, wire::ReportReason::chat); }

    // ---- Release 0.2.6: the small party (the chat design 6; SEAMLESS.md 6.3
    // "Round 026"; session_party.cpp). Relay memory and presentation only:
    // nothing here reaches the engine, the fingerprints or the sealed record.
    // Each PARTY_STATE replaces the whole state, the rows and the open invite
    // (also the empty one every connect brings). The green name tags follow
    // MEMBER_INFO's relation 2 (member_flags), not this state.
    const wire::PartyState& party() const { return party_; }
    bool in_party() const { return party_.party != 0; }
    // The own row leads the party (Promote and Remove are the leader's).
    bool party_leader() const;
    // The open invite as the notice shows it: the relay's oldest one (one at
    // a time; a second one waits at the relay and comes with the
    // PARTY_STATE after this one is answered or has run out), from its
    // arrival until its seconds have run out or it was answered here.
    struct PartyInvite {
        std::uint32_t id = 0, from = 0;
        std::string from_name;
        int size = 1;         // the members of the party it joins (1: the inviter is in none)
        double shown_at = 0;  // the session clock when it came
        double until = 0;     // ... and when it runs out (the relay's seconds left at its arrival)
    };
    const PartyInvite* party_invite(double now) const;
    // "kim invites you to a party." ("... to a party (2 members).").
    static std::string party_invite_text(const PartyInvite& invite);
    // PARTY_OP. Invite: a member the relay introduced (the player card) or a
    // typed name (a name the relay can never know answers here as an
    // unknown one does: "<name> is not available."); the shown invite's
    // answer (A accept, B decline; it hides at once); Leave; the leader's
    // Promote and Remove of a row. False when nothing went (no link, no
    // party or invite, not the leader, not a row). The relay answers with
    // CHAT system lines and a new PARTY_STATE.
    bool party_invite_member(std::uint32_t member, double now = 0);
    bool party_invite_name(std::string_view name, double now);
    bool party_answer(bool accept, double now);
    bool party_leave();
    bool party_promote(std::uint32_t member);
    bool party_remove(std::uint32_t member);
    // P2: the invites this machine sent and the relay took ("Invite sent."),
    // while they are open: the Party page's pending invites and the card's
    // grey. The relay answers every invite in order with one system line
    // (`World/Party.cs`), so the oldest unanswered one takes the next answer;
    // a refusal drops it, "Invite sent." keeps it for the invite's 60 s; the
    // invited player's answer, the invite's end or the player joining ends it.
    struct PartySent {
        std::uint32_t member = 0; // 0: invited by a typed name
        std::string name;         // as the relay names it in its answers (lower case when typed)
        double until = 0;         // the session clock when it runs out
        bool taken = false;       // the relay answered "Invite sent."
    };
    std::vector<PartySent> party_sent(double now) const;
    // Why the player card's *Invite to party* would be refused now, as far as
    // this machine knows (empty: it may go; the relay may still answer "not
    // available" for a block, the preference or another party).
    std::string party_invite_grey(std::uint32_t member, double now) const;

    // ---- Protocol 58: party follow (docs/SEAMLESS.md 6.3; session_follow.cpp).
    // The relay offers a trip when the party's leader leaves the lobby and
    // runs the one request of this member; the session shows the popup, sends
    // the answers and lets its own lobby engine depart when the relay says so.
    // Every connection starts empty: the relay sends what is open again.
    struct FollowPrompt {
        std::uint32_t id = 0;
        std::string name, stage;
        int cursor = 0;       // 0 Follow, 1 Stay
        double shown_at = 0;  // the session clock when it (last) came up
        double until = 0;     // ... and when it answers itself with Stay
        double seconds = 20;  // the whole time (the bar)
        bool released = false; // A and B were both up since the half second passed: presses count
        std::uint8_t rules{};
        std::uint32_t options{}, wid{}, host{}, request{};
        bool arrival{}, travel{};
    };
    // The popup while it is on screen (nullptr: none). It waits until the
    // player is free (hub_free) and the host is not blocked (a menu, a text
    // field); while it cannot show, its clock stands still.
    const FollowPrompt* follow_prompt() const { return follow_prompt_ ? &*follow_prompt_ : nullptr; }
    struct FollowRequest {
        std::uint32_t id = 0, member = 0;
        std::string name, stage;
        wire::FollowState state{};
        int seconds = 0; // left at the last STATUS (0: no limit)
        bool cancellable() const { return state != wire::FollowState::leaving && state != wire::FollowState::joining; }
    };
    const FollowRequest* follow_request() const { return follow_request_ ? &*follow_request_ : nullptr; }
    // The popup's answer (Follow or Stay); false when none shows or no link.
    bool follow_answer(bool follow);
    // The buttons' click: ignored for the popup's first half second.
    bool follow_click(bool follow, double now);
    // The Party page's *Join* on a row, /join without a name (the leader), and *Cancel*.
    bool follow_join(std::uint32_t member);
    bool follow_join_leader();
    bool follow_cancel();
    // The running request's line ("" without one, or while the link is down).
    std::string follow_line() const;
    // FOLLOW END's text ("" for arrived and cancelled); `refused`: before a request existed.
    static std::string follow_end_text(wire::FollowReason reason, const std::string& name, bool refused);
    // Why *Join* on that row cannot go now, as far as this machine knows (empty: it may).
    std::string party_join_grey(std::uint32_t member) const;
    // [online] follow_popup: off, an offer is answered Stay at once, with the chat line.
    void set_follow_popup(bool on) { follow_popup_ = on; }
    // The host's menus, text fields, the leave question, the title driver.
    void set_follow_blocked(bool on) { follow_blocked_ = on; }

    // The own settings change (the Game Start's difficulty, Online > Settings).
    void set_own_settings(const wire::Settings& settings) { config_.own_settings = settings; }
    void send_heading(const std::string& stage, int point);

    // ---- Round I1b: go along (docs/SEAMLESS.md 19.30.5-19.30.7).
    // The open offers and the closing ones (their line 3 s), newest first.
    const std::vector<GoOffer>& go_offers() const { return go_offers_; }
    // "Kim is in Ancient Ruins B1." ("... B2 now." after the entrants moved
    // deeper; the closing line once it closed).
    std::string go_row_text(const GoOffer& offer) const;
    // "Kim went into Ancient Ruins B1. Go along?" ("Kim and Lee ..."; a late
    // notice: "Kim is in Ancient Ruins B2. Go along?").
    std::string go_notice_text(const GoOffer& offer) const;
    // Why A cannot go along now ("(defeated)", "(loading)", "(in a dungeon)",
    // "(waiting)"); "" when it can.
    std::string go_grey(const GoOffer& offer) const;
    GoState go_state() const { return go_state_; }
    std::uint16_t go_offer_id() const { return go_offer_; }
    // The waiting row and the line where the notice was: "Going along when
    // Kim's floor is ready..." (the screen's line adds "View: cancel"), "Kim
    // is in a boss fight. Going along when it ends.", "Going along..."; ""
    // without a request.
    std::string go_line() const;
    // A on a row: INTENT 4 (false when the member cannot go now); A on the
    // own waiting row or Cancel: the withdraw (INTENT 4, 0; false when
    // nothing waits or the GO is stamped already).
    bool go_along(std::uint16_t offer);
    bool cancel_go_along();
    // B in the box: no further notice for that offer (its row stays).
    void close_go_notices(std::uint16_t offer);
    // B on the GO's held loading screen (Overlay::go_back): the member's
    // *Leave instance* from its barrier (the host's ends the instance).
    bool go_back_to_lobby();
    // The held GO screen's buttons (presses, not holds): a guest's B goes
    // back to the lobby; the host's B asks "End the instance for everyone?"
    // first (Overlay::go_back_line), A there ends it, B keeps waiting
    // (19.30.7 step 4). True when the leave was sent.
    bool go_back_press(bool a, bool b);
    // JT4: the loading screen's boss question (BARRIER_WAIT boss lock; the
    // Overlay's boss_choice): A waits for the fight's end, B goes alone (a
    // travel: enters where the player walked in). prompt_input reads these
    // presses while no prompt is open; after A the question stays for B.
    bool boss_choice() const { return boss_choice_; }
    void boss_press(bool a, bool b);
    // The notices on screen now (newest first, at most three) and how long
    // the newest has been up (the half second before View focuses it).
    std::vector<const GoOffer*> go_notices(double now) const;
    void set_rate(std::uint32_t steps_per_second);
    void leave(const std::string& reason = "left");
    // Development builds' scenario hook (DW4_ONLINE_TEST_CUT_AT_PARK, W7e): the
    // link is lost here and now, as a cut cable would lose it.
    void test_cut(double now) { lose_connection(now); }
    // DW4_ONLINE_TEST_CUT_AT_ANSWER (development builds, W7f; round I1b's
    // integration): armed, the link is lost when the next BARRIER_OK comes
    // while parked, and that answer with it (W7e's race on demand: the relay
    // decided the barrier with this member, which never learns it). The
    // caller takes the fired cut to time its reconnect.
    void test_arm_answer_cut() { test_answer_cut_armed_ = true; }
    bool test_take_answer_cut() { return std::exchange(test_answer_cut_fired_, false); }
    // Development builds' scenario hooks of round I1b (the online script's
    // testhook, goalong closed): INTENT kind test asks a test relay
    // for a TEST event in the own sealed stage group (false
    // when not sealed or not connected); go_along_raw sends INTENT 4 for an
    // offer whatever the client thinks of it (a request that crossed the
    // offer's close: the relay answers *go refused*).
    bool test_hook_request(wire::TestHook hook, int value);
    bool go_along_raw(std::uint16_t offer);

private:
    // Round I1b (session_prompt.cpp): the gate form's input hold of the own
    // confirming press (19.7.4), PLAN / OPTIONS / CHOICE, the loading-screen
    // form at a held barrier (19.7.5), the automatic answer of test runs.
    enum class GatePhase : std::uint8_t { idle, waiting, open, release, cancel };
    PadSample gate_filter(const PadSample& local, double now);
    // Protocol 58 (session_follow.cpp): a lone member's START window (the
    // original shared one, which pauses the stage) holds every membership
    // event. While somebody waits for it (the relay's KNOCK, or a due JOIN,
    // LEAVE or HOME in this session) the own pad backs out of it with B, and
    // START does not open it again: ordinary presses of the own pad, recorded
    // like any other, so every engine replays the same.
    PadSample menu_yield(const PadSample& local, double now);
    void on_follow(const wire::Follow& m, double now);
    // Protocol 62 (session_gestures.cpp).
    void on_gesture_of(const wire::GestureOf& m);
    void on_vr_pose(std::span<const std::uint8_t> bytes, double now);
    void on_style(std::span<const std::uint8_t> bytes, double now);
    bool style_visible(const wire::StyleMessage& m, double now) const;
    void on_social(std::span<const std::uint8_t> bytes, double now);
    void on_run_totals_of(wire::RunTotalsOf m);
    void on_run_state(const wire::RunState& m);
    void timed_after_step(std::uint32_t executed);
    std::uint32_t timed_id_{};
    std::uint32_t weekly_target_id_{}, weekly_target_ms_{}; // display only, frozen at GO
    bool timed_leave_sent_{}; // local command latch, outside rollback state
    double timed_week_end_{}, timed_offer_end_{};
    std::uint8_t timed_index_{}, timed_phase_{};
    void tell_gesture(GestureOp op, int id, std::uint32_t tick);
    void gestures_after_resume();
    void gestures_new_engine();
    void drop_gestures(int slot, std::uint32_t before);
    void clear_gestures();
    void tick_follow(double now);
    void follow_clear();
    void follow_hide(double now);
    void follow_input(std::uint32_t buttons, double now);
    // The own lobby engine may depart or be asked: a hub stage without a UI
    // stage, membership-safe, alone and alive, its figure free (no scene,
    // talk, shop or status window).
    bool hub_free() const;
    std::array<PadSample, 4> step_pads(const PadSample& local, double now);
    void send_plan(double now);
    void withdraw_plan(std::uint16_t plan, const char* why);
    void on_options(const wire::Options& options, double now);
    void open_prompt(PromptForm form, const wire::Options& options, double now);
    // A on a row sends CHOICE join, or travel (protocol 55: *Go to <host>*).
    void answer_prompt(bool back, double now, bool travel = false, bool accepted = false);
    bool answer_rules(bool join, double now);
    void close_prompt(const char* why);
    void auto_answer(double now);
    void prompt_lost(double now);
    std::string prompt_rows_text() const;
    GatePhase gate_phase_ = GatePhase::idle;
    std::uint16_t gate_plan_ = 0;       // the plan id of the held press (0 while its PLAN waits for the throttle)
    double gate_since_ = 0;             // when the press was held
    engine::DepartureChoice gate_target_;
    std::optional<engine::DepartureChoice> last_departure_; // the named departure the own press last started (also without
    double last_departure_at_ = 0;                           // the gate form): *Back to the lobby*'s point next to its mat
    std::uint16_t next_plan_ = 1;
    double plan_sent_at_ = -100;        // PLAN's throttle: one a second
    std::uint16_t departure_plan_ = 0;  // the plan id the next BARRIER from home names (until its answer: a lost one goes again)
    bool engine_a_ = false;             // the engine's last own pad had A held (a press is its rising edge)
    std::optional<PromptView> prompt_;
    std::uint16_t prompt_plan_ = 0;     // the open gate form's plan id
    bool prompt_hold_ = false;          // BARRIER_WAIT choice: the relay holds the barrier for the prompt (no 5 s fallback)
    std::uint32_t prompt_buttons_ = 0;  // prompt_input's last buttons (its presses are the new ones)
    double auto_answer_at_ = -1;        // the automatic answer is due (test runs)
    AutoChoice auto_now_ = AutoChoice::none; // and which one
    bool chosen_join_ = false;          // the arrival came from a row the player chose (the toasts)
    bool chosen_here_ = false;          // and that row had players at the arrival stage ("Joining <host>...", 19.5.3)
    std::string chosen_host_;
    bool chosen_travel_ = false;        // JT4: the choice was *Go to <host>* (the boss line, the BARRIER_OK's notice)

    struct PendingEvent {
        std::uint32_t tick;
        wire::Event event;
    };
    void send(wire::Type type, const std::vector<std::uint8_t>& payload);
    void handle(const wire::Frame& frame, double now);
    // Frames that only feed the indicator, the name tags or the menus
    // (NETSTAT, PRESENCE, PRESENCE2, INSTANCE_INFO, WORLD_NOTICE, MEMBER_INFO):
    // one that does not decode is skipped (19.18).
    static bool informational(wire::Type type) noexcept;
    void on_welcome(const wire::Welcome& welcome, double now);
    // Round I1a's review: the engine holds a story whose owner key is no longer
    // valid (another's, after a server restart or a lost instance): no STORY
    // goes for it (the relay may have given that key's id to this member) until
    // a BARRIER_OK names the next visit's owner (the DISSOLVE's replace).
    void forget_foreign_visit();
    // A reconnect the relay does not resume (6.10, 19.15): the member goes on
    // alone, home if its instance is gone. While a join or a co-arrival runs
    // (answered, the own JOIN not applied yet) in its own load, slot 0; during
    // a resync in its own slot of its own engine, a replay that runs ends
    // first (`unresumed_`). false: it could not be restored, the session is
    // closed.
    struct Unresumed {
        std::uint32_t inst = 0, visit = 0; // the WELCOME's
        int slot = 0;                      // and its slot (relay_slot_)
        bool lost_instance = false, restarted = false;
    };
    void go_on_unresumed(Unresumed u, double now); // (by value: it ends unresumed_)
    bool join_running() const;
    bool end_join_unresumed();
    bool end_resync_unresumed();
    // The client's own answer to a barrier the relay left unanswered (3.4;
    // round I1a's review: inside the world it keeps what the engine holds).
    void barrier_fallback(double now);
    // A kept *Leave instance* wish goes out once the INTENT can (leave_instance).
    void send_pending_leave(bool idle = false);
    void on_world_notice(const wire::WorldNotice& notice);
    void on_world_notice_toasts(const wire::WorldNotice& notice);
    // Release 0.2.6: the chat's frames, the answer timer, a line again after a reconnect.
    void on_chat(const wire::Chat& m, double now);
    void on_chat_result(const wire::ChatResult& m, double now);
    void chat_system(std::string text, double now, bool toast = false);
    void chat_timers(double now);
    void chat_resend(double now);
    // Release 0.2.6: the small party's PARTY_STATE and its PARTY_OPs.
    void on_party_state(wire::PartyState m, double now);
    bool party_send(wire::PartyOp op);
    void party_sent_answer(const std::string& text, double now); // a relay system line
    void party_block_line(std::string_view text, double now);     // the relay's /block and /unblock answers
    bool party_blocked(std::uint32_t from, std::string_view from_name) const; // an invite's sender
    void party_sent_prune(double now);
    void set_member_flags(std::uint32_t member, std::uint8_t flags); // (traced when they change)
    // Round I1b (session_go.cpp): an OFFER; the notices' wait (each poll); a
    // GO refused; the step's GO events (one Engine::online_go per target);
    // a GO that expired; the own departure's barrier.
    void on_offer(const wire::Offer& offer, double now);
    void tick_go(double now);
    bool go_notice_blocked() const;
    void on_go_refused(const wire::WorldNotice& notice);
    void apply_gos(std::vector<wire::Event>& gos, bool replaying);
    void go_expired(bool replaying);
    void go_overtaken();
    std::string go_first_name(const GoOffer* offer) const;
    GoOffer* find_go_offer(std::uint16_t id);
    // The toast of an arrival into an instance (19.5.6), once BARRIER_OK and
    // the instance's INSTANCE_INFO are both there.
    void arrival_toast();
    // The level sync's texts: the sentence of an arrival as a guest, the own
    // level passes the cap, the own level again.
    void level_texts();
    engine::GuestLevel level_alone(const engine::GuestLevel& order, std::uint32_t host) const;
    // The new instance of a BARRIER_OK: ids, slot, members, mode, delay, the
    // snapshot's uploader, the notice.
    void take_decision(const wire::BarrierOk& ok);
    void on_sealed(std::uint32_t inst, std::uint32_t visit, std::uint32_t tick, wire::TickBody body, double now);
    void on_barrier_ok(const wire::BarrierOk& ok, double now);
    void on_state(wire::StateData state, double now);
    // Release 0.2.6 (GM4, the GM design 3's lobby path): STAFF_OP into the
    // engine's staff queue while the stage group is still that hub instance
    // and visit, else STAFF_DONE moved.
    void on_staff_op(const wire::StaffOpMsg& m);
    bool staff_op_here(const wire::StaffOpMsg& m) const;
    // The ops held in a UI stage: answered moved once the stage group changed.
    void staff_held_check();
    // The engine's finished staff ops: the own slot's go out as STAFF_DONE
    // (`live`: after a live step, before a restore), a replayed step's are
    // dropped; the own slot's applied data ops of both into staff_applied_.
    // `why`: a trace suffix (the hand-back's " (hand back: join)").
    void staff_results(bool live, const char* why = "");
    // One own STAFF_DONE: now, or after the next WELCOME while the link is
    // down; a final one (not moved) joins staff_answered_.
    void staff_answer(const wire::StaffDoneMsg& done);
    // GM4's review, a resync's end: the own slot's finished ops
    // (EngineLink::staff_finished) that no answer of this session named. (A
    // co-arrival has no catch-up: on_state's co_arrival branch starts it at
    // tick 0 of the sealed group, its ops run live; a joiner's slot is absent
    // until its JOIN, the relay stamps its ops after that.)
    void staff_answer_finished();
    void lose_connection(double now);
    bool apply_events(bool replaying);
    std::array<PadSample, 4> pads_of(const wire::TickBody& body) const;
    void flush_log(double now, bool force);
    void begin_visit(double now);
    void step_done(double now); // after_step's part of the simulation
    void park(double now);
    // The engine stands at a stage change of this visit the relay has not
    // decided (no BARRIER went, or none on this link). Online the step after
    // NEXTSTAGE loads the stage (fast loading: no field of the module reload
    // is held any more), so no step runs then; poll parks it (6.7, 19.15).
    // (The session's first stage, asked for before its first step, is none.)
    bool stage_undecided() const {
        return steps_ > 0 && (mode_ == Mode::solo || mode_ == Mode::sealed || mode_ == Mode::observing) && engine_.supports_barriers() &&
               engine_.pending_stage().has_value();
    }
    // This member plays its field stage outside every stage group of the relay
    // (a reconnect that was not resumed, 19.15), maybe with the others'
    // figures still standing in its engine.
    bool apart() const { return mode_ == Mode::solo && mode_of_instance_ == wire::Mode::hub && !is_hub_stage(engine_.stage()); }
    // Since when a joiner's engine stands at the gate its replay ended at (-1:
    // it does not), and how long it waits there for the server's word before
    // its own BARRIER goes: longer than an answer is on its way, and short
    // for a group that waits for it.
    double replay_gate_since_ = -1;
    static constexpr double kReplayGateWait = 1.0;
    // A reconnect's WELCOME is due (the relay's OK came): it says under which
    // instance a BARRIER goes, so none goes before it.
    bool welcome_due() const { return resume_after_lost_ && connected(); }
    // The BARRIER this member is parked with never went out (lose_connection).
    bool barrier_unsent_ = false;
    void report_state(double now, bool force);
    void become_member(double now);
    // "You joined Kim and Lee." once INSTANCE_INFO names the stage group this
    // member joined (its own entry at the engine's stage), at the latest
    // after join_toast_due_ (round I1b's integration review: it named the
    // group by whatever INSTANCE_INFO held at the JOIN, the old stage group's
    // or none).
    void join_toast(double now);
    void finish_resync(double now);
    void go_alone();
    // Release 0.2.6, the name tags (owner decision 19.12, option A): each
    // other present slot takes the member INSTANCE_INFO's row names in it
    // when the engine's membership of that slot agrees (name_slots); the
    // claims of the newest INSTANCE_INFO (take_info_slots); the slots a
    // membership event changes (membership_slots: JOIN, LEAVE, GO its slot,
    // HOME its mask).
    void name_slots();
    void take_info_slots();
    static std::uint8_t membership_slots(const wire::Event& e);
    void run_catch_up(double now);
    // One own pad for its tick on the way: alone, or with the others of a backlog run (queue_late_pad).
    void send_pad(std::uint32_t tick, wire::WirePad pad);
    void send_input_ahead(std::uint32_t tick, const wire::WirePad& pad);
    // A pad for a tick the relay sealed already, sampled while a backlog runs
    // at once (a resume after a long cut): such pads go together, up to 32 in
    // one INPUT, instead of one frame each (round I1a, W7d: 2,800 single
    // frames after a 45 s cut broke the relay's frame budget).
    void queue_late_pad(std::uint32_t tick, const wire::WirePad& pad);
    void flush_late_pads();
    // Sealed from `first` on: `pad` for the first d ticks at once (6.7), then one sample a step.
    void start_pads(std::uint32_t first, const wire::WirePad& pad);
    // The member plays alone from tick_: its pads under way are not sealed any more, their presses are played here.
    void take_pads_back(bool lead = false);
    enum class BeginClock { load, leader, join };
    void begin_clock(BeginClock how);
    void note_sealed(std::uint32_t tick, const wire::TickBody& body);
    int plan_rollback(double elapsed, std::uint32_t through);
    void report_rollback();
    void stop_rollback();
    void start_sealed(const wire::WirePad& pad);
    void notice(std::string text);
    // Room story (8.3): the pending set as STORY (at a barrier always, else
    // when it changed or every story_interval while it is not empty), the
    // answer, the engine lines of the additive counters.
    void send_story(double now, bool at_barrier);
    // PRESENCE / PRESENCE2 (12): the figure's facts for the others' tags and
    // ghost figures; track_figure (after each live step) counts the warps and
    // keeps PRESENCE2's step clock. presence_clock: that clock at `now` in the
    // wire's milliseconds; note_gesture: takes it once as the start of a
    // gesture (or of its get-up) the engine link shows now. hide_presence:
    // an empty stage at once when the last one sent showed the member (it
    // leaves its stage: a departure, a barrier, a load), so the others' tag
    // and figure go now instead of when the last one turns stale; and again
    // when the away flag changes while the member is hidden.
    void send_presence(double now);
    void hide_presence(double now);
    void depart(double now);
    void transmit(wire::Presence p, double now);
    void track_figure(double now);
    std::uint32_t presence_clock(double now) const;
    void note_gesture(const GestureShown& shown, double now);
    void on_story_ack(const wire::StoryAck& ack);
    // A confirmed story of `owner` (STORY_ACK, BARRIER_OK): the own and / or the visit's.
    void take_story(const engine::RoomStory& story, std::pair<std::uint32_t, std::uint8_t> owner);
    void open_line();
    void trace(const char* format, ...) const;
    // The input delay changes (traced with its source: welcome, ping, join_req, barrier_ok, delay_event).
    void set_delay(int d, const char* why);
    // Traces a mode change once (called where the mode may have changed).
    void note_mode();
    // The latency window line (every few seconds while a stage runs).
    void report_window(double now, bool force);
    // One line of saves/online.log (when set).
    void log(const char* format, ...) const;
    std::string slot_name(int slot) const;
    std::string host_name() const;
    std::string stage_title(std::string_view stage) const { return config_.stage_name ? config_.stage_name(stage) : std::string(stage); }
    std::string floor_title(std::string_view stage) const { return config_.floor_name ? config_.floor_name(stage) : stage_title(stage); }
    void fill_step(PromptView& v) const;
    std::string boss_line() const;
    // Who an observer waits for: the present members' first known name.
    std::string waited_for() const;
    // Round J (6.13.4-6.13.5).
    void checkpoint_tick(double now);
    void upload_checkpoint();
    bool rebuild_from_checkpoint(wire::StateData& state, double now);

    EngineLink& engine_;
    SessionConfig config_;
    std::unique_ptr<Transport> transport_;
    DirectLink direct_;
    unsigned direct_predictions_{};
    bool direct_requested_ = false, direct_open_ = false, direct_tried_ = false, direct_ready_ = false;
    wire::FrameReader reader_;
    std::vector<std::uint8_t> inbox_;
    std::string line_;
    bool hello_done_ = false;
    bool resume_after_lost_ = false;
    bool in_step_ = false;      // between before_step and after_step
    bool lost_in_step_ = false; // a send of that step found the link closed (send)
    Mode mode_ = Mode::connecting;
    Mode mode_before_lost_ = Mode::solo;
    std::string close_reason_;
    static constexpr std::uint8_t wireCloseReplaced = 4; // wire::CloseReason::replaced
    bool wrong_box_ = false;
    std::uint8_t close_code_ = 0;                          // the relay's CLOSE reason (0: none)
    std::uint32_t member_id_ = 0;
    // The HELLO answer line out of the received bytes; returns how many of them it used.
    std::size_t read_hello(double now);
    // The own story owner key as of the last WELCOME (a reconnect's WELCOME with
    // another member id: the relay restarted and numbers its members anew).
    std::pair<std::uint32_t, std::uint8_t> own_key_{0, 1};

    // The instance.
    std::uint32_t inst_ = 0, visit_ = 0;
    std::optional<std::uint32_t> previous_inst_; // after REASSIGN: frames in flight with the old id
    wire::Mode mode_of_instance_ = wire::Mode::hub;
    int uploader_slot_ = 0;                     // the slot that uploads the visit's snapshot
    int slot_ = 0;
    int relay_slot_ = -1; // after a reconnect that was not resumed, until the next barrier's answer: the slot the relay has this member in
    std::uint8_t present_ = 1;
    int delay_ = 2;
    std::uint32_t tick_ = 0;            // the next tick of this visit to execute
    bool hub_ = true;
    static constexpr std::uint32_t kNoMember = 0xFFFFFFFFu;
    std::array<std::uint32_t, 4> slot_members_{kNoMember, kNoMember, kNoMember, kNoMember}; // member id per slot
    // The newest INSTANCE_INFO's member in each other slot of the own stage
    // group (its rows' slots; kNoMember: none), and the slots it no longer
    // speaks for: a JOIN, LEAVE, HOME or GO of the slot received after it, a
    // barrier's new slots, a state's replayed ticks, a disagreement (each
    // INSTANCE_INFO clears it). Names only: nothing the engine sees.
    std::array<std::uint32_t, 4> info_slots_{kNoMember, kNoMember, kNoMember, kNoMember};
    std::uint8_t info_stale_ = 0xF;
    std::map<std::uint32_t, wire::TickBody> ticks_; // sealed / live ticks not executed yet
    std::deque<PendingEvent> events_;
    std::array<PadSample, 4> last_pads_{};
    wire::WirePad last_own_{}; // the newest sample
    std::optional<std::uint32_t> lead_from_;

    // Solo leader: the pads applied since the last LOG, and the switch to
    // sealed at J (JOIN_REQ / JOIN_AT).
    std::vector<wire::WirePad> log_;
    std::uint32_t log_first_ = 0;
    double log_sent_at_ = 0;
    std::optional<std::uint32_t> join_at_;
    std::deque<wire::WirePad> delayed_;
    PadStream own_pads_;                // which tick gets which sample (every press once, whatever the delay does)
    struct LatePads {
        std::uint32_t inst = 0, visit = 0, first = 0;
        std::vector<wire::WirePad> pads;
    };
    LatePads late_pads_;                // queue_late_pad's batch (empty outside a backlog run)

    // Barrier.
    std::uint32_t barrier_tick_ = 0;
    std::uint64_t serial_at_barrier_ = 0;
    std::optional<wire::BarrierOk> decision_;
    double parked_at_ = 0;
    std::uint8_t group_at_barrier_ = 1;
    std::string barrier_stage_;          // the BARRIER's target stage
    bool observer_at_barrier_ = false;   // parked while its own JOIN had not come yet: the stage change is the target's
    std::vector<std::uint8_t> own_carry_;
    std::string loading_;
    bool boss_choice_ = false;           // the relay holds the barrier for a boss fight: A wait, B alone
    bool boss_wait_sent_ = false;        // A was sent (the question stays for B)
    std::vector<std::string> boss_names_; // the BARRIER_WAIT's names

    // Join / co-arrival.
    std::vector<std::uint8_t> fallback_;
    std::optional<bool> expected_kuzuhamon_;
    bool earned_kuzuhamon_ = false;
    void accept_earned_kuzuhamon(bool granted);
    // This member's last relay grant. The fallback is always its solo load
    // in slot zero, even when its destination assigned a different slot.
    bool own_kuzuhamon_ = false;
    std::string fallback_stage_; // the stage fallback_ was taken in (a traveller's is not the joined one)
    std::optional<wire::StateData> stashed_state_;
    std::optional<wire::BarrierOk> stashed_ok_; // the join ended (NEW) during the own load step
    wire::ChunkAssembler assembler_;
    std::uint32_t state_first_ = 0, state_last_ = 0;
    std::map<std::uint32_t, std::uint64_t> replay_fingerprints_;
    bool ready_sent_ = false;
    bool resyncing_ = false;            // RESYNC: the catch-up ends as a member again, without a JOIN
    std::optional<Unresumed> unresumed_; // the relay gave the resync up while its replay runs (on_welcome)
    bool resume_after_load_ = false;    // not resumed while a stage loaded: RESUME names that stage once it is there
    std::optional<std::uint32_t> resync_lead_; // a LEAD_FROM the resync's replay reached (the partner left meanwhile)
    std::uint8_t alone_pending_ = 0;    // taken out of the group: the others' players to remove at a membership-safe step
    std::uint64_t replayed_steps_ = 0;
    double replay_seconds_ = 0;
    double catch_up_started_ = 0;
    double starved_ = 0, starved_since_ = 0; // catch-up time spent waiting for ticks (not part of the wall-clock rate)
    std::uint32_t gap_traced_ = 0xFFFFFFFFu; // the tick a catch-up waits for, traced once

    // Party follow: the open offer (`left`: its seconds not shown yet), the
    // popup on screen, the running request.
    struct FollowOffer {
        std::uint32_t id = 0, member = 0;
        std::string name, stage;
        double seconds = 20, left = 20;
    };
    std::optional<FollowOffer> follow_offer_;
    std::optional<FollowPrompt> follow_prompt_;
    std::optional<FollowRequest> follow_request_;
    bool follow_popup_ = true, follow_blocked_ = false;
    // The popup went: the lobby engine keeps neutral pads until A, B and
    // START were all up once.
    bool follow_release_ = false;
    std::uint32_t answered_rules_{}; // last answered relay question, never a gate arrival
    // A request ended on its way: the failed join's own notices say nothing
    // new (until the DISSOLVE).
    bool follow_quiet_ = false;

    // menu_yield: the last KNOCK, whether the last step held a due JOIN / LEAVE
    // / HOME (event_held_; a JOIN among them: join_held_), since when the own
    // JOIN waits while observing (-1: not), the running attempt.
    static constexpr double kKnockAge = 3.0, kYieldLimit = 15.0, kYieldRest = 5.0;
    std::uint32_t knock_inst_ = 0, knock_visit_ = 0;
    std::string knock_name_;
    double knock_at_ = -100;
    bool event_held_ = false, join_held_ = false;
    double own_join_held_since_ = -1;
    double yield_since_ = -1, yield_wanted_at_ = -100;
    std::uint64_t yield_steps_ = 0;
    bool yield_told_ = false;
    bool yield_start_up_ = true; // (START masked until it was up once)

    // Reports.
    std::uint8_t state_flags_ = 0xFF;
    std::uint64_t state_context_ = 0;
    double state_sent_at_ = -100;
    bool state_pending_ = false;
    double presence_at_ = -100;
    // PRESENCE2 (round 60): the hub takes it, the last PRESENCE / PRESENCE2
    // sent, the warp counter and the figure's place after the last live step.
    static constexpr float kWarpStep = 24.0f; // units in one step: no walk or run moves this far
    bool presence_v2_ = false;
    std::optional<wire::Presence> presence_sent_;
    std::uint8_t warp_ = 0;
    std::uint64_t figure_serial_ = 0;
    bool figure_known_ = false;
    float figure_x_ = 0, figure_y_ = 0, figure_z_ = 0;
    // A departure (HEADING: the stage's NEXTSTAGE is due) or a barrier hides
    // the member until the next stage load (the load serial moves on), at
    // most kDepartingLimit: nothing visible goes at the place it leaves from.
    static constexpr double kDepartingLimit = 10.0;
    bool departing_ = false;
    std::uint64_t departing_serial_ = 0;
    double departing_at_ = 0;
    // PRESENCE2's clock: the time of the last live step on a steady field
    // grid (one field after the step before, at most kStepSlack behind the
    // wall clock), so the packets' times are spaced like their places at
    // any picture rate; after kStepStale without a step, the poll time.
    static constexpr double kStepSlack = 0.05, kStepStale = 0.1;
    double step_at_ = -100;
    // The own gesture as the lobby's presence names it: what the engine link
    // showed last, and its start (or get-up) on the step clock, taken once so
    // the name stays the same for the whole gesture (gesture_name.hpp).
    GestureShown gesture_shown_;
    std::uint32_t gesture_at_ms_ = 0;
    // The visit's gestures (protocol 62): each slot's newest message (due: not
    // handed to the game yet, take_gestures), and what stays of the own player.
    struct GestureNews {
        GestureMessage message;
        bool due = true;
    };
    struct OwnGesture {
        int id = 0;
        std::uint32_t tick = 0;
    };
    std::array<std::optional<GestureNews>, 4> gesture_news_;
    std::optional<OwnGesture> own_gesture_;
    std::vector<wire::RunTotalsOf> run_totals_; // the visit's rows, one of each member

    // Pacing and lag (INSTANCE_INFO's and WORLD_NOTICE's lagging members).
    PaceController pace_;
    Frontier frontier_{true};
    bool rollback_enabled_ = false, rollback_started_ = false;
    bool rollback_pass_ = false, rollback_sampled_ = false, rollback_backlog_ = false, rollback_changed_ = false;
    std::uint64_t rollback_sample_step_{};
    TickPads rollback_tick_{};
    bool rollback_event_ = false;
    std::deque<OwnPad> lead_pads_; // already displayed when the relay let the leader play alone
    double held_present_ = 0; // present_accumulator's last value (held while no step runs)
    std::set<std::uint32_t> lagging_members_;
    // The AFK mark: this machine's player, what the last PRESENCE2 that went
    // out said of it, and INSTANCE_INFO's away members.
    bool away_ = false, away_told_ = false;
    std::set<std::uint32_t> away_members_;
    // Round I1a: the world (19.18). The instance this engine is in (BARRIER_OK),
    // its host, how this member came into it (the toast waits for
    // INSTANCE_INFO), the relay's description of it, the members' flags.
    wire::Settings visit_settings_{}; // Last accepted world, including the host run on a local barrier timeout.
    std::uint32_t wid_ = 0, host_ = 0;
    std::optional<wire::Arrival> arrival_pending_;
    wire::Visibility arrival_visibility_{};
    std::optional<wire::InstanceInfo> instance_;
    std::map<std::uint32_t, std::uint8_t> member_flags_;
    std::map<std::uint32_t, std::uint32_t> styles_;
    std::vector<std::uint32_t> entrances_;
    bool instance_gone_ = false;      // the local way home is due (19.6.10)
    bool leave_wanted_ = false;       // a *Leave instance* waiting until the INTENT can go
    std::string gone_notice_;         // its text once the departure ran
    std::string host_away_name_;      // WORLD_NOTICE host_away: the running line's host and its end (-1: none)
    double host_away_until_ = -1;
    std::uint32_t ended_by_ = 0;      // WORLD_NOTICE ended's member: its "left." right after says nothing new
    double join_toast_due_ = -1;      // the JOIN's toast waits for INSTANCE_INFO until then (-1: none)
    // The level sync's texts (level_texts).
    std::optional<std::string> level_arrival_; // an arrival as a guest whose text is due: its first sentence ("": a co-arrival, its toast said it)
    bool level_told_ = false;         // the player was last told that he plays lowered
    bool level_passed_ = false;       // "You are above <host>'s range now." was said in this instance
    LevelFacts level_at_barrier_;     // the own slot's at the last barrier (the text of the way home)
    bool test_answer_cut_armed_ = false, test_answer_cut_fired_ = false; // (test_arm_answer_cut, development builds)
    // (SessionConfig::test_stall: 0 none yet, 1 due at the end of this poll, 2 dropping the holds of the next poll, 3 done.)
    int test_stall_phase_ = 0;
    int test_stall_dropped_ = 0;
    std::uint8_t own_box_ = 1;
    // Round I1b: go along (session_go.cpp).
    std::vector<GoOffer> go_offers_;
    GoState go_state_ = GoState::none;
    std::uint16_t go_offer_ = 0;        // the offer of the own request
    std::uint32_t go_target_ = 0;       // its first entrant when it was made (the texts)
    std::string go_target_stage_;       // where they were (the loading line, the refusal)
    double go_parked_at_ = -1;          // the GO's barrier parked since (-1: none)
    bool go_back_asked_ = false;        // the host's "End the instance for everyone?" is up
    std::uint16_t go_cancelled_offer_ = 0; // the own Cancel's offer until the relay answers it (a cancel may cross the stamp)
    std::string go_offer_stage_;        // the own request's offer: its stage as last heard while open ("went on to")
    bool hello_seen_ = false;
    double welcome_at_ = -100; // the first WELCOME (the members named right after it are no news)
    double last_tick_at_ = 0;
    double now_ = 0;
    double last_poll_at_ = -1;  // the previous poll (a PING waited at most the gap since)
    double poll_gap_ = 0;
    std::array<double, 31> pass_waits_{};
    std::size_t pass_wait_count_ = 0;

    // Room story (8.3). A counter line is the engine line its growth is made
    // in: the visit (base = the counters at the visit's start), a fork's child
    // from its fork (its id comes with REASSIGN), a parent line closed at a
    // fork (its final growth is sent until the server took it).
    struct CounterLine {
        std::uint32_t inst = 0, visit = 0;
        bool awaiting_id = false;
        std::map<std::int32_t, std::int32_t> base, taken;
        std::optional<std::map<std::int32_t, std::int32_t>> final_growth;
    };
    // Two confirmed stories (19.8.4): the own (owner = this member) and the
    // current visit's owner's (`confirmed_`, the pending set's base; the own
    // at home). visit_owner_ is that owner's key.
    std::optional<engine::RoomStory> own_confirmed_;
    std::optional<engine::RoomStory> confirmed_;
    std::pair<std::uint32_t, std::uint8_t> visit_owner_{0, 1};
    std::vector<CounterLine> lines_;
    std::deque<wire::Story> story_in_flight_;
    std::set<std::int32_t> refused_flags_, refused_folder_; // not sent again before the next barrier
    std::uint8_t refused_phase_ = 0;
    engine::StoryDelta story_last_;
    double story_sent_at_ = -100, story_checked_at_ = -100;
    // A STORY_ACK said wait / not_member: the pending set goes again at this
    // time even if it did not change (0: none due).
    double story_retry_at_ = 0;
    // Round G-core: the Game Start waits for the confirmed story (hold_for_story).
    bool story_hold_ = false;
    // Round G-core: "<host>'s story moved on" once per visit (inst, visit) of a guest.
    std::optional<std::pair<std::uint32_t, std::uint32_t>> moved_on_noticed_;

    struct VrMember {
        std::uint32_t inst{}, visit{};
        VrPoseTrack track;
    };
    std::map<std::uint32_t, VrMember> vr_members_;
    struct RemoteStyle {
        wire::StyleMessage message;
        double received_at{};
    };
    std::map<std::uint32_t, RemoteStyle> remote_styles_;
    std::vector<wire::Social> social_;
    std::map<std::uint32_t, RemoteMember> remote_;
    PresenceTracks tracks_;
    std::map<std::uint32_t, std::string> names_;
    std::vector<std::string> notices_;
    // Release 0.2.6: the chat. A line waits for its CHAT_RESULT (req: a
    // random start, then one up per line; the same req when it goes again
    // after a reconnect).
    struct ChatPending {
        wire::ChatSend line;
        double sent_at = 0;
    };
    chat::Log chat_log_;
    chat::Current chat_current_;
    chat::TabState chat_tab_;
    std::optional<int> gesture_ask_; // take_gesture_ask
    std::vector<ChatPending> chat_pending_;
    std::uint32_t chat_req_ = 0;
    std::string chat_last_whisperer_, chat_whisper_partner_;
    bool chat_global_ = true;
    bool chat_resend_due_ = false; // a WELCOME after a reconnect: the waiting lines go again
    // Release 0.2.6: the small party (the relay's last PARTY_STATE), the shown
    // invite (id 0: none) and the last one answered here (a state the relay
    // sent before the answer reached it does not show it again; forgotten at
    // the next state without it and at every WELCOME: the relay numbers its
    // invites from 1 again after a restart).
    wire::PartyState party_;
    PartyInvite party_invite_;
    std::uint32_t party_answered_ = 0;
    // The players this machine blocked in this session (the relay's answer to
    // /block, lower case; its /unblock answer takes the name out): their
    // invites are not shown (the relay keeps such an invite open until it runs
    // out, and a reconnect's state brings it again).
    std::vector<std::string> party_blocked_;
    std::vector<PartySent> party_sent_; // P2: the invites sent from here, oldest first
    // Release 0.2.6 (GM4): STAFF_DONE answers made while the link was down (the
    // oldest dropped past kStaffUnsent), sent after the next WELCOME.
    static constexpr std::size_t kStaffUnsent = 64;
    std::vector<wire::StaffDoneMsg> staff_unsent_;
    std::vector<wire::StaffOpMsg> staff_held_; // STAFF_OP that came in a UI stage (stagIS*), at most kStaffUnsent
    std::optional<wire::StaffLoad> staff_load_;
    bool staff_resend_due_ = false;
    // GM4b: take_staff_applied's ids (nobody takes them without an online character).
    static constexpr std::size_t kStaffApplied = 64;
    std::vector<std::uint32_t> staff_applied_;
    bool kit_changed_ = false;
    // GM4's review: the ids of the own final answers this session gave (live,
    // held or at a resync's end; newest last, the oldest dropped past
    // kStaffAnswered, more than the engine's ring of 16 holds).
    static constexpr std::size_t kStaffAnswered = 64;
    std::vector<std::uint32_t> staff_answered_;
    bool engine_replaced_ = false;
    bool own_step_ = false;    // own_step()
    std::uint64_t visits_ = 0; // visits()

    // Network facts and the input latency (net_stats.hpp).
    // Round J: the checkpoints (6.13.4) and the join from one (6.13.5).
    bool hub_checkpoints_ = false;           // the hub's WELCOME has flag 4
    std::optional<std::uint32_t> load_end_;  // K: the visit's ticks up to its load end
    std::uint32_t next_statehash_ = 0;       // the next checkpoint period's tick
    bool checkpoint_asked_ = false;          // CHECKPOINT_ASK: upload at the next state-safe tick
    bool periodic_asked_ = false;            // CHECKPOINT_ASK periodic: upload with the next STATEHASH (an agreed tick)
    bool from_checkpoint_ = false;           // this catch-up started from a checkpoint
    std::optional<std::uint32_t> joined_tick_; // this member's own JOIN in this visit (joined_tick())
    double rebuild_ms_ = 0;                  // its rebuild (snapshot, load ticks, apply, hash)
    // Round J's review: writing the tick state failed in this visit (a
    // TickStateError: a node, closure or bank outside the serializer's
    // lists); no STATEHASH or upload until the next visit (before, the error
    // left after_step and closed every member's game in the same tick).
    bool checkpoints_off_ = false;
    bool load_end_told_ = false;             // a solo leader's load_end_only STATEHASH went out
    // The hash of this tick's STATEHASH, for an upload in the same tick (no second hash).
    std::optional<std::pair<std::uint32_t, std::uint64_t>> tick_hash_;
    // Protocol 48: the check ticks of this member's checkpoint uploads whose
    // NETFP has not gone out yet (it goes out when the tick is executed,
    // wire::kReadyCheckTicks; ascending, a few) and, as a joiner from a
    // checkpoint, the check tick its READY waits for.
    std::vector<std::uint32_t> check_fp_ticks_;
    std::optional<std::uint32_t> ready_check_tick_;
    // DW4_TRACE_TICKSTATE_EVERY (development builds): the dumps after a JOIN
    // go on until this tick.
    std::uint32_t trace_dump_until_ = 0;

    NetStats stats_;
    NetView net_;
    std::uint64_t steps_ = 0;       // live steps run (the latency's step count)
    std::size_t backlog_runs_ = 0;  // passes that ran a backlog without pictures
    Mode traced_mode_ = Mode::connecting;
    double window_at_ = -100;
    double log_window_at_ = -100;
    double tcp_checked_at_ = -100;
    LatencyWindow log_window_;  // the windows since the last log line
    LinkSample link_sample_;
    OnlineLog* online_log_ = nullptr;
};

} // namespace dw4::game::online
