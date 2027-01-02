// Release 0.2.6, the GM tools inside the engine (026_GM_design.md 3.1, 5, 11;
// 026_PLAN.md 1.2, 1.6), step GM3a: the staff state's bytes (snapshot 45, a
// 44 state reads it empty), the queue (one per slot, moved / expired, the
// barrier's remap) on an engine without data, and - with the game data
// (argument 1, the CMake cache value DW4_TEST_DATA) - give device / disk /
// key item, the staff-safe hold (an own status window), the expiry of a
// presence op and the LEAVE's moved in stag0101 with two members: the host
// and a second engine restored from the host's load snapshot with the same
// pads and ops stay net-fingerprint-equal every step, tick-state-equal and
// give the same results at the same frames. GM3b: bits / bank / X-Data,
// level (the owner's rule, now, lower with the skill clamp, another form),
// heal, card, form, drop and teleport in a second stag0101 run, the same way.
// GM3c: one-hit / God (refused with two members, on alone, God at
// change_hp, cleared in the step a JOIN applies; without data: their
// lifetime across barriers and the invariant), skill, boost, device remove,
// HP / MP, disk set in a third run, the same way; then the fork sides: a
// third engine restored from the same snapshot takes the other side of an
// in-stage fork, so the ops waiting for the forked-off slot end as moved on
// one side and apply on the other. GM3d as the 0.2.6 security round
// (relay-1, 026_SECURITY_carry.md) left it: the carry holds no staff part (a
// carry with bytes after the record is refused, T1); a co-arrival starts with
// none; the queue rests from the stage request to the load step; the
// hand-back (Engine::staff_hand_back) ends a slot's waiting ops as moved;
// with data, a gift that lands in the step right before the park reaches a
// new group in the carried player only, an op waiting at the park is handed
// back (T3) and applies once there when the relay stamps it again, a second
// member of that group equal; a forged carry is dropped by two engines
// alike (T1) and a JOIN purges what a host planted for its slot (T2).
// Release 0.3.0, the level sync: a lowered guest's record and carry, and in a
// fourth run the numbers of level, skill, heal and HP / MP, are in the
// player's own scale.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/gear.hpp"
#include "dw4/engine/level_sync.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/engine/online_membership.hpp"
#include "dw4/engine/random.hpp"
#include "dw4/engine/state_archive.hpp"
#include "dw4/engine/tick_state.hpp"
#include "dw4/save_data.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace dw4::engine {
void serialize(StateArchive& a, StaffState& v); // save_state.cpp
void serialize(StateArchive& a, StaffOp& v);
void serialize(StateArchive& a, StaffDone& v);
}

namespace {
using namespace dw4::engine;
using dw4::PadSample;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

std::vector<std::uint8_t> staff_bytes_of(StaffState staff) {
    std::vector<std::uint8_t> out;
    StateArchive a(out);
    serialize(a, staff);
    return out;
}

StaffOp op_of(std::uint32_t id, int slot, StaffOpKind op, std::int32_t a = 0, std::int32_t b = 0, std::int32_t c = 0, std::int32_t d = 0) {
    return {id, std::uint8_t(slot), std::uint8_t(op), a, b, c, d, 0};
}

// The int-026 carry's staff part (a ring, then waiting ops) after a carry's
// bytes: what a modified client could append (relay-1). Empty, it is 8 zero
// bytes.
std::vector<std::uint8_t> with_staff_part(std::vector<std::uint8_t> bytes, std::vector<StaffDone> ring, std::vector<StaffOp> ops) {
    std::vector<std::uint8_t> part;
    StateArchive a(part);
    a.io(ring);
    a.io(ops);
    bytes.insert(bytes.end(), part.begin(), part.end());
    return bytes;
}

bool carry_refused(std::span<const std::uint8_t> bytes) {
    try {
        (void)decode_carry(bytes);
    } catch (const std::exception&) {
        return true;
    }
    return false;
}

// As GameEngineLink::join_player (game/online/engine_adapter.cpp): the JOIN
// event's carry is decoded, or every engine drops that JOIN alike.
bool join_bytes(Engine& engine, int slot, std::span<const std::uint8_t> bytes) {
    PlayerCarry carry;
    try {
        carry = decode_carry(bytes);
    } catch (const std::exception&) {
        return false;
    }
    engine.online_join_player(slot, carry, 0);
    return true;
}

bool logged(const Engine& engine, const std::string& text) {
    const auto& lines = engine.log_lines();
    return std::any_of(lines.begin(), lines.end(), [&](const std::string& line) { return line.find(text) != std::string::npos; });
}

// ---------------------------------------------------------------------------
// Bytes
// ---------------------------------------------------------------------------
void staff_bytes() {
    StageSnapshot s;
    s.stage = "stag0101";
    s.frame = 1234;
    s.online.enabled = true;
    s.online.present = 0b0011;
    s.random_wait_min = 120.0f;
    const auto plain = encode_snapshot_as(s, 45);
    // A version 44 state: the 45 bytes without the staff state and the loot
    // boxes' classic_keeper (one byte; no player slots here), under the number 44.
    const auto empty_tail = staff_bytes_of({});
    auto v44 = plain;
    v44.resize(v44.size() - empty_tail.size() - 1);
    v44[0] = 44;
    check(v44 == encode_snapshot_as(s, 44), "the 44 layout is the 45 one without its end");
    const auto from44 = decode_snapshot(v44);
    check(from44.online == s.online && from44.online.staff.empty() && from44.random_wait_min == 120.0f, "a version 44 state loads, its staff state empty");
    {
        auto old_list = s;
        old_list.classic_keeper = true; // (D14: a 44 state's presses met the keeper's old list)
        old_list.classic_xdata = true;  // (and the X-Data shop's old prices)
        check(encode_snapshot(from44) == encode_snapshot(old_list), "and encodes as a current state");
    }
    // A full staff state survives the bytes.
    s.cheats.play_rules = play_rule::kOnline;
    s.online.staff.one_hit = 0b0001;
    s.online.staff.god = 0b0010;
    s.online.staff.auto_revive = 0b1000;
    s.online.staff.pending.push_back(op_of(70, 1, StaffOpKind::give_device, 0, 10, 50, 2));
    s.online.staff.pending.back().waited = 42;
    s.online.staff.pending.push_back(op_of(71, 0, StaffOpKind::heal));
    for (std::uint32_t i = 0; i < kStaffRing; ++i)
        s.online.staff.done[1].push_back({100 + i, std::uint8_t(StaffOpKind::give_disk), std::uint8_t(StaffResult::applied), 0, std::int32_t(i)});
    s.online.staff.done[3].push_back({9, std::uint8_t(StaffOpKind::give_device), std::uint8_t(StaffResult::applied), std::uint8_t(StaffWhere::bank), -5});
    const auto bytes = encode_snapshot(s);
    const auto back = decode_snapshot(bytes);
    check(back.online == s.online && back.online.staff == s.online.staff, "the staff state survives the bytes (pending, rings, flags)");
    check(encode_snapshot(back) == bytes, "decode + encode gives the same bytes");
    const auto v48 = encode_snapshot_as(s, 48);
    check(v48.size() == v44.size() + staff_bytes_of(s.online.staff).size() + 2 + 24 + 1 + 6,
          "staff state and keeper in 45, equipment mask in 46, event rates in 47 and 48, the X-Data shop's prices and the level sync's order in 48");
    // No GameSystem here. Version 49 adds just the play byte in Cheats,
    // before the pads, so only the older layout can be shortened to 44.
    const auto from48 = decode_snapshot(v48);
    const auto v49 = encode_snapshot_as(s, 49);
    check(v49.size() == v48.size() + 1 && bytes.size() == v49.size() + 3 && back.cheats.play_rules == play_rule::kOnline &&
              from48.cheats.play_rules == 0 && from48.online.staff == s.online.staff,
          "the play byte in 49 leaves the 48 staff state intact");
    auto old = v48;
    old.resize(v44.size());
    old[0] = 44;
    check(old == v44, "the populated staff tail leaves the 44 prefix intact");
    const auto old_back = decode_snapshot(old);
    check(old_back.online.staff.empty() && old_back.stage == "stag0101" && old_back.online.present == 0b0011, "its 44 form reads the staff state empty");
    // Damaged staff bytes are refused: a ring above 16, an op of slot 4.
    auto ring17 = s;
    ring17.online.staff.done[1].push_back({999, 1, 1, 0, 0});
    bool refused_ring = false;
    try {
        (void)decode_snapshot(encode_snapshot(ring17));
    } catch (const std::exception&) {
        refused_ring = true;
    }
    check(refused_ring, "a staff ring of 17 is refused");
    auto slot4 = s;
    slot4.online.staff.pending[0].slot = 4;
    bool refused_slot = false;
    try {
        (void)decode_snapshot(encode_snapshot(slot4));
    } catch (const std::exception&) {
        refused_slot = true;
    }
    check(refused_slot, "a staff op of slot 4 is refused");
    // The 0.2.6 security round (relay-1): the carry holds player bytes only.
    // The int-026 layout's staff part after the record, empty (8 zero bytes)
    // or with a ring and an op, is refused (T1, the bytes).
    PlayerCarry carry;
    carry.slot.joined = true;
    carry.slot.digimon = "p_agumon";
    carry.record = {1, 2, 3};
    const auto carry_bytes = encode_carry(carry);
    check(!carry_refused(carry_bytes) && encode_carry(decode_carry(carry_bytes)) == carry_bytes, "a carry survives its bytes");
    const auto empty_part = with_staff_part(carry_bytes, {}, {});
    check(empty_part.size() == carry_bytes.size() + 8 && carry_refused(empty_part), "the int-026 layout's empty staff part (8 zero bytes) is refused");
    check(carry_refused(with_staff_part(carry_bytes, s.online.staff.done[1], {s.online.staff.pending[0]})),
          "a staff part with a ring and a waiting op is refused");
    auto one_more = carry_bytes;
    one_more.push_back(0);
    check(carry_refused(one_more), "any byte after the record is refused");
    check(staff_presence_op(std::uint8_t(StaffOpKind::heal)) && staff_presence_op(std::uint8_t(StaffOpKind::drop)) &&
              staff_presence_op(std::uint8_t(StaffOpKind::teleport)) && staff_presence_op(std::uint8_t(StaffOpKind::one_hit)) &&
              staff_presence_op(std::uint8_t(StaffOpKind::god)) && !staff_presence_op(std::uint8_t(StaffOpKind::give_device)) &&
              !staff_presence_op(std::uint8_t(StaffOpKind::set_level)),
          "the presence ops: heal, drop, teleport, one-hit, God");
}

// ---------------------------------------------------------------------------
// The queue without data (no stage: nothing is staff-safe, so every op waits)
// ---------------------------------------------------------------------------
GameSystem::PlayerSlot joined_player(const char* digimon) {
    GameSystem::PlayerSlot p;
    p.joined = true;
    p.digimon = digimon;
    return p;
}

void queue_without_data() {
    Engine engine{dw4::MountedResources{}};
    auto* sys = engine.get<GameSystem>();
    sys->players[0] = joined_player("p_agumon");
    sys->players[2] = joined_player("p_dorumon");
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0101;
    // (A ring as earlier ops would have left it.)
    rules.staff.done[2].push_back({50, std::uint8_t(StaffOpKind::give_disk), std::uint8_t(StaffResult::applied), 0, 3});
    engine.set_online(rules);
    check(!engine.staff_safe(0, false) && !engine.staff_safe(2, false), "no stage: no slot is staff-safe");
    // An op for a slot that is not present ends at once as moved (not in a ring).
    engine.online_staff(op_of(1, 1, StaffOpKind::give_disk, 3, 1));
    auto results = engine.take_staff_results();
    check(results.size() == 1 && results[0].first == 1 && results[0].second.id == 1 && results[0].second.result == std::uint8_t(StaffResult::moved),
          "an op for an absent slot: moved");
    check(engine.online().staff.pending.empty() && engine.online().staff.done[1].empty(), "nothing waits, no ring entry");
    // Waiting ops; a presence op expires after 600 steps, a data op waits on.
    engine.online_staff(op_of(2, 0, StaffOpKind::heal));
    engine.online_staff(op_of(3, 0, StaffOpKind::give_disk, 3, 1));
    engine.online_staff(op_of(4, 2, StaffOpKind::give_disk, 4, 1));
    engine.online_staff(op_of(5, 2, StaffOpKind::heal));
    // GM4's review: one op runs once. A faulty relay's second of an id that
    // waits (3) or is in a ring (50) is dropped without an answer; a moved id
    // (1, in no ring) may come again.
    engine.online_staff(op_of(3, 0, StaffOpKind::give_disk, 3, 1));
    engine.online_staff(op_of(50, 0, StaffOpKind::give_disk, 3, 1));
    check(engine.online().staff.pending.size() == 4 && engine.take_staff_results().empty(), "an id that waits or is in a ring is dropped, unanswered");
    engine.online_staff(op_of(1, 1, StaffOpKind::give_disk, 3, 1));
    results = engine.take_staff_results();
    check(results.size() == 1 && results[0].second.id == 1 && results[0].second.result == std::uint8_t(StaffResult::moved),
          "a moved id comes again (moved again: its slot is still absent)");
    std::array<PadSample, 4> pads{};
    std::uint64_t expired_at = 0;
    for (std::uint32_t i = 0; i <= kStaffExpiryTicks + 1; ++i) {
        const auto frame = engine.frame();
        engine.step(pads);
        for (const auto& [slot, done] : engine.take_staff_results())
            if (done.result == std::uint8_t(StaffResult::expired) && !expired_at) expired_at = frame;
    }
    const auto& staff = engine.online().staff;
    check(staff.pending.size() == 2 && staff.pending[0].id == 3 && staff.pending[1].id == 4, "the presence ops expired, the data ops wait on");
    check(staff.pending[0].waited == kStaffExpiryTicks + 2, "a waiting op counts its steps");
    check(staff.done[0].size() == 1 && staff.done[0][0].id == 2 && staff.done[0][0].result == std::uint8_t(StaffResult::expired) &&
              staff.done[2].size() == 2 && staff.done[2][1].id == 5 && staff.done[2][1].result == std::uint8_t(StaffResult::expired),
          "the expired ops are in their slots' rings");
    check(expired_at != 0, "the expiry came in the step whose pass found the op 600 steps old");
    // The barrier: the players move (old 0 -> 1, old 2 -> 0, a co-arrival at 3), their rings and ops with them;
    // the co-arrival starts with none (the security round: its own engine handed its waiting ops back as moved).
    BarrierResult barrier;
    barrier.decision = Decision::new_instance;
    barrier.slot_map = {1, -1, 0, -1};
    PlayerCarry carry;
    carry.slot = joined_player("p_vmon");
    barrier.co_arrivals.push_back({3, carry});
    barrier.own_slot = 0;
    barrier.rules.enabled = true;
    engine.request_stage("stagxx01");
    engine.set_barrier(barrier);
    for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
    check(!engine.barrier_set() && engine.online().present == 0b1011, "the barrier applied");
    const auto& moved = engine.online().staff;
    check(moved.done[0].size() == 2 && moved.done[0][0].id == 50 && moved.done[0][1].id == 5 && moved.done[1].size() == 1 && moved.done[1][0].id == 2 &&
              moved.done[3].empty(),
          "the rings follow their players; the co-arrival has none");
    check(moved.pending.size() == 2 && moved.pending[0].id == 3 && moved.pending[0].slot == 1 && moved.pending[1].id == 4 && moved.pending[1].slot == 0,
          "the waiting ops follow their players, in their order; none for the co-arrival");
    check(moved.pending[0].waited == kStaffExpiryTicks + 2, "the queue rested from the stage request to the load step (GM3d)");
    // A LEAVE: the slot's waiting ops end as moved (its ring stays until a new player takes the slot).
    engine.online_remove_player(0);
    results = engine.take_staff_results();
    check(results.size() == 1 && results[0].first == 0 && results[0].second.id == 4 && results[0].second.result == std::uint8_t(StaffResult::moved),
          "a LEAVE ends the slot's waiting op as moved");
    check(engine.online().staff.pending.size() == 1 && engine.online().staff.pending[0].id == 3, "the other slot's op waits on");
    // A dissolve keeps only the own player's (slot 1 -> 0).
    BarrierResult dissolve;
    dissolve.decision = Decision::dissolve;
    dissolve.own_slot = 1;
    dissolve.rules.enabled = true;
    engine.request_stage("stagml11");
    engine.set_barrier(dissolve);
    for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
    const auto& own = engine.online().staff;
    check(own.done[0].size() == 1 && own.done[0][0].id == 2 && own.done[1].empty() && own.done[3].empty() && own.pending.size() == 1 &&
              own.pending[0].id == 3 && own.pending[0].slot == 0,
          "a dissolve keeps the own player's ring and ops in slot 0");
    // GM4's review: in a UI stage (stagIS*) a data op waits (its record is not
    // the one a Game Start loads); a presence op is not held by this rule.
    check(engine.stage_name() == "stagml11" && !engine.staff_op_waits(op_of(8, 0, StaffOpKind::give_disk, 3, 1)),
          "a data op does not wait in the hub for this rule");
    BarrierResult to_title;
    to_title.decision = Decision::dissolve;
    to_title.own_slot = 0;
    to_title.rules.enabled = true;
    engine.request_stage("stagIS10");
    engine.set_barrier(to_title);
    for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
    check(engine.stage_name() == "stagis10" && engine.staff_op_waits(op_of(8, 0, StaffOpKind::give_disk, 3, 1)) &&
              engine.staff_op_waits(op_of(9, 0, StaffOpKind::set_bits, 500)) && !engine.staff_op_waits(op_of(10, 0, StaffOpKind::heal)),
          "in a UI stage a data op waits, a presence op not for this rule");
    check(engine.online().staff.pending.size() == 1 && engine.online().staff.pending[0].id == 3 && engine.take_staff_results().empty(),
          "the waiting data op rode along into the UI stage, unanswered");
    engine.set_online(OnlineRules{});
}

// The 0.2.6 security round (relay-1): the hand-back without data. A JOIN or
// a co-arrival replaces the member's engine: its slot's waiting ops end as
// moved in queue order, the other slots' wait on, the ring and the one-hit /
// God bits stay.
void hand_back_without_data() {
    Engine engine{dw4::MountedResources{}};
    auto* sys = engine.get<GameSystem>();
    sys->players[0] = joined_player("p_agumon");
    sys->players[1] = joined_player("p_dorumon");
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0011;
    rules.staff.done[1].push_back({60, std::uint8_t(StaffOpKind::give_disk), std::uint8_t(StaffResult::applied), 0, 2});
    rules.staff.god = 0b0010;
    engine.set_online(rules);
    engine.online_staff(op_of(1, 1, StaffOpKind::give_disk, 3, 1));
    engine.online_staff(op_of(2, 0, StaffOpKind::give_disk, 3, 1));
    engine.online_staff(op_of(3, 1, StaffOpKind::heal));
    check(engine.online().staff.pending.size() == 3 && engine.take_staff_results().empty(), "three ops wait (no stage)");
    check(engine.staff_hand_back(1) == 2, "the hand-back counts slot 1's two ops");
    const auto results = engine.take_staff_results();
    check(results.size() == 2 && results[0].first == 1 && results[0].second.id == 1 && results[1].first == 1 && results[1].second.id == 3 &&
              results[0].second.result == std::uint8_t(StaffResult::moved) && results[1].second.result == std::uint8_t(StaffResult::moved),
          "they end as moved, in queue order");
    const auto& staff = engine.online().staff;
    check(staff.pending.size() == 1 && staff.pending[0].id == 2, "slot 0's op waits on");
    check(staff.done[1].size() == 1 && staff.done[1][0].id == 60 && staff.god == 0b0010, "the ring and the God bit stay");
    check(logged(engine, "staff hand back: 2 op(s) of slot 1 answered moved (its engine is replaced)"), "the hand-back's log line");
    const auto lines = engine.log_lines().size();
    check(engine.staff_hand_back(1) == 0 && engine.staff_hand_back(-1) == 0 && engine.staff_hand_back(4) == 0 && engine.take_staff_results().empty() &&
              engine.log_lines().size() == lines,
          "nothing more to hand back: no result, no log line");
    engine.set_online(OnlineRules{});
}

// The target slot can be reused before the next safe frame.
void teleport_scope_without_data() {
    Engine engine{dw4::MountedResources{}};
    auto* sys = engine.get<GameSystem>();
    sys->players[0] = joined_player("p_agumon");
    sys->players[1] = joined_player("p_vmon");
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 3;
    engine.set_online(rules);
    engine.online_staff(op_of(520, 0, StaffOpKind::teleport, 1, 1));
    check(engine.online().staff.pending.size() == 1, "an exact teleport waits for its stage");
    engine.online_remove_player(1);
    const auto results = engine.take_staff_results();
    check(results.size() == 1 && results[0].first == 0 && results[0].second.id == 520 &&
              results[0].second.result == std::uint8_t(StaffResult::gone) && engine.online().staff.pending.empty(),
          "the exact teleport ends when its target leaves, before the next occupant of that slot");
    engine.set_online(OnlineRules{});
}

// One-hit / God without data: the invariant and their lifetime across barriers.
void flags_without_data() {
    Engine engine{dw4::MountedResources{}};
    auto* sys = engine.get<GameSystem>();
    sys->players[2] = joined_player("p_agumon");
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0100;
    rules.staff.one_hit = rules.staff.god = rules.staff.auto_revive = 0b0100;
    engine.set_online(rules);
    std::array<PadSample, 4> pads{};
    for (int i = 0; i < 5; ++i) engine.step(pads);
    check(engine.online().staff.one_hit == 0b0100 && engine.online().staff.god == 0b0100, "alone: the flags stay");
    check(engine.one_hit_for(2) && engine.god_for(2) && !engine.one_hit_for(0) && !engine.god_for(0) && !engine.god_for(4),
          "one_hit_for / god_for read the slot's bit");
    // A barrier alone: the flags follow the player (old 2 -> 0).
    BarrierResult alone;
    alone.decision = Decision::new_instance;
    alone.slot_map = {-1, -1, 0, -1};
    alone.rules.enabled = true;
    engine.request_stage("stagxx01");
    // (GM3d: an off needs no staff-safe moment, yet it rests with the queue
    // from the stage request to the load step and goes on in the new slot.)
    engine.online_staff(op_of(90, 2, StaffOpKind::one_hit, 0));
    engine.set_barrier(alone);
    std::size_t resting_results = 0;
    for (int i = 0; i < 40 && engine.barrier_set(); ++i) {
        engine.step(pads);
        resting_results += engine.take_staff_results().size();
    }
    check(!engine.barrier_set() && engine.online().present == 0b0001 && engine.online().staff.one_hit == 0b0001 &&
              engine.online().staff.god == 0b0001 && engine.online().staff.auto_revive == 0b0001,
          "a stage change alone keeps them, with the player's new slot");
    check(resting_results == 0 && engine.online().staff.pending.size() == 1 && engine.online().staff.pending[0].slot == 0,
          "an off queued at the stage request rests until the load step, then waits in the new slot");
    engine.step(pads);
    const auto off = engine.take_staff_results();
    check(off.size() == 1 && off[0].first == 0 && off[0].second.id == 90 && off[0].second.result == std::uint8_t(StaffResult::applied) &&
              engine.online().staff.one_hit == 0 && engine.online().staff.god == 0b0001,
          "and applies in the first step after it");
    // The return home (the story replaced) clears them.
    BarrierResult home;
    home.decision = Decision::dissolve;
    home.own_slot = 0;
    home.story_mode = StoryMode::replace;
    home.story = RoomStory{};
    home.rules.enabled = true;
    engine.request_stage("stagml11");
    engine.set_barrier(home);
    for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
    check(!engine.barrier_set() && engine.online().staff.one_hit == 0 && engine.online().staff.god == 0 &&
              engine.online().staff.auto_revive == 0, "the return home clears them");
    // A barrier with a co-arrival: two members, cleared.
    auto again = engine.online();
    again.staff.one_hit = again.staff.god = 0b0001;
    engine.set_online(again);
    BarrierResult with;
    with.decision = Decision::new_instance;
    with.slot_map = {0, -1, -1, -1};
    PlayerCarry carry;
    carry.slot = joined_player("p_vmon");
    with.co_arrivals.push_back({1, carry});
    with.rules.enabled = true;
    engine.request_stage("stagxx01");
    engine.set_barrier(with);
    for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
    check(!engine.barrier_set() && engine.online().present == 0b0011 && engine.online().staff.one_hit == 0 && engine.online().staff.god == 0,
          "a co-arrival clears them at the barrier");
    // The invariant: flags with two members present are cleared by the next step.
    auto two = engine.online();
    two.staff.one_hit = two.staff.god = 0b0001;
    engine.set_online(two);
    engine.step(pads);
    check(engine.online().staff.one_hit == 0 && engine.online().staff.god == 0, "two present: the next step clears them");
    // A LEAVE of the flagged slot ends its bits.
    auto alone_again = engine.online();
    alone_again.present = 0b0001;
    alone_again.staff.one_hit = 0b0001;
    engine.set_online(alone_again);
    engine.online_remove_player(0);
    check(engine.online().staff.one_hit == 0, "a LEAVE ends the slot's flags");
    engine.set_online(OnlineRules{});
}

// The bytes an upload of `slot` holds now (GameEngineLink::character_record):
// made on a copy, the engine stays as every member has it.
using RecordBytes = std::array<std::uint8_t, dw4::save::kRecordSize>;
RecordBytes record_bytes(Engine& engine, int slot) {
    GameSystem copy = *engine.get<GameSystem>();
    return dw4::save::encode(copy.make_record(engine, slot));
}
dw4::save::Record record_of(Engine& engine, int slot) { return dw4::save::decode(record_bytes(engine, slot)); }

// The level sync: the save and the carry of a slot that plays with a cap. No
// tables here, as while a stage loads: the stored own maxima must do.
void own_scale_without_data() {
    Engine engine{dw4::MountedResources{}};
    auto* sys = engine.get<GameSystem>();
    auto& p = sys->players[1];
    p = joined_player("p_agumon");
    p.stats.ready = true;
    p.stats.level = 300;
    p.stats.exp = GameSystem::level_start_exp(300);
    p.stats.skill.fill(2000);
    p.upcnt[0] = 100;
    p.hp = p.max_hp = p.stats.real_max_hp = 54071;
    p.mp = p.max_mp = p.stats.real_max_mp = 900;
    p.wazalist = p.real_wazalist = {14, 23};
    const auto own = record_bytes(engine, 1);
    // The slot as set_level_cap leaves it at 33 / 30 (only that function writes a cap in the game).
    p.stats.level_cap = 33;
    p.stats.grade_cap = 30;
    p.hp = p.max_hp = 2713;
    p.mp = p.max_mp = 120;
    p.wazalist = {11, 20};
    check(p.stats.lowered() && record_bytes(engine, 1) == own, "full HP and MP: a lowered player's record is the own one, byte for byte");
    const auto real = sys->real_player(1);
    check(real.stats.level_cap == 0 && real.stats.grade_cap == 0 && !real.stats.lowered() && real.wazalist == p.real_wazalist &&
              real.hp == 54071 && real.max_hp == 54071 && real.mp == 900 && real.max_mp == 900,
          "real_player: the slot in the own scale");
    check(p.stats.level_cap == 33 && p.hp == 2713 && p.max_hp == 2713, "the live slot keeps its cap");
    // The carry takes the slot with its scale along: the next engine can save and convert it.
    const auto carry = decode_carry(encode_carry(engine.carry_player(1)));
    check(carry.slot.stats.level_cap == 33 && carry.slot.stats.grade_cap == 30 && carry.slot.stats.real_max_hp == 54071 &&
              carry.slot.stats.real_max_mp == 900 && carry.slot.max_hp == 2713 && carry.slot.real_wazalist == p.real_wazalist,
          "the carry's bytes hold the cap and the own maxima");
    sys->players[2] = carry.slot;
    check(record_bytes(engine, 2) == own, "the record from the carried slot: the same bytes");
    // A share of HP and MP; the maxima, the level and the skills never move.
    p.hp = 1004;
    p.mp = 44;
    auto record = record_of(engine, 1);
    check(record.hp == 20010 && record.max_hp == 54071 && record.mp == 330 && record.max_mp == 900 && record.level == 300,
          "37 percent: the same share of the own maxima");
    p.hp = 1;
    p.mp = 0;
    record = record_of(engine, 1);
    check(record.hp == 20 && record.mp == 0, "1 HP: above 0; no MP stays none");
    p.hp = 0;
    record = record_of(engine, 1);
    check(record.hp == 0 && record.max_hp == 54071, "0 HP stays 0, the own maximum with it");
    // A loaded record is in the own scale, also before the tables are there.
    sys->apply_record(engine, 3, dw4::save::decode(own), false);
    const auto& loaded = sys->players[3];
    check(loaded.stats.level_cap == 0 && loaded.stats.real_max_hp == loaded.max_hp && loaded.stats.real_max_mp == loaded.max_mp &&
              loaded.max_hp == 54071,
          "a loaded record: no cap, its maxima are the own ones");
}

// ---------------------------------------------------------------------------
// With the game data: stag0101, two members
// ---------------------------------------------------------------------------
struct Result {
    std::uint64_t frame{};
    int slot{};
    StaffDone done;
    bool operator==(const Result&) const = default;
};

struct Run {
    std::uint64_t start{};
    std::vector<std::uint8_t> load_bytes;
    std::map<std::uint64_t, std::uint64_t> fingerprints, hashes;
    std::map<std::uint64_t, std::vector<std::uint8_t>> states; // (the first few, for the sections of a difference)
    std::vector<Result> results;
    // What the script saw (the host's run).
    int disk3_base = -1, disk5_base = -1, key_base = -1, key1_own_base = -1, weapon_rows = 0;
    bool safe_at_batch{}, window0{}, window1{}, window1_leave{};
    std::uint64_t window0_closed = 0, window1_closed = 0;
    std::vector<ItemDevice> devices1, devices0, bank0;
    int disk3_after = -1, disk4_0 = -1, disk4_1 = -1, disk5_after = -1, key1_after = -1, key1_own_after = -1, key2_after = -1;
    StaffState staff_end;
    std::map<std::string, std::int64_t> seen; // (GM3b: what the host saw, by name)
    std::optional<PlayerCarry> carry;         // (GM3c: slot 1 before its LEAVE, for its JOIN)
    std::optional<dw4::save::Record> equipment; // the loadout before an atomic refusal or repeated grant
};
using Script = void (*)(Engine&, std::uint64_t, std::array<PadSample, 4>&, Run&, bool);

constexpr std::uint64_t kEdit = 600, kBatch = 1000, kOpen0 = 1100, kHold = 1160, kOpen1 = 1800, kExpire = 1860, kClose1 = 2600,
                        kOpen1b = 3000, kWaitLeave = 3060, kLeave = 3100, kAbsent = 3110, kEnd = 3200;

bool pressed(std::uint64_t frame, std::uint64_t at) { return frame >= at && frame < at + 3; }

// The same on both engines: the pads and the ops by frame (before the step of `frame`).
void script(Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads, Run& r, bool host) {
    namespace b = dw4::pad_button;
    auto* sys = engine.get<GameSystem>();
    for (int s = 0; s < 2; ++s) pads[std::size_t(s)].connected = (engine.online().present & (1u << s)) != 0;
    if (frame == kEdit) {
        // Slot 0: the Device Folder full, the bank one short.
        auto& p0 = sys->players[0];
        while (p0.devices.size() < 36) p0.devices.push_back(ItemDevice{0, 50, false, 1, 0});
        while (p0.bank_devices.size() < 95) p0.bank_devices.push_back(ItemDevice{2, 7, false, 0, 3});
    }
    if (frame == kBatch) {
        if (host) {
            r.disk3_base = sys->players[1].disk_count(3);
            r.key_base = sys->flag_folder.count(1) ? sys->flag_folder[1] : 0;
            r.key1_own_base = sys->players[1].base_flag_folder.count(1) ? sys->players[1].base_flag_folder[1] : 0;
            r.weapon_rows = engine.get<DatabaseManager>()->rows("weapon");
            r.safe_at_batch = engine.staff_safe(0, false) && engine.staff_safe(1, false);
        }
        const int rows = engine.get<DatabaseManager>()->rows("weapon");
        engine.online_staff(op_of(1, 1, StaffOpKind::give_device, 0, 10, 50, 2));   // folder
        engine.online_staff(op_of(2, 0, StaffOpKind::give_device, 1, 5, 0, 0));     // folder full: the bank
        engine.online_staff(op_of(3, 0, StaffOpKind::give_device, 1, 5, 0, 0));     // both full
        engine.online_staff(op_of(4, 1, StaffOpKind::give_device, 0, 276, 0, 0));   // placeholder
        engine.online_staff(op_of(5, 1, StaffOpKind::give_device, 0, 10, 1001, 0)); // +N above 1000
        engine.online_staff(op_of(6, 1, StaffOpKind::give_device, 2, 3, 0, 1));     // Mods on a Board
        engine.online_staff(op_of(7, 1, StaffOpKind::give_device, 3, 3, 5, 0));     // +N on a chip
        engine.online_staff(op_of(8, 1, StaffOpKind::give_device, 0, rows, 0, 0));  // beyond the table
        engine.online_staff(op_of(9, 1, StaffOpKind::give_disk, 3, 5));
        engine.online_staff(op_of(10, 1, StaffOpKind::give_disk, 3, 7));
        engine.online_staff(op_of(11, 1, StaffOpKind::give_disk, 3, 1));            // at 9: full
        engine.online_staff(op_of(12, 1, StaffOpKind::give_disk, 12, 1));           // no such disk
        engine.online_staff(op_of(13, 1, StaffOpKind::give_key_item, 1));
        engine.online_staff(op_of(14, 1, StaffOpKind(99)));                         // unknown op
        engine.online_staff(op_of(15, 1, StaffOpKind::give_device, 4, 1, 0, 0));    // kind 4
    }
    // Slot 0 opens its status window; ops for it wait, one for slot 1 does not.
    if (pressed(frame, kOpen0)) pads[0].buttons |= b::start;
    if (frame == kHold) {
        if (host) r.window0 = engine.own_window_open(0) && !engine.own_window_open(1);
        engine.online_staff(op_of(20, 0, StaffOpKind::give_disk, 4, 1));
        engine.online_staff(op_of(21, 1, StaffOpKind::give_disk, 4, 1));
        engine.online_staff(op_of(22, 0, StaffOpKind::give_key_item, 2));
    }
    for (std::uint64_t at = 1250; at <= 1550; at += 60)
        if (pressed(frame, at)) pads[0].buttons |= b::b;
    if (host && frame > kHold && !r.window0_closed && !engine.own_window_open(0)) r.window0_closed = frame;
    // Both live changes expire. The disk behind them waits for the close.
    if (pressed(frame, kOpen1)) pads[1].buttons |= b::start;
    if (frame == kExpire) {
        if (host) {
            r.window1 = engine.own_window_open(1);
            r.disk5_base = sys->players[1].disk_count(5);
        }
        engine.online_staff(op_of(29, 1, StaffOpKind::god, 0));     // off: no staff-safe moment needed
        engine.online_staff(op_of(30, 1, StaffOpKind::heal));
        engine.online_staff(op_of(33, 1, StaffOpKind::best_equip, -1));
        engine.online_staff(op_of(31, 1, StaffOpKind::give_disk, 5, 2));
        engine.online_staff(op_of(32, 1, StaffOpKind::one_hit, 0)); // off behind them: waits over 600 steps, never expires
    }
    for (std::uint64_t at = kClose1; at <= kClose1 + 300; at += 60)
        if (pressed(frame, at)) pads[1].buttons |= b::b;
    if (host && frame > kClose1 && !r.window1_closed && !engine.own_window_open(1)) r.window1_closed = frame;
    // Slot 1 opens it again and leaves with an op waiting; then an op for the absent slot.
    if (pressed(frame, kOpen1b)) pads[1].buttons |= b::start;
    if (frame == kWaitLeave) {
        if (host) r.window1_leave = engine.own_window_open(1);
        engine.online_staff(op_of(40, 1, StaffOpKind::give_disk, 6, 1));
    }
    if (frame == kLeave) engine.online_remove_player(1);
    if (frame == kAbsent) engine.online_staff(op_of(41, 1, StaffOpKind::give_disk, 6, 1));
}

void step_once(Engine& engine, Run& r, bool host, Script play = script) {
    std::array<PadSample, 4> pads{};
    const auto frame = engine.frame();
    play(engine, frame, pads, r, host);
    for (const auto& [slot, done] : engine.take_staff_results()) r.results.push_back({engine.frame(), slot, done});
    engine.step(pads);
    if (!engine.held()) engine.traverse_scene();
    for (const auto& [slot, done] : engine.take_staff_results()) r.results.push_back({engine.frame(), slot, done});
    r.fingerprints[engine.frame()] = engine.net_fingerprint();
    if (engine.frame() % 30 == 0 && engine.state_safe()) {
        r.hashes[engine.frame()] = engine.tick_state_hash();
        if (r.states.size() < 2 || engine.frame() == kBatch + 20 || engine.frame() == kHold + 20)
            r.states[engine.frame()] = engine.save_tick_state(TickForm::canonical);
    }
}

std::set<std::string> differing_sections(std::span<const std::uint8_t> a, std::span<const std::uint8_t> b) {
    const auto sa = tick_sections(a), sb = tick_sections(b);
    if (sa.size() != sb.size()) return {"section count"};
    std::set<std::string> out;
    for (std::size_t i = 0; i < sa.size(); ++i)
        if (sa[i].tag != sb[i].tag || sa[i].bytes.size() != sb[i].bytes.size() ||
            !std::equal(sa[i].bytes.begin(), sa[i].bytes.end(), sb[i].bytes.begin()))
            out.insert(sa[i].name);
    return out;
}

Run host_run(const std::filesystem::path& data, Script play = script, std::uint64_t end = kEnd, std::uint8_t present = 0b0011) {
    Run r;
    Engine engine(data);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_online_staff_tests_cards");
    // (A session's common sound banks before the stage's, as a restored engine has them: online_tests' cross_online.)
    if (auto* sound = engine.get<SoundManager>()) (void)sound->missing_cues(engine, {});
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    for (int s = 0; s < 4; ++s) sys->players[std::size_t(s)].joined = (present & (1u << s)) != 0;
    OnlineRules rules;
    rules.enabled = true;
    rules.present = present;
    engine.set_online(rules);
    engine.set_split_identity(0);
    engine.request_stage("stag0101");
    while (engine.frame() < end) {
        step_once(engine, r, true, play);
        if (!r.start && engine.stage_name() == "stag0101" && engine.stage_snapshot()) {
            r.start = engine.frame();
            r.load_bytes = engine.snapshot_bytes(SnapshotForm::raw);
        }
        if (engine.frame() == kBatch + 2) {
            r.devices1 = sys->players[1].devices;
            r.devices0 = sys->players[0].devices;
            r.bank0 = sys->players[0].bank_devices;
            r.disk3_after = sys->players[1].disk_count(3);
            r.key1_after = sys->flag_folder.count(1) ? sys->flag_folder[1] : 0;
            r.key1_own_after = sys->players[1].base_flag_folder.count(1) ? sys->players[1].base_flag_folder[1] : 0;
        }
        if (engine.frame() == kOpen1) {
            r.disk4_0 = sys->players[0].disk_count(4);
            r.disk4_1 = sys->players[1].disk_count(4);
            r.key2_after = sys->flag_folder.count(2) ? sys->flag_folder[2] : 0;
        }
        if (engine.frame() == kOpen1b) r.disk5_after = sys->players[1].disk_count(5);
    }
    r.staff_end = engine.online().staff;
    engine.set_online(OnlineRules{});
    return r;
}

Run restored_run(const std::filesystem::path& data, const Run& host, Script play = script, std::uint64_t end = kEnd, int identity = 0) {
    Run r;
    Engine engine(data);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_online_staff_tests_cards");
    engine.restore(decode_snapshot(host.load_bytes));
    if (!engine.held()) engine.traverse_scene();
    engine.set_split_identity(identity);
    r.start = engine.frame();
    check(r.start == host.start, "the restored engine starts at the host's load snapshot");
    while (engine.frame() < end) step_once(engine, r, false, play);
    r.staff_end = engine.online().staff;
    engine.set_online(OnlineRules{});
    return r;
}

const Result* result_of(const Run& r, std::uint32_t id) {
    for (const auto& x : r.results)
        if (x.done.id == id) return &x;
    return nullptr;
}

bool is(const Run& r, std::uint32_t id, StaffResult result, std::uint64_t frame = 0) {
    const auto* x = result_of(r, id);
    return x && x->done.result == std::uint8_t(result) && (frame == 0 || x->frame == frame);
}

// The restored engine against the host: equal every step, the same results at the same frames.
void same_runs(const Run& a, const Run& b, std::size_t min_steps, std::size_t min_hashes) {
    std::size_t compared = 0, differ = 0;
    for (const auto& [frame, fp] : b.fingerprints) {
        const auto it = a.fingerprints.find(frame);
        if (it == a.fingerprints.end()) continue;
        ++compared;
        if (it->second != fp && !differ++) std::cout << "    first net fingerprint difference at " << frame << '\n';
    }
    std::size_t hashes = 0, hash_differ = 0;
    for (const auto& [frame, h] : b.hashes) {
        const auto it = a.hashes.find(frame);
        if (it == a.hashes.end()) continue;
        ++hashes;
        if (it->second != h && hash_differ++ < 6) {
            std::cout << "    tick state difference at " << frame;
            const auto sa = a.states.find(frame), sb = b.states.find(frame);
            if (sa != a.states.end() && sb != b.states.end())
                for (const auto& name : differing_sections(sa->second, sb->second)) std::cout << ' ' << name;
            std::cout << '\n';
        }
    }
    std::cout << "  restored engine: " << compared << " steps, " << hashes << " tick state hashes compared\n";
    check(compared > min_steps && differ == 0, "the restored engine's net fingerprints equal the host's every step");
    check(hashes > min_hashes && hash_differ == 0, "and its tick state hashes");
    check(b.results == a.results, "the same results at the same frames");
    check(b.staff_end == a.staff_end, "the same staff state at the end");
}

// /bestequip on the guest. The viewer's identity and the host's equipment
// permission must have no effect. Only compare the portions of the record
// under this operation's control (the game clock continues running).
bool same_gear(const dw4::save::Record& x, const dw4::save::Record& y) {
    return x.base_skill == y.base_skill && x.devices == y.devices && x.power_socket == y.power_socket &&
           x.main_slot == y.main_slot && x.sub_slot == y.sub_slot && x.power_pocket == y.power_pocket && x.main_pocket == y.main_pocket;
}

void script_equip(Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads, Run& run, bool) {
    pads[0].connected = pads[1].connected = true;
    if (frame < kBatch || frame > kBatch + 4) return;
    auto* sys = engine.get<GameSystem>();
    auto& p = sys->players[1];
    auto& host = sys->players[0];
    auto* actor = engine.get<ModelCtrlManager>()->find(p.digimon, 1);
    check(actor && engine.staff_safe(1, true), "best equip: a live guest");
    constexpr auto best = StaffOpKind::best_equip;
    static_assert(int(best) == 19);
    if (frame == kBatch) {
        const auto* hand = p.power_socket.empty() ? nullptr : p.device(p.power_socket[0]);
        check(hand && hand->type == 0, "best equip: the guest starts armed");
        const int weapon = hand->record;
        p.devices = {{0, weapon, true, 0, 0, true}};
        p.bank_devices = {{0, weapon, false, 0, 0, true}};
        p.power_socket = {0, -1, -1};
        p.main_slot = p.sub_slot = {-1};
        p.power_pocket.assign(5, -1);
        p.main_pocket.assign(5, -1);
        engine.set_equip_any(0, true);
        host.devices.resize(36, ItemDevice{0, weapon});
        host.bank_devices.clear();
        for (int s : {0, 1}) {
            auto& member = sys->players[std::size_t(s)];
            member.stats.level = 100;
            member.stats.exp = GameSystem::level_start_exp(100);
            member.stats.skill.fill(1);
            sys->recalc_player(engine, s);
            sys->store_species(s);
            auto* active = engine.get<ModelCtrlManager>()->find(member.digimon, s);
            check(active && engine.staff_safe(s, true), "best equip: both players are present");
            active->seq_name = "SQ_WAIT";
        }
        run.equipment = record_of(engine, 0);
        engine.online_staff(op_of(601, 1, StaffOpKind::give_device, 0, weapon, 10)); // ordinary /giveitem
        engine.online_staff(op_of(602, 1, StaffOpKind::give_device, 0, weapon, 0, 0x10)); // obsolete marker
        engine.online_staff(op_of(603, 1, best, -2));
        engine.online_staff(op_of(604, 1, best, 6));
        engine.online_staff(op_of(605, 0, best, -1));
        engine.online_staff(op_of(608, 1, best, -1, 1));
        engine.online_staff(op_of(609, 1, best, -1, 0, 1));
        engine.online_staff(op_of(610, 1, best, -1, 0, 0, 1));
    } else if (frame == kBatch + 1) {
        check(p.devices.size() == 2 && !p.devices[1].flag && p.power_socket[1] == -1, "ordinary gift stays in the bag");
        check(same_gear(*run.equipment, record_of(engine, 0)) && host.bank_devices.empty(),
              "full bag: no partial gear, skill gain or bank fallback");
        run.equipment = record_of(engine, 1);
        actor->panel_open = true;
        const auto grant = op_of(606, 1, best, -1);
        engine.online_staff(grant);
        engine.online_staff(grant);
    } else if (frame == kBatch + 2) {
        check(!result_of(run, 606) && same_gear(*run.equipment, record_of(engine, 1)), "open panel defers the entire grant");
        actor->panel_open = false;
        actor->seq_name = "SQ_WAIT";
    } else if (frame == kBatch + 3) {
        const auto layout = gear::current(p);
        check(std::ranges::all_of(layout, [](int i) { return i >= 0; }) && gear::check(engine, p, layout).empty(),
              "all three weapons, Core, Board and ten Mods fit the guest");
        check(p.devices.size() == 19 && p.devices[0].favorite && !p.devices[0].flag && !p.devices[1].flag &&
                  p.devices[1].value == 10 && p.bank_devices.size() == 1 && p.bank_devices[0].favorite,
              "17 new devices, starter favorite, ordinary gift and bank preserved");
        run.equipment = record_of(engine, 1);
        actor->seq_name = "SQ_WAIT";
        engine.online_staff(op_of(606, 1, best, -1)); // duplicate after success
        engine.online_staff(op_of(607, 1, best, -1)); // a fresh request reuses the same pieces
    } else {
        check(same_gear(*run.equipment, record_of(engine, 1)), "a repeated grant preserves every device, socket and skill");
    }
}

void staff_equip(const std::filesystem::path& data) {
    const auto a = host_run(data, script_equip, kBatch + 40);
    check(a.results.size() == 10 && is(a, 601, StaffResult::applied) && is(a, 605, StaffResult::full) &&
              is(a, 606, StaffResult::applied, kBatch + 3) && is(a, 607, StaffResult::applied, kBatch + 4),
          "best equip: wait for idle and answer each id once");
    for (auto id : {602u, 603u, 604u, 608u, 609u, 610u})
        check(is(a, id, StaffResult::invalid), "reject obsolete marker and malformed best equip operations");
    for (auto id : {606u, 607u})
        check(result_of(a, id)->done.where == std::uint8_t(StaffWhere::none) && result_of(a, id)->done.value == GameSystem::skill_limit(100),
              "best equip reports the current form's cap");
    same_runs(a, restored_run(data, a, script_equip, kBatch + 40, 1), 500, 10);
}

void staff_ops(const std::filesystem::path& data) {
    const Run a = host_run(data);
    check(a.start != 0 && !a.load_bytes.empty(), "the host has its load snapshot");
    std::cout << "  stag0101: load snapshot at " << a.start << ", staff-safe at the batch " << a.safe_at_batch << ", window 0 open "
              << a.window0 << " closed at " << a.window0_closed << ", window 1 open " << a.window1 << " closed at " << a.window1_closed
              << ", " << a.results.size() << " results\n";
    for (const auto& x : a.results)
        std::cout << "    op " << x.done.id << " slot " << x.slot << " frame " << x.frame << " result " << int(x.done.result) << " where "
                  << int(x.done.where) << " value " << x.done.value << '\n';
    // Give device, disk, key item (all in the batch's step: both slots staff-safe).
    check(a.safe_at_batch, "both members are staff-safe at the batch");
    const std::uint64_t batch = kBatch + 1;
    const ItemDevice weapon{0, 10, false, 2, 50};
    check(is(a, 1, StaffResult::applied, batch) && result_of(a, 1)->done.where == std::uint8_t(StaffWhere::folder) &&
              result_of(a, 1)->done.value == std::int32_t(weapon.pack()),
          "give device: into the folder, its packed word");
    check(!a.devices1.empty() && a.devices1.back().type == 0 && a.devices1.back().record == 10 && a.devices1.back().value == 50 &&
              a.devices1.back().rank == 2 && !a.devices1.back().flag,
          "the weapon is the folder's last device (+50, Mods 2)");
    check(is(a, 2, StaffResult::applied, batch) && result_of(a, 2)->done.where == std::uint8_t(StaffWhere::bank) && a.devices0.size() == 36 &&
              a.bank0.size() == 96 && a.bank0.back().type == 1 && a.bank0.back().record == 5,
          "a full folder: into the bank");
    check(is(a, 3, StaffResult::full, batch), "folder and bank full: full");
    for (const std::uint32_t id : {4u, 5u, 6u, 7u, 8u, 12u, 14u, 15u}) check(is(a, id, StaffResult::invalid, batch), "op " + std::to_string(id) + ": invalid");
    check(a.weapon_rows > 276 && a.weapon_rows < 1000, "the weapon table's rows");
    check(a.disk3_base >= 0 && a.disk3_base < 4, "disk 3 starts below 4");
    check(is(a, 9, StaffResult::applied, batch) && result_of(a, 9)->done.value == a.disk3_base + 5, "give disk: the count + 5");
    check(is(a, 10, StaffResult::applied, batch) && result_of(a, 10)->done.value == 9, "give disk: at most 9");
    check(is(a, 11, StaffResult::full, batch) && a.disk3_after == 9, "give disk at 9: full");
    check(is(a, 13, StaffResult::applied, batch) && result_of(a, 13)->done.value == (a.key1_own_base ? 0 : 1) && a.key1_own_after == 1,
          "give key item to a guest: its own story's FLAGFOLDER entry (BASE_FLAGFOLDER)");
    check(a.key1_after == a.key_base, "a guest's key item never reaches the common FLAGFOLDER (the host's story)");
    // The hold: slot 0's ops wait for its window, in their order; slot 1's applies at once.
    check(a.window0, "slot 0's status window is open (its own)");
    check(is(a, 21, StaffResult::applied, kHold + 1), "an op for slot 1 does not wait for slot 0's window");
    const auto* w20 = result_of(a, 20);
    const auto* w22 = result_of(a, 22);
    check(w20 && w22 && w20->done.result == std::uint8_t(StaffResult::applied) && w22->done.result == std::uint8_t(StaffResult::applied),
          "slot 0's ops applied");
    check(a.window0_closed > kHold && w20->frame == a.window0_closed + 1 && w22->frame == w20->frame && w20 < w22,
          "after its window closed, in the step after, in their order");
    check(a.disk4_0 >= 1 && a.disk4_1 >= 1 && a.key2_after == 1, "their effects (slot 0's key item: the common FLAGFOLDER)");
    // The expiry and the op behind it.
    check(a.window1, "slot 1's status window is open");
    check(is(a, 29, StaffResult::applied, kExpire + 1) && result_of(a, 29)->done.value == 0, "God off applies at once under the open window");
    check(is(a, 30, StaffResult::expired, kExpire + kStaffExpiryTicks + 1), "a heal waits 600 steps and expires");
    check(is(a, 33, StaffResult::expired, kExpire + kStaffExpiryTicks + 1), "a queued loadout expires too");
    const auto* w31 = result_of(a, 31);
    check(w31 && w31->done.result == std::uint8_t(StaffResult::applied) && w31->done.value == a.disk5_base + 2 && a.disk5_after == a.disk5_base + 2 &&
              a.window1_closed > kClose1 && w31->frame == a.window1_closed + 1,
          "the disk behind it applies after the window closed");
    const auto* w32 = result_of(a, 32);
    check(w32 && w32->done.result == std::uint8_t(StaffResult::applied) && w32->frame == w31->frame && w31 < w32,
          "one-hit off behind them: in its place, after the window, not expired");
    // The LEAVE.
    check(a.window1_leave, "slot 1's window open again");
    check(is(a, 40, StaffResult::moved, kLeave), "the LEAVE ends its waiting op as moved");
    check(is(a, 41, StaffResult::moved, kAbsent), "an op for the absent slot: moved at once");
    // The rings (every result but moved, at most 16 per slot).
    const auto& rings = a.staff_end.done;
    std::vector<std::uint32_t> ids0;
    for (const auto& d : rings[0]) ids0.push_back(d.id);
    check(ids0 == std::vector<std::uint32_t>{2, 3, 20, 22}, "slot 0's ring");
    check(rings[1].size() == kStaffRing && rings[1].back().id == 32 &&
              std::none_of(rings[1].begin(), rings[1].end(), [](const StaffDone& d) { return d.result == std::uint8_t(StaffResult::moved); }),
          "slot 1's ring: the last 16, no moved");
    check(a.staff_end.pending.empty(), "nothing waits at the end");
    // The restored engine: equal every step, the same results at the same frames.
    same_runs(a, restored_run(data, a), 3000, 50);
}

// ---------------------------------------------------------------------------
// GM3b: bits / bank / X-Data, level, heal, card, form, drop, teleport
// ---------------------------------------------------------------------------
constexpr std::uint64_t kSet = 600, kOps = 1000, kKo = 1100, kEnd2 = 1300;

float player_distance(const Engine& engine, int a, int b) {
    const auto* models = engine.get<ModelCtrlManager>();
    const auto* ra = models ? models->player(a) : nullptr;
    const auto* rb = models ? models->player(b) : nullptr;
    if (!ra || !rb || !ra->node || !rb->node) return -1.0f;
    const float dx = ra->node->matrix(3, 0) - rb->node->matrix(3, 0), dz = ra->node->matrix(3, 2) - rb->node->matrix(3, 2);
    return std::sqrt(dx * dx + dz * dz);
}

void script_b(Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads, Run& r, bool host) {
    auto* sys = engine.get<GameSystem>();
    auto& p0 = sys->players[0];
    auto& p1 = sys->players[1];
    for (int s = 0; s < 2; ++s) pads[std::size_t(s)].connected = (engine.online().present & (1u << s)) != 0;
    if (frame == kSet) {
        p1.bits = 100;
        p1.bank_bits = 50;
        p1.xdata = 10;
        p1.stats.skill[0] = 400; // (above level 10's limit, 300)
        p0.hp = 1;
        if (host) {
            r.seen["level0"] = p0.stats.level;
            r.seen["level1"] = p1.stats.level;
            r.seen["card3"] = p0.cards.count(3) ? p0.cards[3] : 0;
            r.seen["form5"] = p0.base_isuse.count(5) ? p0.base_isuse[5] : 0;
            r.seen["form6"] = p0.base_isuse.count(6) ? p0.base_isuse[6] : 0;
            r.seen["species0"] = p0.stats.species;
            r.seen["distance"] = std::int64_t(player_distance(engine, 0, 1) * 100.0f);
        }
    }
    if (frame == kOps) {
        if (host) r.seen["safe"] = engine.staff_safe(0, true) && engine.staff_safe(1, true);
        engine.online_staff(op_of(101, 1, StaffOpKind::set_bits, 5000, 0, 0));
        engine.online_staff(op_of(102, 1, StaffOpKind::set_bits, 20000000, 0, 1)); // add: the limit
        engine.online_staff(op_of(103, 1, StaffOpKind::set_bits, -100, 1, 1));     // the bank: not below 0
        engine.online_staff(op_of(104, 1, StaffOpKind::set_bits, 12345, 2, 0));    // X-Data: at most 9,999
        engine.online_staff(op_of(105, 1, StaffOpKind::set_bits, 1, 3, 0));        // no such amount
        engine.online_staff(op_of(106, 0, StaffOpKind::set_level, 20, -1, 0));     // the owner's rule: the EXP only
        engine.online_staff(op_of(107, 1, StaffOpKind::set_level, 10, -1, 1));     // now
        engine.online_staff(op_of(108, 0, StaffOpKind::card, 3));
        engine.online_staff(op_of(109, 0, StaffOpKind::card, 3));                  // owned already
        engine.online_staff(op_of(110, 0, StaffOpKind::card, 999));                // no such row
        engine.online_staff(op_of(111, 0, StaffOpKind::form, 5));
        engine.online_staff(op_of(112, 0, StaffOpKind::form, 16));                 // no such form
        engine.online_staff(op_of(113, 1, StaffOpKind::set_level, 5, -1, 0));      // lower: at once, the skills clamped
        engine.online_staff(op_of(114, 0, StaffOpKind::set_level, 3, 6, 0));       // a form not reached
        engine.online_staff(op_of(115, 0, StaffOpKind::set_level, 3, 5, 1));       // a reached form that is not the current one
        engine.online_staff(op_of(116, 0, StaffOpKind::heal));
        engine.online_staff(op_of(117, 0, StaffOpKind::set_level, 0, -1, 0));      // level 0
        engine.online_staff(op_of(120, 0, StaffOpKind::drop, 3, 10, 2));           // two weapons
        engine.online_staff(op_of(121, 0, StaffOpKind::drop, 0, 1, 5));            // five disks
        engine.online_staff(op_of(122, 0, StaffOpKind::drop, 3, 276, 1));          // the placeholder
        engine.online_staff(op_of(123, 0, StaffOpKind::drop, 0, 1, 6));            // more than five
        engine.online_staff(op_of(130, 1, StaffOpKind::teleport, 0));
        engine.online_staff(op_of(131, 1, StaffOpKind::teleport, 1));              // itself
        engine.online_staff(op_of(132, 1, StaffOpKind::teleport, 3));              // nobody there
    }
    if (host && frame == kOps + 2) {
        r.seen["bits"] = p1.bits;
        r.seen["bank"] = p1.bank_bits;
        r.seen["xdata"] = p1.xdata;
        r.seen["level0_after"] = p0.stats.level;
        r.seen["exp0_after"] = p0.stats.exp;
        r.seen["level1_after"] = p1.stats.level;
        r.seen["exp1_after"] = p1.stats.exp;
        r.seen["skill1_after"] = p1.stats.skill[0];
        r.seen["base_skill1_after"] = p1.base_skill[std::size_t(std::clamp(p1.stats.species, 0, 15))][0];
        r.seen["card3_after"] = p0.cards.count(3) ? p0.cards[3] : 0;
        r.seen["form5_after"] = p0.base_isuse.count(5) ? p0.base_isuse[5] : 0;
        r.seen["base_level5"] = p0.base_level[5];
        r.seen["base_exp5"] = p0.base_exp[5];
        r.seen["hp0"] = p0.hp;
        r.seen["max_hp0"] = p0.max_hp;
        r.seen["hp1"] = p1.hp;
        r.seen["max_hp1"] = p1.max_hp;
        r.seen["distance_after"] = std::int64_t(player_distance(engine, 0, 1) * 100.0f);
        r.seen["spacing"] = std::int64_t(engine.join_spacing() * 100.0f);
    }
    if (frame == kOps + 10) engine.online_staff(op_of(133, 1, StaffOpKind::teleport, 0, 1));
    if (host && frame == kOps + 11) r.seen["exact"] = player_distance(engine, 0, 1) == 0.0f;
    // A K.O.: the EXP of the first enemy row that gives some (the same on both engines).
    if (frame == kKo) {
        const auto* db = engine.get<DatabaseManager>();
        for (int row = 0, n = db->rows("enemy"); row < n; ++row)
            if (db->number("enemy", row, "EXP").value_or(0) > 0) {
                sys->experience_up(engine, 0, row);
                break;
            }
    }
    if (host && frame == kKo + 2) r.seen["level0_ko"] = p0.stats.level;
}

void staff_ops_b(const std::filesystem::path& data) {
    const Run a = host_run(data, script_b, kEnd2);
    std::cout << "  GM3b: " << a.results.size() << " results\n";
    for (const auto& x : a.results)
        std::cout << "    op " << x.done.id << " slot " << x.slot << " frame " << x.frame << " result " << int(x.done.result) << " value "
                  << x.done.value << '\n';
    std::cout << "   ";
    for (const auto& [name, value] : a.seen) std::cout << ' ' << name << '=' << value;
    std::cout << '\n';
    auto seen = [&](const char* name) {
        const auto it = a.seen.find(name);
        return it == a.seen.end() ? std::int64_t(-999) : it->second;
    };
    auto value = [&](std::uint32_t id) {
        const auto* x = result_of(a, id);
        return x ? x->done.value : -999;
    };
    const std::uint64_t at = kOps + 1;
    check(seen("safe") == 1, "both members are staff-safe for presence ops");
    // Bits.
    check(is(a, 101, StaffResult::applied, at) && value(101) == 5000, "bits set");
    check(is(a, 102, StaffResult::applied, at) && value(102) == 9999999, "bits added up to 9,999,999");
    check(is(a, 103, StaffResult::applied, at) && value(103) == 0 && seen("bank") == 0, "bank bits taken down to 0");
    check(is(a, 104, StaffResult::applied, at) && value(104) == 9999 && seen("xdata") == 9999, "X-Data set within 9,999");
    check(seen("bits") == 9999999, "the bits");
    check(is(a, 105, StaffResult::invalid, at) && is(a, 117, StaffResult::invalid, at), "a fourth amount, level 0: invalid");
    // Level.
    const std::int64_t level0 = seen("level0");
    check(level0 >= 1 && level0 < 20 && seen("level1") < 5, "the players start below the levels set");
    check(is(a, 106, StaffResult::applied, at) && value(106) == level0 && seen("level0_after") == level0 &&
              seen("exp0_after") == GameSystem::level_start_exp(20),
          "the owner's rule: the EXP of level 20's start, the level unchanged");
    check(seen("level0_ko") >= 20, "the level comes at the next K.O.");
    check(is(a, 107, StaffResult::applied, at) && value(107) == 10, "now: level 10 at once");
    check(is(a, 113, StaffResult::applied, at) && value(113) == 5 && seen("level1_after") == 5 &&
              seen("exp1_after") == GameSystem::level_start_exp(5),
          "lower: level 5 at once, its start EXP");
    check(seen("skill1_after") == GameSystem::skill_limit(5) && seen("base_skill1_after") == GameSystem::skill_limit(5),
          "the skill down to level 5's limit (150), the form's row too");
    check(seen("hp1") <= seen("max_hp1") && seen("hp1") > 0, "HP within the new maximum");
    check(seen("form6") == 0 && is(a, 114, StaffResult::invalid, at), "a form not reached: invalid");
    check(is(a, 115, StaffResult::applied, at) && value(115) == 3 && seen("base_level5") == 3 && seen("base_exp5") == GameSystem::level_start_exp(3),
          "another reached form: its BASE_LEVEL / BASE_EXP");
    // Heal, card, form.
    check(is(a, 116, StaffResult::applied, at) && seen("hp0") == seen("max_hp0") && seen("hp0") > 1, "heal: HP full");
    check(is(a, 108, StaffResult::applied, at) && value(108) == (seen("card3") ? 0 : 1) && is(a, 109, StaffResult::applied, at) && value(109) == 0 &&
              seen("card3_after") == 1,
          "card: owned, the second time 0");
    check(is(a, 110, StaffResult::invalid, at), "card: no such row");
    check(seen("form5") == 0 && is(a, 111, StaffResult::applied, at) && value(111) == 1 && seen("form5_after") == 1, "form: reached");
    check(is(a, 112, StaffResult::invalid, at), "form 16: invalid");
    // Drop.
    for (const std::uint32_t id : {120u, 121u}) {
        const auto* x = result_of(a, id);
        check(x && x->frame == at &&
                  ((x->done.result == std::uint8_t(StaffResult::applied) && x->done.value >= 1 && x->done.value <= (id == 120 ? 2 : 5)) ||
                   x->done.result == std::uint8_t(StaffResult::no_space)),
              "drop " + std::to_string(id) + ": placed or no_space");
    }
    check(is(a, 120, StaffResult::applied, at) || is(a, 121, StaffResult::applied, at), "a drop placed items in stag0101");
    check(is(a, 122, StaffResult::invalid, at) && is(a, 123, StaffResult::invalid, at), "drop: the placeholder, six: invalid");
    // Teleport.
    check(is(a, 130, StaffResult::applied, at) && value(130) == 0, "teleport: applied");
    check(seen("distance_after") > 0 && seen("distance_after") <= seen("spacing") + 50,
          "slot 1 stands next to slot 0 (within the stage's spacing)");
    check(is(a, 131, StaffResult::invalid, at) && is(a, 132, StaffResult::gone, at), "teleport to itself: invalid; to nobody: gone");
    check(is(a, 133, StaffResult::applied, at + 10) && seen("exact") == 1, "protocol 57 TP lands on the target");
    same_runs(a, restored_run(data, a, script_b, kEnd2), 600, 15);
}

void hub_teleport(const std::filesystem::path& data) {
    Engine engine(data);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_online_staff_tests_cards");
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    sys->players[0].joined = true;
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 1;
    engine.set_online(rules);
    engine.set_split_identity(0);
    engine.request_stage("stagml12");
    std::array<PadSample, 4> pads{};
    pads[0].connected = true;
    auto step = [&] {
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
    };
    const auto ready = [&] { return engine.staff_safe(0, true) && engine.join_spawn_ready(0); };
    for (int i = 0; i < 2400 && !ready(); ++i) step();
    check(ready(), "hub: actor on the ground after entry");
    for (int i = 0; i < 60; ++i) step();
    auto place = [&] { return engine.get<ModelCtrlManager>()->player(0)->node->matrix; };
    auto send = [&](unsigned id, float x, float y, float z, StaffResult result) {
        engine.online_staff(op_of(id, 0, StaffOpKind::teleport, -1, std::bit_cast<std::int32_t>(x),
                                  std::bit_cast<std::int32_t>(y), std::bit_cast<std::int32_t>(z)));
        const auto done = engine.take_staff_results();
        check(done.size() == 1 && done[0].second.id == id && done[0].second.result == std::uint8_t(result) &&
                  engine.online().staff.pending.empty(), "hub: immediate TP result " + std::to_string(id));
    };
    const auto before = place();
    const float x = before(3, 0) + 10, y = before(3, 1), z = before(3, 2);
    send(501, std::numeric_limits<float>::quiet_NaN(), y, z, StaffResult::invalid);
    send(502, x, y, 100001, StaffResult::invalid);
    send(503, 99999, y, 99999, StaffResult::no_space);
    send(504, x, y + 100, z, StaffResult::no_space);
    check(place().m == before.m, "hub: unsafe coordinates do not change the actor");
    send(505, x, y, z, StaffResult::applied);
    check(place()(3, 0) == x && place()(3, 1) == y && place()(3, 2) == z, "hub: exact position");
    check(engine.online_depart_home(), "hub: safe departure");
    send(506, x, y, z, StaffResult::moved);
    for (int i = 0; i < 600 && !engine.pending_stage(); ++i) step();
    check(engine.pending_stage() == std::optional<std::string>("stagml11"), "hub: departure reached HOME barrier");
    engine.set_online({});
}
// ---------------------------------------------------------------------------
// GM3c: one-hit / God, skill, boost, device remove, HP / MP, disk set; the fork sides
// ---------------------------------------------------------------------------
constexpr std::uint64_t kSet3 = 600, kOps3 = 1000, kLeave3 = 1100, kAlone3 = 1110, kGod3 = 1130, kJoin3 = 1200, kFork3 = 1500, kEnd3 = 1700;
const ItemDevice kCore{1, 5, false, 0, 3}, kBoard{2, 7, false, 0, 4};

void script_c(Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads, Run& r, bool host) {
    auto* sys = engine.get<GameSystem>();
    auto& p0 = sys->players[0];
    auto& p1 = sys->players[1];
    for (int s = 0; s < 2; ++s) pads[std::size_t(s)].connected = (engine.online().present & (1u << s)) != 0;
    if (frame == kSet3) {
        // The favorite twins come first. The admin operations name the ordinary copies.
        p0.devices.push_back(kCore);
        p0.devices.back().favorite = true;
        p0.bank_devices.push_back(kBoard);
        p0.bank_devices.back().favorite = true;
        p0.devices.push_back(kCore);
        p0.devices.push_back(kCore);
        p0.bank_devices.push_back(kBoard);
        p1.base_isuse[5] = 1;
        p1.disk_count(2) = 4;
        if (host) {
            r.seen["level1"] = p1.stats.level;
            r.seen["max_hp1"] = p1.max_hp;
            r.seen["folder0"] = std::int64_t(p0.devices.size());
            r.seen["bank0"] = std::int64_t(p0.bank_devices.size());
            const auto* socket = p0.device(p0.power_socket[0]);
            r.seen["socket_word"] = socket ? std::int64_t(socket->pack()) : -1;
            int twins = 0; // unequipped folder devices with the socket weapon's word
            for (int i = 0; socket && i < int(p0.devices.size()); ++i)
                if (i != p0.power_socket[0] && (p0.devices[std::size_t(i)].pack() & ~0x400u) == (socket->pack() & ~0x400u)) ++twins;
            r.seen["socket_twins"] = twins;
        }
    }
    if (frame == kOps3) {
        const auto* socket = p0.device(p0.power_socket[0]);
        const std::int32_t socket_word = socket ? std::int32_t(socket->pack()) : 0;
        engine.online_staff(op_of(201, 0, StaffOpKind::one_hit, 1));            // two members: not_alone
        engine.online_staff(op_of(202, 0, StaffOpKind::god, 1));                // the same
        engine.online_staff(op_of(203, 0, StaffOpKind::one_hit, 2));            // no such switch
        engine.online_staff(op_of(204, 0, StaffOpKind::god, 0));                // off: always
        engine.online_staff(op_of(210, 1, StaffOpKind::skill, -1, 2, 20));      // the current form
        engine.online_staff(op_of(211, 1, StaffOpKind::skill, -1, 3, 100000));  // down to the level's limit
        engine.online_staff(op_of(212, 1, StaffOpKind::skill, -1, 9, 1));       // no such skill
        engine.online_staff(op_of(213, 1, StaffOpKind::skill, 6, 0, 1));        // a form not reached
        engine.online_staff(op_of(214, 1, StaffOpKind::skill, -1, 0, -1));      // below 1
        engine.online_staff(op_of(216, 1, StaffOpKind::skill, -1, 0, 0));       // 0: the game never holds it
        engine.online_staff(op_of(215, 1, StaffOpKind::skill, 5, 0, 10));       // another reached form
        engine.online_staff(op_of(220, 1, StaffOpKind::boost, -1, 0, 500));     // max HP
        engine.online_staff(op_of(221, 1, StaffOpKind::boost, -1, 11, 1));      // no such boost
        engine.online_staff(op_of(222, 1, StaffOpKind::boost, -1, 2, 100000));  // above 99,999
        engine.online_staff(op_of(223, 1, StaffOpKind::boost, 5, 2, 7));        // another reached form
        engine.online_staff(op_of(230, 0, StaffOpKind::remove_device, 0, std::int32_t(kCore.pack())));
        engine.online_staff(op_of(231, 0, StaffOpKind::remove_device, 0, std::int32_t(kCore.pack() | 0x400u))); // bit 10 ignored
        engine.online_staff(op_of(232, 0, StaffOpKind::remove_device, 0, std::int32_t(kCore.pack())));          // none left: gone
        engine.online_staff(op_of(233, 0, StaffOpKind::remove_device, 1, std::int32_t(kBoard.pack())));         // the bank
        engine.online_staff(op_of(234, 0, StaffOpKind::remove_device, 0, socket_word));                         // equipped: stays
        engine.online_staff(op_of(235, 0, StaffOpKind::remove_device, 2, std::int32_t(kCore.pack())));          // no such folder
        engine.online_staff(op_of(240, 0, StaffOpKind::hp_mp, 5, -1));
        engine.online_staff(op_of(241, 0, StaffOpKind::hp_mp, -1, -1));        // nothing to set
        engine.online_staff(op_of(242, 1, StaffOpKind::hp_mp, 999999, 0));     // HP at most the maximum, MP 0
        engine.online_staff(op_of(250, 1, StaffOpKind::disk_set, 2, 0));
        engine.online_staff(op_of(251, 1, StaffOpKind::disk_set, 2, 10));       // above 9
        engine.online_staff(op_of(252, 1, StaffOpKind::disk_set, 12, 1));       // no such disk
        engine.online_staff(op_of(253, 1, StaffOpKind::disk_set, 3, 9));
    }
    if (host && frame == kOps3 + 2) {
        r.seen["skill1_2"] = p1.stats.skill[2];
        r.seen["skill1_3"] = p1.stats.skill[3];
        r.seen["base_skill5_0"] = p1.base_skill[5][0];
        r.seen["upcnt1_0"] = p1.upcnt[0];
        r.seen["base_upcnt5_2"] = p1.base_upcnt[5][2];
        r.seen["max_hp1_after"] = p1.max_hp;
        r.seen["folder0_after"] = std::int64_t(p0.devices.size());
        r.seen["bank0_after"] = std::int64_t(p0.bank_devices.size());
        r.seen["favorites_kept"] = !p0.devices.empty() && p0.devices.back().favorite &&
                                   !p0.bank_devices.empty() && p0.bank_devices.back().favorite;
        r.seen["socket_after"] = p0.device(p0.power_socket[0]) ? std::int64_t(p0.device(p0.power_socket[0])->pack()) : -1;
        r.seen["hp0"] = p0.hp;
        r.seen["hp1"] = p1.hp;
        r.seen["max_hp1_hp"] = p1.max_hp;
        r.seen["mp1"] = p1.mp;
        r.seen["disk1_2"] = p1.disk_count(2);
        r.seen["disk1_3"] = p1.disk_count(3);
        r.seen["flags_two"] = engine.online().staff.one_hit | engine.online().staff.god;
    }
    // Slot 1 leaves: slot 0 is alone; one-hit and God on; God keeps change_hp off.
    if (frame == kLeave3) {
        r.carry = engine.carry_player(1);
        engine.online_remove_player(1);
    }
    if (frame == kAlone3) {
        engine.online_staff(op_of(260, 0, StaffOpKind::one_hit, 1));
        engine.online_staff(op_of(261, 0, StaffOpKind::god, 1));
    }
    if (frame == kGod3) {
        const int before = p0.hp;
        sys->change_hp(engine, 0, -3);
        if (host) {
            r.seen["god_hp_kept"] = p0.hp == before && before > 0;
            r.seen["alone_flags"] = engine.one_hit_for(0) && engine.god_for(0) && !engine.one_hit_for(1);
        }
    }
    if (frame == kGod3 + 1) {
        engine.online_staff(op_of(262, 0, StaffOpKind::god, 0));
        engine.online_staff(op_of(263, 0, StaffOpKind::auto_revive, 1));
    }
    if (frame == kGod3 + 10) {
        sys->change_hp(engine, 0, p0.max_hp);
        const int mp = p0.mp;
        sys->change_hp(engine, 0, -3);
        if (host) r.seen["revive_hit"] = p0.hp == p0.max_hp - 3;
        sys->change_hp(engine, 0, -p0.max_hp);
        if (host) r.seen["revive_full"] = p0.hp == p0.max_hp && p0.mp == mp;
        sys->change_hp(engine, 0, -p0.max_hp);
        if (host) r.seen["revive_repeat"] = p0.hp == p0.max_hp;
        engine.online_staff(op_of(264, 0, StaffOpKind::auto_revive, 0));
    }
    if (frame == kGod3 + 20) {
        if (host) r.seen["revive_off"] = engine.online().staff.auto_revive == 0;
        engine.online_staff(op_of(265, 0, StaffOpKind::auto_revive, 1));
    }
    // A joining member clears every solo effect before the next hit.
    if (frame == kJoin3 && r.carry) {
        engine.online_join_player(1, *r.carry, 0);
        engine.online_staff(op_of(270, 0, StaffOpKind::one_hit, 1));
    }
    if (host && frame == kJoin3 + 1) {
        r.seen["join_present"] = engine.online().present;
        r.seen["join_flags"] = engine.online().staff.one_hit | engine.online().staff.god | engine.online().staff.auto_revive;
    }
    // The fork sides: ops for slot 1 wait in the fork's step; the slot leaves
    // one side (moved there) and stays on the other (applied there).
    if (frame == kFork3) {
        if (host) r.seen["fork_alive1"] = engine.get<ModelCtrlManager>()->player(1) && engine.get<ModelCtrlManager>()->player(1)->hp > 0;
        engine.online_staff(op_of(280, 1, StaffOpKind::disk_set, 4, 7));
        engine.online_staff(op_of(281, 1, StaffOpKind::one_hit, 1));
        (void)engine.online_split(0b0010, ForkKind::in_stage);
    }
    if (frame == kFork3 + 60) {
        r.seen["fork_present"] = engine.online().present;
        r.seen["fork_one_hit"] = engine.online().staff.one_hit;
        r.seen["fork_disk4"] = sys->players[1].disk_count(4);
    }
}

void staff_ops_c(const std::filesystem::path& data) {
    const Run a = host_run(data, script_c, kEnd3);
    std::cout << "  GM3c: " << a.results.size() << " results\n";
    for (const auto& x : a.results)
        std::cout << "    op " << x.done.id << " slot " << x.slot << " frame " << x.frame << " result " << int(x.done.result) << " where "
                  << int(x.done.where) << " value " << x.done.value << '\n';
    std::cout << "   ";
    for (const auto& [name, value] : a.seen) std::cout << ' ' << name << '=' << value;
    std::cout << '\n';
    auto seen = [&](const char* name) {
        const auto it = a.seen.find(name);
        return it == a.seen.end() ? std::int64_t(-999) : it->second;
    };
    auto value = [&](std::uint32_t id) {
        const auto* x = result_of(a, id);
        return x ? x->done.value : -999;
    };
    auto where = [&](std::uint32_t id) {
        const auto* x = result_of(a, id);
        return x ? int(x->done.where) : -1;
    };
    const std::uint64_t at = kOps3 + 1;
    // One-hit / God with two members.
    check(is(a, 201, StaffResult::not_alone, at) && is(a, 202, StaffResult::not_alone, at), "one-hit / God on with two members: not_alone");
    check(is(a, 203, StaffResult::invalid, at) && is(a, 204, StaffResult::applied, at) && value(204) == 0 && seen("flags_two") == 0,
          "a third switch invalid, off applied, no flag set");
    // Skill.
    const auto limit1 = GameSystem::skill_limit(int(seen("level1")));
    check(is(a, 210, StaffResult::applied, at) && value(210) == std::min(20, limit1) && seen("skill1_2") == value(210), "skill: the current form");
    check(is(a, 211, StaffResult::applied, at) && value(211) == limit1 && seen("skill1_3") == limit1, "skill: down to the level's limit");
    for (const std::uint32_t id : {212u, 213u, 214u, 216u}) check(is(a, id, StaffResult::invalid, at), "skill op " + std::to_string(id) + ": invalid");
    check(is(a, 215, StaffResult::applied, at) && value(215) == 10 && seen("base_skill5_0") == 10, "skill: another reached form's row");
    // Boost.
    check(is(a, 220, StaffResult::applied, at) && value(220) == 500 && seen("upcnt1_0") == 500 && seen("max_hp1_after") > seen("max_hp1"),
          "boost: max HP 500, the status again (a higher maximum)");
    check(is(a, 221, StaffResult::invalid, at) && is(a, 222, StaffResult::invalid, at), "boost 11, a boost above 99,999: invalid");
    check(is(a, 223, StaffResult::applied, at) && seen("base_upcnt5_2") == 7, "boost: another reached form's row");
    // Device remove.
    check(is(a, 230, StaffResult::applied, at) && where(230) == int(StaffWhere::folder) && value(230) == std::int32_t(kCore.pack()) &&
              is(a, 231, StaffResult::applied, at) && seen("folder0_after") == seen("folder0") - 2,
          "remove: both Cores from the folder (the equipped bit ignored)");
    check(is(a, 232, StaffResult::gone, at), "remove: no ordinary copies left: gone");
    check(seen("favorites_kept") == 1, "remove: matching favorites in the folder and bank were left untouched");
    check(is(a, 233, StaffResult::applied, at) && where(233) == int(StaffWhere::bank) && seen("bank0_after") == seen("bank0") - 1, "remove: from the bank");
    check(seen("socket_word") >= 0 && seen("socket_twins") == 0 && is(a, 234, StaffResult::invalid, at) && seen("socket_after") == seen("socket_word"),
          "remove: the equipped weapon stays (invalid)");
    check(is(a, 235, StaffResult::invalid, at), "remove: no such folder");
    // HP / MP, disk set.
    check(is(a, 240, StaffResult::applied, at) && value(240) == 5 && seen("hp0") == 5, "HP set");
    check(is(a, 241, StaffResult::invalid, at), "HP / MP: nothing to set: invalid");
    check(is(a, 242, StaffResult::applied, at) && seen("hp1") == seen("max_hp1_hp") && seen("mp1") == 0, "HP at most the maximum, MP 0");
    check(is(a, 250, StaffResult::applied, at) && value(250) == 0 && seen("disk1_2") == 0 && is(a, 253, StaffResult::applied, at) && seen("disk1_3") == 9,
          "disk set: absolute counts");
    check(is(a, 251, StaffResult::invalid, at) && is(a, 252, StaffResult::invalid, at), "disk set: 10, disk 12: invalid");
    // Alone: on; God keeps change_hp off; a JOIN clears both in its step.
    check(is(a, 260, StaffResult::applied) && is(a, 261, StaffResult::applied) && result_of(a, 260)->frame < kGod3, "alone: one-hit and God on");
    check(seen("alone_flags") == 1 && seen("god_hp_kept") == 1, "the slot's flags read; God keeps the HP");
    check(is(a, 263, StaffResult::applied) && is(a, 264, StaffResult::applied) && is(a, 265, StaffResult::applied) &&
              seen("revive_hit") == 1 && seen("revive_full") == 1 && seen("revive_repeat") == 1 && seen("revive_off") == 1,
          "auto-revive keeps non-lethal damage, refills HP only and can be disabled");
    check(seen("join_present") == 0b0011 && seen("join_flags") == 0, "JOIN clears solo effects");
    check(is(a, 270, StaffResult::not_alone), "one-hit with the joiner here: not_alone");
    // The fork sides (this engine keeps slot 0): moved here.
    check(seen("fork_alive1") == 1, "slot 1 is alive at the fork");
    check(is(a, 280, StaffResult::moved) && is(a, 281, StaffResult::moved) && seen("fork_present") == 0b0001, "the side without slot 1: moved");
    // A second engine on the same side: equal every step, every op.
    same_runs(a, restored_run(data, a, script_c, kEnd3), 600, 15);
    // A third engine takes slot 1's side: equal until the fork, then the ops apply there.
    const Run c = restored_run(data, a, script_c, kEnd3, 1);
    std::size_t compared = 0, differ = 0;
    for (const auto& [frame, fp] : c.fingerprints)
        if (frame <= kFork3)
            if (const auto it = a.fingerprints.find(frame); it != a.fingerprints.end()) {
                ++compared;
                differ += it->second != fp;
            }
    std::vector<Result> before_a, before_c;
    for (const auto& x : a.results)
        if (x.frame <= kFork3) before_a.push_back(x);
    for (const auto& x : c.results)
        if (x.frame <= kFork3) before_c.push_back(x);
    std::cout << "  the other side: " << compared << " steps compared until the fork\n";
    for (const auto& x : c.results)
        if (x.frame > kFork3)
            std::cout << "    op " << x.done.id << " slot " << x.slot << " frame " << x.frame << " result " << int(x.done.result) << " value "
                      << x.done.value << '\n';
    check(compared > 400 && differ == 0 && before_a == before_c, "the other side equals the host until the fork");
    const auto* c280 = result_of(c, 280);
    const auto* c281 = result_of(c, 281);
    check(c280 && c281 && c280->done.result == std::uint8_t(StaffResult::applied) && c280->done.value == 7 &&
              c281->done.result == std::uint8_t(StaffResult::applied) && c280->frame > kFork3 + 1,
          "the side with slot 1: applied after the fork (slot 1 alone: one-hit on)");
    const auto cs = [&](const char* name) {
        const auto it = c.seen.find(name);
        return it == c.seen.end() ? std::int64_t(-999) : it->second;
    };
    check(cs("fork_present") == 0b0010 && cs("fork_one_hit") == 0b0010 && cs("fork_disk4") == 7, "and their effects there");
}
// ---------------------------------------------------------------------------
// The level sync (release 0.3.0): the staff's numbers of a lowered guest
// ---------------------------------------------------------------------------
// Slot 1 becomes level 300 with a boost of 500 max HP, then the relay's order
// of a level 30 host with margin 10 comes (cap 33, grade 30, slot 0 exempt,
// the item caps for every guest). What staff sets and reads, and what an
// upload holds, stays in the player's own scale.
constexpr std::uint64_t kRaiseL = 1000, kOrderL = 1010, kSetL = 1020, kHealL = 1030, kLevelL = 1040, kFreeL = 1050, kEndL = 1300;
RecordBytes g_own_record{};

void script_l(Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads, Run& r, bool host) {
    auto* sys = engine.get<GameSystem>();
    auto& p0 = sys->players[0];
    auto& p1 = sys->players[1];
    for (int s = 0; s < 2; ++s) pads[std::size_t(s)].connected = (engine.online().present & (1u << s)) != 0;
    if (frame == kRaiseL) {
        engine.online_staff(op_of(601, 1, StaffOpKind::boost, -1, 0, 500));
        engine.online_staff(op_of(602, 1, StaffOpKind::set_level, 300, -1, 1));
    }
    if (frame == kOrderL - 1) engine.online_staff(op_of(603, 1, StaffOpKind::heal)); // (should an enemy have hit him)
    if (frame == kOrderL) {
        if (host) {
            r.seen["own_level"] = p1.stats.level;
            r.seen["own_max_hp"] = p1.max_hp;
            r.seen["own_max_mp"] = p1.max_mp;
            r.seen["own_full"] = p1.hp == p1.max_hp && p1.mp == p1.max_mp;
            g_own_record = record_bytes(engine, 1);
        }
        engine.set_guest_level(GuestLevel{33, 30, 0, GuestLevel::gear_for_all});
    }
    if (host && frame == kOrderL + 1) {
        r.seen["cap0"] = p0.stats.level_cap;
        r.seen["cap1"] = p1.stats.level_cap;
        r.seen["lowered1"] = p1.stats.lowered();
        r.seen["small_max_hp"] = p1.max_hp;
        r.seen["small_max_mp"] = p1.max_mp;
        r.seen["real_max_hp"] = p1.stats.real_max_hp;
        r.seen["same_record"] = record_bytes(engine, 1) == g_own_record;
    }
    if (frame == kSetL) {
        // (The same numbers on every engine: the stored own maxima are state.)
        const int hp = int(std::int64_t(p1.stats.real_max_hp) * 37 / 100), mp = int(std::int64_t(p1.stats.real_max_mp) * 37 / 100);
        if (host) {
            r.seen["asked_hp"] = hp;
            r.seen["asked_mp"] = mp;
        }
        engine.online_staff(op_of(610, 1, StaffOpKind::hp_mp, hp, mp));
        engine.online_staff(op_of(611, 1, StaffOpKind::skill, -1, 2, 2000));
        engine.online_staff(op_of(612, 1, StaffOpKind::skill, -1, 3, 100000)); // down to the own level's limit
        engine.online_staff(op_of(613, 0, StaffOpKind::hp_mp, 5, -1));         // the exempt host
    }
    if (host && frame == kSetL + 1) {
        r.seen["set_hp"] = p1.hp;
        r.seen["set_mp"] = p1.mp;
        r.seen["set_skill2"] = p1.stats.skill[2];
        r.seen["set_hp0"] = p0.hp;
        const auto record = record_of(engine, 1);
        r.seen["saved_hp"] = record.hp;
        r.seen["saved_max_hp"] = record.max_hp;
        r.seen["saved_mp"] = record.mp;
        r.seen["saved_max_mp"] = record.max_mp;
        r.seen["saved_level"] = record.level;
        const auto carry = decode_carry(encode_carry(engine.carry_player(1)));
        r.seen["carry_cap"] = carry.slot.stats.level_cap;
        r.seen["carry_max_hp"] = carry.slot.stats.real_max_hp;
    }
    if (frame == kHealL) {
        engine.online_staff(op_of(620, 1, StaffOpKind::heal));
        engine.online_staff(op_of(621, 1, StaffOpKind::hp_mp, 1, -1));
        engine.online_staff(op_of(622, 1, StaffOpKind::hp_mp, 99999999, 99999999)); // at most the own maxima
    }
    if (host && frame == kHealL + 1) {
        r.seen["full_hp"] = p1.hp == p1.max_hp;
        r.seen["full_mp"] = p1.mp == p1.max_mp;
        r.seen["full_cap"] = p1.stats.level_cap;
    }
    // Down to 20: not above the cap any more, the item caps stay.
    if (frame == kLevelL) engine.online_staff(op_of(630, 1, StaffOpKind::set_level, 20, -1, 0));
    if (host && frame == kLevelL + 1) {
        const auto record = record_of(engine, 1);
        r.seen["low_level"] = p1.stats.level;
        r.seen["low_cap"] = p1.stats.level_cap;
        r.seen["low_lowered"] = p1.stats.lowered();
        r.seen["low_max_hp"] = p1.max_hp;
        r.seen["low_real_max_hp"] = p1.stats.real_max_hp;
        r.seen["low_saved_level"] = record.level;
        r.seen["low_saved_max_hp"] = record.max_hp;
        r.seen["low_saved_full"] = record.hp == record.max_hp;
    }
    if (frame == kFreeL) engine.set_guest_level(GuestLevel{});
    if (host && frame == kFreeL + 1) {
        r.seen["free_cap"] = p1.stats.level_cap;
        r.seen["free_max_hp"] = p1.max_hp;
        r.seen["free_real_max_hp"] = p1.stats.real_max_hp;
    }
}

void staff_ops_l(const std::filesystem::path& data) {
    const Run a = host_run(data, script_l, kEndL);
    std::cout << "  level sync: " << a.results.size() << " results\n";
    for (const auto& x : a.results)
        std::cout << "    op " << x.done.id << " slot " << x.slot << " frame " << x.frame << " result " << int(x.done.result) << " value "
                  << x.done.value << '\n';
    std::cout << "   ";
    for (const auto& [name, value] : a.seen) std::cout << ' ' << name << '=' << value;
    std::cout << '\n';
    auto seen = [&](const char* name) {
        const auto it = a.seen.find(name);
        return it == a.seen.end() ? std::int64_t(-999) : it->second;
    };
    auto value = [&](std::uint32_t id) {
        const auto* x = result_of(a, id);
        return x ? x->done.value : -999;
    };
    const int own_hp = int(seen("own_max_hp")), own_mp = int(seen("own_max_mp"));
    check(is(a, 601, StaffResult::applied, kRaiseL + 1) && is(a, 602, StaffResult::applied, kRaiseL + 1) && seen("own_level") == 300 &&
              seen("own_full") == 1 && value(603) == own_hp,
          "slot 1 is level 300 with full HP and MP");
    // The order: the guest is lowered, its upload does not change.
    const int small_hp = int(seen("small_max_hp")), small_mp = int(seen("small_max_mp"));
    check(seen("cap0") == 0 && seen("cap1") == 33 && seen("lowered1") == 1, "the order lowers slot 1, never the exempt host");
    check(small_hp > 0 && small_hp < own_hp && small_mp < own_mp && seen("real_max_hp") == own_hp, "a small bar, the own maximum stored");
    check(seen("same_record") == 1, "the record of the lowered guest: the same bytes as before the order");
    // HP / MP: asked and answered in the own scale, the share on the small bar.
    const int asked = int(seen("asked_hp"));
    check(is(a, 610, StaffResult::applied, kSetL + 1) && seen("set_hp") == rescaled(asked, own_hp, small_hp, 1) &&
              seen("set_mp") == rescaled(int(seen("asked_mp")), own_mp, small_mp, 0),
          "HP / MP set: the same share of the small bar");
    check(std::abs(value(610) - asked) <= own_hp / (2 * small_hp) + 1, "its answer is the asked HP, within half a small HP");
    check(seen("saved_hp") == value(610) && seen("saved_max_hp") == own_hp && seen("saved_max_mp") == own_mp && seen("saved_level") == 300 &&
              std::abs(seen("saved_mp") - seen("asked_mp")) <= own_mp / (2 * small_mp) + 1,
          "and what the upload holds");
    check(seen("carry_cap") == 33 && seen("carry_max_hp") == own_hp, "the carry knows its scale");
    check(is(a, 613, StaffResult::applied, kSetL + 1) && value(613) == 5 && seen("set_hp0") == 5, "the exempt host's HP: as asked");
    // Skills by the own level.
    check(is(a, 611, StaffResult::applied, kSetL + 1) && value(611) == 2000 && seen("set_skill2") == 2000 && value(612) == GameSystem::skill_limit(300),
          "skills: the own values, the own level's limit");
    // Heal and the maximum.
    check(is(a, 620, StaffResult::applied, kHealL + 1) && value(620) == own_hp, "heal answers the own maximum");
    check(is(a, 621, StaffResult::applied, kHealL + 1) && value(621) >= 1 && value(621) <= own_hp / small_hp + 1, "1 HP: never a defeat");
    check(is(a, 622, StaffResult::applied, kHealL + 1) && value(622) == own_hp && seen("full_hp") == 1 && seen("full_mp") == 1 && seen("full_cap") == 33,
          "more than the maximum: the own maximum, a full small bar");
    // A lower own level.
    check(is(a, 630, StaffResult::applied, kLevelL + 1) && value(630) == 20 && seen("low_level") == 20 && seen("low_saved_level") == 20,
          "level 20 at once, in the upload too");
    check(seen("low_cap") == 33 && seen("low_lowered") == 0 && seen("low_max_hp") < seen("low_real_max_hp") &&
              seen("low_saved_max_hp") == seen("low_real_max_hp") && seen("low_saved_full") == 1,
          "below the cap: not lowered, the boost counts up to 33, the upload holds all of it");
    check(seen("free_cap") == 0 && seen("free_max_hp") == seen("low_real_max_hp") && seen("free_real_max_hp") == seen("free_max_hp"),
          "without the order: the stored maximum was the right one");
    same_runs(a, restored_run(data, a, script_l, kEndL), 600, 15);
}
// ---------------------------------------------------------------------------
// GM3d with the 0.2.6 security round (relay-1): a JOIN replaces the member's
// engine; the carry holds no staff part, the waiting op is handed back
// ---------------------------------------------------------------------------
// Engine A is the joiner's old group (slot 1 its own): a gift lands in the
// step right before the park (carry 1), then a gift waits behind slot 1's
// open status window at the park (carry 2). There the session's BARRIER_OK
// JOIN hands it back (T3: moved, nothing waits, the solo fallback's load
// step holds none). Engine B, a group in which only slot 0 plays, takes the
// two carries by JOIN into slots 1 and 2, then the relay's new stamp of the
// handed-back op for slot 2; C is a second member of B (restored from B's
// load snapshot, the same JOINs and op).
constexpr std::uint64_t kOpsD = 1000, kCarry1 = 1001, kPendD = 1060, kCarry2 = 1061, kEndA = 1400, kJoinD = 1000, kEndD = 1100;
std::optional<PlayerCarry> g_carry1, g_carry2;

void script_d_old(Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads, Run& r, bool host) {
    auto* sys = engine.get<GameSystem>();
    for (int s = 0; s < 2; ++s) pads[std::size_t(s)].connected = (engine.online().present & (1u << s)) != 0;
    (void)host;
    if (frame < kCarry2) {
        auto& p1 = sys->players[1];
        if (frame == kOpsD) {
            r.seen["a_disk3_base"] = p1.disk_count(3);
            r.seen["a_safe"] = engine.staff_safe(1, false);
            engine.online_staff(op_of(300, 1, StaffOpKind::give_disk, 3, 2));
        }
        if (frame == kCarry1) {
            // (The park after the barrier tick: the step just run applied op 300.)
            g_carry1 = engine.carry_player(1);
            r.seen["a_disk3_after"] = p1.disk_count(3);
        }
        if (pressed(frame, kCarry1)) pads[1].buttons |= dw4::pad_button::start;
        if (frame == kPendD) {
            r.seen["a_window1"] = engine.own_window_open(1);
            engine.online_staff(op_of(301, 1, StaffOpKind::give_disk, 4, 1));
        }
        return;
    }
    if (frame == kCarry2) {
        // The park (the stage request), then BARRIER_OK JOIN: the session
        // hands the own slot's waiting op back before the solo fallback.
        auto& p1 = sys->players[1];
        engine.request_stage("stag0101");
        g_carry2 = engine.carry_player(1);
        r.seen["a_disk4_park"] = p1.disk_count(4);
        r.seen["a_disk3_park"] = p1.disk_count(3);
        r.seen["a_waiting_park"] = std::int64_t(engine.online().staff.pending.size());
        r.seen["a_hand_back"] = engine.staff_hand_back(1);
        r.seen["a_waiting_after"] = std::int64_t(engine.online().staff.pending.size());
        r.seen["a_carry_same"] = encode_carry(engine.carry_player(1)) == encode_carry(*g_carry2);
        r.seen["a_log"] = logged(engine, "staff hand back: 1 op(s) of slot 1 answered moved (its engine is replaced)");
        BarrierResult solo;
        solo.decision = Decision::new_instance;
        solo.slot_map = {-1, 0, -1, -1};
        solo.own_slot = 0;
        solo.rules.enabled = true;
        engine.set_barrier(solo);
    }
    if (frame > kCarry2 && !r.seen.contains("a_loaded") && !engine.barrier_set() && !engine.pending_stage()) {
        r.seen["a_loaded"] = std::int64_t(frame);
        r.seen["a_present_loaded"] = engine.online().present;
        r.seen["a_waiting_loaded"] = std::int64_t(engine.online().staff.pending.size());
    }
}

void script_d_new(Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads, Run& r, bool host) {
    auto* sys = engine.get<GameSystem>();
    for (int s = 0; s < 3; ++s) pads[std::size_t(s)].connected = (engine.online().present & (1u << s)) != 0;
    if (frame == kJoinD && g_carry1 && g_carry2) {
        if (host) r.seen["b_ring1_before"] = std::int64_t(engine.online().staff.done[1].size());
        engine.online_join_player(1, *g_carry1, 0);
        engine.online_join_player(2, *g_carry2, 0);
    }
    // (The relay stamps the handed-back op again by the member's new path,
    // after its JOIN is sealed: every engine of the group at the same step.)
    if (frame == kJoinD + 1) engine.online_staff(op_of(301, 2, StaffOpKind::give_disk, 4, 1));
    if (host && frame == kJoinD + 2) {
        r.seen["b_present"] = engine.online().present;
        r.seen["b_disk3_1"] = sys->players[1].disk_count(3);
        r.seen["b_disk3_2"] = sys->players[2].disk_count(3);
        r.seen["b_disk4_2"] = sys->players[2].disk_count(4);
    }
}

void staff_ops_d(const std::filesystem::path& data) {
    g_carry1.reset();
    g_carry2.reset();
    const Run a = host_run(data, script_d_old, kEndA);
    const auto as = [&](const char* name) {
        const auto it = a.seen.find(name);
        return it == a.seen.end() ? std::int64_t(-999) : it->second;
    };
    const auto* a301 = result_of(a, 301);
    std::cout << "  GM3d, the old group: op 300 at " << (result_of(a, 300) ? result_of(a, 300)->frame : 0) << ", disk 3 " << as("a_disk3_base")
              << " -> " << as("a_disk3_after") << ", window 1 open at " << kPendD << ": " << as("a_window1") << ", op 301 handed back at "
              << (a301 ? a301->frame : 0) << ", the fallback loaded at " << as("a_loaded") << '\n';
    check(as("a_safe") == 1 && is(a, 300, StaffResult::applied, kCarry1) && as("a_disk3_after") == std::min<std::int64_t>(as("a_disk3_base") + 2, 9),
          "the old group: the gift lands in the step right before the park");
    check(as("a_window1") == 1 && as("a_waiting_park") == 1, "op 301 waits behind slot 1's window at the park");
    // T3 (the hand-back at the park).
    check(as("a_hand_back") == 1 && as("a_waiting_after") == 0 && a301 && a301->slot == 1 && a301->frame == kCarry2 &&
              a301->done.result == std::uint8_t(StaffResult::moved) && as("a_log") == 1,
          "T3: the hand-back answers op 301 moved at the park, nothing waits");
    check(as("a_loaded") > std::int64_t(kCarry2) && as("a_present_loaded") == 0b0001 && as("a_waiting_loaded") == 0 &&
              std::count_if(a.results.begin(), a.results.end(), [](const Result& x) { return x.done.id == 301; }) == 1,
          "T3: the solo fallback's load step holds none of it, no other answer");
    check(as("a_carry_same") == 1 && g_carry1 && g_carry2 && !carry_refused(encode_carry(*g_carry2)) &&
              encode_carry(decode_carry(encode_carry(*g_carry2))) == encode_carry(*g_carry2),
          "T3: the carry round trip has no staff part (the same bytes before and after the hand-back)");
    const Run b = host_run(data, script_d_new, kEndD, 0b0001);
    const auto bs = [&](const char* name) {
        const auto it = b.seen.find(name);
        return it == b.seen.end() ? std::int64_t(-999) : it->second;
    };
    const auto* b301 = result_of(b, 301);
    std::cout << "  GM3d, the new group: " << b.results.size() << " results, op 301 slot " << (b301 ? b301->slot : -1) << " frame "
              << (b301 ? b301->frame : 0) << ", disk 3 " << bs("b_disk3_1") << " / " << bs("b_disk3_2") << ", disk 4 " << bs("b_disk4_2") << '\n';
    check(bs("b_present") == 0b0111 && bs("b_ring1_before") == 0, "the new group: both carries joined");
    check(!result_of(b, 300) && bs("b_disk3_1") == as("a_disk3_after") && bs("b_disk3_2") == as("a_disk3_park"),
          "the gift applied right before the JOIN comes once, in the carried player, and is never applied again");
    check(b.results.size() == 1 && b301 && b301->slot == 2 && b301->done.result == std::uint8_t(StaffResult::applied) && b301->frame > kJoinD + 1 &&
              bs("b_disk4_2") == std::min<std::int64_t>(as("a_disk4_park") + 1, 9),
          "the handed-back op is not lost: stamped again, it applies once, in the joined slot");
    check(b.staff_end.done[1].empty() && b.staff_end.done[2] == std::vector<StaffDone>{b301 ? b301->done : StaffDone{}} && b.staff_end.pending.empty(),
          "no ring travels (the old session's upload named the gift); the joined slot's ring holds the new op");
    const Run c = restored_run(data, b, script_d_new, kEndD);
    same_runs(b, c, 1000, 20);
}

// ---------------------------------------------------------------------------
// The 0.2.6 security round (relay-1, 026_SECURITY_carry.md), T1 and T2
// ---------------------------------------------------------------------------
// T1: A leads stag0101 alone (slot 0), B is restored from A's load snapshot.
// A JOIN whose carry has the int-026 staff part appended (a drop of five
// disks; or only that layout's empty part, 8 zero bytes) is dropped by both
// engines alike: no player, no item, no staff result, the same fingerprints.
constexpr std::uint64_t kForge = 1000, kEndT1 = 1700;

void script_t1(Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads, Run& r, bool host) {
    (void)host;
    for (int s = 0; s < 3; ++s) pads[std::size_t(s)].connected = (engine.online().present & (1u << s)) != 0;
    if (frame == kForge) {
        const auto honest = encode_carry(engine.carry_player(0));
        const auto forged = with_staff_part(honest, {}, {op_of(500, 0, StaffOpKind::drop, 0, 1, 5)});
        r.seen["t1_forged"] = join_bytes(engine, 1, forged);
        r.seen["t1_empty_part"] = join_bytes(engine, 2, with_staff_part(honest, {}, {}));
        r.seen["t1_present"] = engine.online().present;
    }
    if (frame == kEndT1 - 1) {
        r.seen["t1_present_end"] = engine.online().present;
        r.seen["t1_waiting_end"] = std::int64_t(engine.online().staff.pending.size());
    }
}

// T2: A's load snapshot edited as a modified solo host could keep it: two
// waiting ops for the empty slot 1 (remove a device, a drop), a ring entry
// and slot 1's one-hit / God bits. Two engines restored from it apply an
// honest JOIN of slot 1 (with that device): the ops never run, the device
// stays, the ring and the bits are gone, the log line on both, the same
// fingerprints. (The JOIN at 500: the host's player is ready, so the carried
// one keeps its devices, and the planted drop has waited below 600 steps.)
constexpr std::uint64_t kJoinT2 = 500, kEndT2 = kJoinT2 + 700;

void script_t2(Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads, Run& r, bool host) {
    (void)host;
    auto* sys = engine.get<GameSystem>();
    for (int s = 0; s < 2; ++s) pads[std::size_t(s)].connected = (engine.online().present & (1u << s)) != 0;
    const auto cores = [&] {
        const auto& devices = sys->players[1].devices;
        return std::int64_t(std::count_if(devices.begin(), devices.end(), [](const ItemDevice& x) { return x.pack() == kCore.pack(); }));
    };
    if (frame == kJoinT2) {
        r.seen["t2_waiting_before"] = std::int64_t(engine.online().staff.pending.size());
        auto carry = engine.carry_player(0);
        carry.slot.devices.push_back(kCore);
        r.seen["t2_join"] = join_bytes(engine, 1, encode_carry(carry));
        r.seen["t2_log"] = logged(engine, "staff: slot 1 joins: 2 waiting op(s) and its one-hit / God bits dropped (not this member's)");
        r.seen["t2_waiting"] = std::int64_t(engine.online().staff.pending.size());
        r.seen["t2_ring1"] = std::int64_t(engine.online().staff.done[1].size());
        r.seen["t2_bits"] = engine.online().staff.one_hit | engine.online().staff.god;
        r.seen["t2_cores_join"] = cores();
    }
    if (frame == kEndT2 - 1) {
        r.seen["t2_present_end"] = engine.online().present;
        r.seen["t2_cores_end"] = cores();
    }
}

void security_carry(const std::filesystem::path& data) {
    // T1.
    const Run a = host_run(data, script_t1, kEndT1, 0b0001);
    const Run b = restored_run(data, a, script_t1, kEndT1);
    for (const Run* run : {&a, &b}) {
        const auto seen = [&](const char* name) {
            const auto it = run->seen.find(name);
            return it == run->seen.end() ? std::int64_t(-999) : it->second;
        };
        check(seen("t1_forged") == 0 && seen("t1_empty_part") == 0 && seen("t1_present") == 0b0001 && seen("t1_present_end") == 0b0001 &&
                  seen("t1_waiting_end") == 0,
              "T1: a carry with a staff part (a forged drop, or the empty old part) is dropped by both engines");
        check(run->results.empty(), "T1: no staff result, nothing dropped");
    }
    std::cout << "  T1, a forged carry: refused by both engines\n";
    same_runs(a, b, 1500, 40);
    // T2.
    auto planted = decode_snapshot(a.load_bytes);
    check(planted.online.present == 0b0001 && planted.online.staff.empty(), "T2: A's load snapshot, A alone");
    planted.online.staff.pending = {op_of(410, 1, StaffOpKind::remove_device, 0, std::int32_t(kCore.pack())), op_of(411, 1, StaffOpKind::drop, 0, 1, 5)};
    planted.online.staff.done[1] = {{409, std::uint8_t(StaffOpKind::give_disk), std::uint8_t(StaffResult::applied), 0, 2}};
    planted.online.staff.one_hit = planted.online.staff.god = 0b0010;
    Run host;
    host.start = a.start;
    host.load_bytes = encode_snapshot(planted);
    check(host.start < kJoinT2, "T2: the JOIN comes after the load snapshot");
    const Run c = restored_run(data, host, script_t2, kEndT2);
    const Run d = restored_run(data, host, script_t2, kEndT2);
    for (const Run* run : {&c, &d}) {
        const auto seen = [&](const char* name) {
            const auto it = run->seen.find(name);
            return it == run->seen.end() ? std::int64_t(-999) : it->second;
        };
        check(seen("t2_waiting_before") == 2 && seen("t2_join") == 1 && seen("t2_present_end") == 0b0011, "T2: the planted ops waited, the honest JOIN applied");
        check(seen("t2_waiting") == 0 && seen("t2_ring1") == 0 && seen("t2_bits") == 0 && seen("t2_log") == 1,
              "T2: the JOIN dropped the planted ops, the ring entry and the bits, with the log line");
        std::cout << "  T2: cores " << seen("t2_cores_join") << " -> " << seen("t2_cores_end") << ", " << run->results.size() << " results, "
                  << run->staff_end.pending.size() << " waiting, ring 1 " << run->staff_end.done[1].size() << '\n';
        for (const auto& x : run->results)
            std::cout << "    op " << x.done.id << " slot " << x.slot << " frame " << x.frame << " result " << int(x.done.result) << '\n';
        check(seen("t2_cores_join") == 1 && seen("t2_cores_end") == 1 && !result_of(*run, 410) && !result_of(*run, 411) && run->results.empty() &&
                  run->staff_end.pending.empty() && run->staff_end.done[1].empty(),
              "T2: over 700 steps nothing of it ran: the device stays, no item, no result");
    }
    std::cout << "  T2, planted ops: dropped at the JOIN on both engines\n";
    same_runs(c, d, 600, 15);
}
} // namespace

int main(int argc, char** argv) {
    try {
        staff_bytes();
        queue_without_data();
        hand_back_without_data();
        teleport_scope_without_data();
        flags_without_data();
        own_scale_without_data();
        std::string data = argc > 1 ? argv[1] : "";
        if (data.empty())
            if (const char* env = std::getenv("DW4_TEST_DATA")) data = env;
        if (!data.empty() && std::filesystem::exists(data)) {
            std::cout << "staff ops with the game data in " << data << '\n';
            staff_ops(data);
            staff_equip(data);
            staff_ops_b(data);
            hub_teleport(data);
            staff_ops_c(data);
            staff_ops_l(data);
            staff_ops_d(data);
            security_carry(data);
        } else {
            std::cout << "staff ops skipped (no game data: DW4_TEST_DATA)\n";
        }
        std::cout << checks << " online staff checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "online_staff_tests FAILED after " << checks << " checks: " << e.what() << '\n';
        return 1;
    }
}
