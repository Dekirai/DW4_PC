#pragma once

// The engine as the DW4R2 client drives it: the calls of docs/SEAMLESS.md 7
// that the client relies on. The game implements it on dw4::engine::Engine
// (engine_adapter.hpp; the membership API of section 7 is detected at compile
// time, so the client builds before the membership lane is joined), the tests
// on a deterministic fake engine.
//
// Live steps run in the host loop (pictures, audio, achievements); the client
// only runs replay steps itself (catch-up). Every call that changes the
// simulation is made between steps, at a step every member makes it.
#include "dw4/engine/online.hpp"
#include "dw4/engine/online_departure.hpp"
#include "dw4/engine/online_story.hpp"
#include "dw4/engine/timed_run.hpp"
#include "dw4/pad.hpp"
#include "gesture_table.hpp"
#include "wire.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace dw4::game::online {

// Engine::take_split (7.3): a fork decided inside the simulation in the
// step just run.
struct SplitInfo {
    std::uint8_t leavers{}; // the side that leaves the instance id (the relay's leaver mask, the child)
    bool in_stage{};
    bool local_leaves{};    // this copy is on that side
};

// Engine::take_heading (5.2): an exit this copy takes, one to two seconds
// before its barrier (HEADING lets the server hold a co-arrival).
struct HeadingInfo {
    std::string stage;
    int point{};
    // Round I1b (19.30.5): the slots the exit port asked on the mat for this
    // departure that stay (HEADING's asked mask).
    std::uint8_t asked{};
};

// What a member shows the others (PRESENCE, name tags; PRESENCE2, the ghost
// figures of the hub stages). Read from the engine, never written to it.
struct PresenceFacts {
    bool in_stage = false; // false: title screens, loading
    float x{}, y{}, z{}, yaw{};
    int species{}, level{}, hp{}, max_hp{}, mp{}, max_mp{};
    bool defeated = false, hidden = false;
    // PRESENCE2: `figure_hidden` is `hidden` without the windows (a status
    // or shop window only makes the member `busy`: its figure stands where
    // it is), or the player model not shown (before its entry); the motion
    // clip its figure plays and whether that loops; the weapon package it
    // holds (POWERSOCKETNAME[0], empty: none).
    bool figure_hidden = false, busy = false;
    std::string clip;
    bool clip_loops = true;
    std::string weapon;
    // The gesture the own figure shows (EngineHooks::gesture; id 0: none). The
    // session puts its name with the start on its step clock in `clip`'s place.
    GestureShown gesture;
};

// The level sync as one slot plays it now (GameSystem::Stats): the session's
// texts. The own level is the player's real one; the cap follows the order
// (EngineLink::guest_level) only at a safe step.
struct LevelFacts {
    int own{}; // 0: no player ready there
    int cap{}; // 0: own values
    bool lowered() const { return cap > 0 && own > cap; } // as Stats::lowered
    int played() const { return lowered() ? cap : own; }
};

// What a BARRIER_OK decides for the engines of the visit it starts: the relay's
// part of engine::OnlineRules, which the load snapshot holds and from which
// every later joiner replays. The one list of these rules: set_barrier puts
// them into a load, restore into a snapshot (put_rules in engine_adapter.cpp).
// A new one is a field here and a line in of() and in put_rules.
struct VisitRules {
    std::uint8_t equip_any{};   // a bit per slot of the new visit
    engine::BonusRates bonus{}; // the event's rates
    engine::GuestLevel guest_level{}; // the level sync's order
    std::uint8_t kuzuhamon{};
    static VisitRules of(const wire::BarrierOk& ok) { return {ok.equip_any, ok.bonus, ok.guest_level, ok.kuzuhamon}; }
};

class EngineLink {
public:
    virtual ~EngineLink() = default;
    // A redirect while observing may have no local stage load before its snapshot.
    virtual void expect_world(const wire::BarrierOk&) {}

    // ---- facts after a step
    virtual std::string stage() const = 0;
    // Engine::pending_stage (7.3): the stage a NEXTSTAGE of the last step
    // waits to load; nothing while none is pending.
    virtual std::optional<std::string> pending_stage() const = 0;
    // The entrance point of the pending stage (PLAYERPOINT's generate point).
    virtual int pending_point() const = 0;
    // False on an engine without the membership API: the client then never
    // parks at a barrier and reports each stage load afterwards.
    virtual bool supports_barriers() const = 0;
    // Counts the stage loads (StageSnapshot::serial): it changes in the load
    // step.
    virtual std::uint64_t load_serial() const = 0;
    // The running visit's load snapshot (raw: the leader's real values;
    // canonical: presentation-only fields zeroed, 6.8).
    virtual std::vector<std::uint8_t> snapshot_bytes(bool canonical) const = 0;
    virtual std::uint64_t net_fingerprint() = 0;
    virtual const engine::timed::State* timed_run() const { return nullptr; }
    virtual engine::timed::Lobby timed_choice() { return {}; }
    virtual void timed_notice(const engine::timed::Rules&, std::uint8_t) {}
    virtual void timed_clock(std::uint32_t, std::uint32_t) {}
    virtual bool timed_start(const engine::timed::Rules&) { return false; }
    virtual bool membership_safe() const = 0;
    virtual bool joinable(wire::NotJoinable& reason) const = 0;
    virtual bool boss_lock() const = 0;
    virtual std::uint64_t session_context_hash() const = 0;
    virtual std::uint8_t alive_mask() const = 0;
    // The instance's present slots as the engine has them (OnlineRules::present).
    virtual std::uint8_t present_mask() const = 0;
    // Protocol 58: the original shared status window (START) is open, as a
    // lone player's is outside the hub stages; other programs (a shop) do not
    // count. Read by Session::menu_yield.
    virtual bool shared_status_open() const { return false; }
    virtual std::vector<std::uint8_t> carry(int slot) const = 0;
    virtual std::optional<SplitInfo> take_split() = 0;
    virtual std::optional<HeadingInfo> take_heading() { return std::nullopt; }
    virtual PresenceFacts presence(int slot) const = 0;
    // The level sync: the stage group's order as the engine has it (a barrier
    // without an answer and a member who goes on alone keep it), and how a
    // slot plays now. The defaults: an engine without it (test fakes).
    virtual engine::GuestLevel guest_level() const { return {}; }
    virtual std::uint32_t bridge_progress() const { return 0; }
    virtual void merge_bridge(std::uint32_t) {}
    // The event's rates as the engine has them (an own load after a join that ended with its connection takes them over, 19.15).
    virtual engine::BonusRates bonus_rates() const { return {}; }
    virtual LevelFacts level_facts(int slot) const {
        (void)slot;
        return {};
    }
    // The level up to which the slot's items count (the order's grade), when
    // something it wears or bought counts less than at home
    // (engine::items_count_less); 0: everything counts in full. Many table
    // look-ups: for an arrival, not for every step.
    virtual int items_capped_at(int slot) const {
        (void)slot;
        return 0;
    }
    // The engine's story values (FLAG, FLAGFOLDER, COUNTER; SEAMLESS.md 8.3):
    // the pending set against the confirmed room story comes from them.
    virtual engine::StoryValues story_values() const { return {}; }
    // Round I1b (docs/SEAMLESS.md 19.7.4): in a hub stage, the destination
    // the own player's next confirming press would start (the lobby gate's
    // destination select, the return mat), for the gate form's input hold.
    // The default: an engine without it (test fakes) names none.
    virtual std::optional<engine::DepartureChoice> pending_departure_choice() const { return std::nullopt; }

    // ---- changes between steps
    // A replay step (catch-up): the step, the picture's traversal, the music
    // position (the sound rendered and dropped); no port events.
    virtual void replay_step(const std::array<PadSample, 4>& pads) = 0;
    // A fresh engine from snapshot bytes (the running one is dropped first;
    // never two engines at once). False on damaged bytes. `rules`: the visit
    // that starts with this load has these instead of the snapshot's own (a
    // failed join's fallback, whose BARRIER_OK names them). They go into the
    // snapshot before the engine takes it, so the load, the running engine and
    // snapshot_bytes, the upload, agree; set on the engine after the restore
    // they would be missing in the upload.
    // Otherwise the relay's visit-start mask must match the donor's bytes.
    virtual bool restore(std::span<const std::uint8_t> snapshot, const VisitRules* rules = nullptr,
                         std::uint8_t authorized_kuzuhamon = 0) = 0;
    virtual void set_replay(bool on) = 0;
    // The online rules for a member in `slot` (session start, after every
    // restore): rules on, console reset off, cheats from the room.
    virtual void start_online(int own_slot, std::uint8_t present) = 0;
    virtual void set_equip_any(int, bool) {}
    virtual void set_kuzuhamon(int, bool) {}
    virtual void set_split_identity(int slot) = 0; // -1: an observer keeps the side that keeps the instance id
    virtual void set_fork_sides(std::span<const wire::Fork> forks) = 0;
    // join_redirect is local: only the fallback NEW made here from an
    // authenticated JOIN after a staff departure may redirect its HOME.
    virtual void set_barrier(const wire::BarrierOk& decision, bool join_redirect = false) = 0;
    // False when the carry could not be decoded (damaged bytes from the
    // network): the join is dropped, alike on every member (the same bytes).
    // `spawn`: the JOIN's spawn (engine::kJoinSpawnEntrance, or 0-3 for a
    // 0.2.6 travel: next to that slot's player).
    virtual bool join_player(int slot, std::span<const std::uint8_t> carry, int entrance_point, int spawn, bool kuzuhamon = false) = 0;
    // A travel JOIN `waited` ticks after its tick still waits for a member
    // ready to stand next to (engine::kJoinSpawnWaitTicks at most). The
    // default: an engine without it (test fakes) never waits.
    virtual bool join_spawn_waits(int spawn, std::uint32_t waited) const {
        (void)spawn, (void)waited;
        return false;
    }
    // The member a travel JOIN would stand next to now (-1: the entrance
    // point; the session's trace reads it). The default: none.
    virtual int join_anchor(int spawn) const {
        (void)spawn;
        return -1;
    }
    virtual void remove_player(int slot) = 0;
    // A LEAVE reached its tick but waits for a membership-safe step (6.5):
    // the slot plays the neutral, connected pad and its prompts and windows
    // take the leader's pad meanwhile.
    virtual void mark_leaving(int slot) = 0;
    virtual void intent(int slot, wire::IntentKind kind, int argument) = 0;
    // Round I1a (docs/SEAMLESS.md 19.6.5, 19.6.10): HOME for a slot mask (the
    // home departure; a fork of ForkKind::home for part of the present
    // slots) and the local way home of a solo engine whose instance is gone.
    // The defaults: an engine without them (test fakes) does nothing.
    virtual void home(std::uint8_t mask) { (void)mask; }
    virtual bool depart_home() { return false; }
    // The same for an engine that stands at a stage change already (its
    // instance went while it waited at the barrier): the pending stage and
    // point become the lobby's, as a departure home would have set them.
    // Before the BARRIER; false without a pending stage.
    virtual bool pending_home() { return false; }
    // Round I1b (docs/SEAMLESS.md 19.30.7): GO for a slot mask, every GO of a
    // step together (Engine::online_go: the exit's departure to `stage` and
    // `point` taken as named, a fork of ForkKind::go for part of the present
    // slots). Returns whether this copy departs. The default: an engine
    // without it (test fakes) does nothing.
    virtual bool go(std::uint8_t mask, const std::string& stage, int point) {
        (void)mask, (void)stage, (void)point;
        return false;
    }
    // Round I1b's scenario hooks (development builds only, the TEST event,
    // wire.hpp TestHook): before a step, at a tick every member applies. The
    // default: an engine without them (test fakes) does nothing.
    virtual void test_hook(int slot, wire::TestHook hook, int argument) { (void)slot, (void)hook, (void)argument; }
    // Release 0.2.6, the GM tools: a STAFF event (wire.hpp), before a step at
    // its tick on every member (`late`: the ticks since that tick); the
    // engine queues it until its slot is staff-safe (Engine::online_staff).
    // The default: an engine without it (test fakes) does nothing.
    virtual void set_bonus_rates(engine::BonusRates) {}
    // A LEVEL_CAP event, before a step at its tick on every member
    // (Engine::set_guest_level). The session's trace line:
    // "level_cap inst=I visit=V tick=T cap=33 grade=30 host=0 flags=1", with
    // " (replay)" as BONUS. The default: an engine without it.
    virtual void set_guest_level(const engine::GuestLevel& level) { (void)level; }
    virtual void staff(const wire::Event& event, std::uint32_t late) { (void)event, (void)late; }
    // Release 0.2.6 (GM4): the staff ops the engine finished since the last
    // call, in order (Engine::take_staff_results: the slot, STAFF_DONE's
    // fields; moved too). The session sends the own slot's after every live
    // step and before every restore (a fresh engine has none), and drops a
    // replayed step's (mostly answers given before; a resync's end answers
    // the ones it never gave from staff_finished). The default: none.
    // `op`: the op's kind (StaffOpKind; not on the wire): GM4b's named list
    // keeps the applied data ops.
    struct StaffFinished {
        int slot{};
        wire::StaffDoneMsg done;
        std::uint8_t op{};
    };
    virtual std::vector<StaffFinished> take_staff_results() { return {}; }
    // The 0.2.6 security round (relay-1, Engine::staff_hand_back): when a JOIN
    // or a co-arrival replaces this engine, the slot's waiting ops end as
    // moved (take_staff_results gives them); the count. The default: none.
    virtual engine::SpawnRead prepare_spawn(int) { return engine::SpawnRead::present; }
    virtual int staff_hand_back(int slot) {
        (void)slot;
        return 0;
    }
    // GM4's review: the slot's last final results as the engine's state holds
    // them (OnlineRules::staff.done, at most kStaffRing, oldest first; never
    // moved), simulation state: after a resync they include the ops its
    // replay ran first and those a checkpoint's state finished without a step
    // here. The default: none.
    virtual std::vector<StaffFinished> staff_finished(int slot) const {
        (void)slot;
        return {};
    }
    // Presentation (the go-along notice waits for it, 19.30.6): the slot's own
    // scene (a talk, a map recorder) runs.
    virtual bool own_scene(int slot) const {
        (void)slot;
        return false;
    }
    // Presentation only: whose camera the picture uses (a defeated member
    // watches the nearest living member).
    virtual void set_view_slot(int slot) = 0;

    // ---- Round J: the tick state (docs/SEAMLESS.md 6.13). The defaults are
    // an engine without one (test fakes): never state-safe, no checkpoints.
    virtual bool state_safe() const { return false; }
    virtual bool load_ended() const { return false; } // the visit reached its load end
    virtual std::vector<std::uint8_t> save_tick_state(bool canonical) { (void)canonical; return {}; }
    virtual std::uint64_t tick_state_hash() { return 0; }
    // "" applied; else the section that failed ("header", "topology", ...).
    virtual std::string apply_tick_state(std::span<const std::uint8_t> bytes, std::uint8_t authorized_kuzuhamon = 0) {
        (void)bytes, (void)authorized_kuzuhamon;
        return "unsupported";
    }
    // The scene traversal every step has after it, by the host's picture or
    // between two steps of one pass: it is simulation (4.2). A tick state is
    // taken in after_step, before the traversal of the last step, so an engine
    // rebuilt from one makes it up before its next step (6.13.2 step 6). The
    // default: an engine whose steps need none.
    virtual void traverse_scene() {}
};

// Hub and UI stages (2): stagML02, stagML11-14 and every stagIS*. Solo
// instances, never joined, not logged.
bool is_hub_stage(std::string_view stage);
// The UI stages among them (every stagIS*: the title, the character select,
// the save room, the call shop, the staff roll, the other menu stages).
bool is_ui_stage(std::string_view stage);
// Round I1a (19.5.4): the stage names a script chunk mentions (the Lua
// string constants "stagML11", "stag0102", "dng101b1", ...): true when it
// names at least one and every one is a hub stage, i.e. an exit mat's
// funcStageChange leads home whichever of its calls runs.
bool chunk_leads_home(std::string_view chunk);

} // namespace dw4::game::online
