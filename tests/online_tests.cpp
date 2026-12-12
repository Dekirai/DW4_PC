// Seamless online co-op, the engine side (docs/SEAMLESS.md 3.7, 6.5-6.9, 7):
// snapshot 43 bytes, the canonical form, carries and barriers on the wire,
// the session value tables against data/online/session_values.txt, the
// forbidden environment list against every getenv("DW4_..") in src, the
// rules (input masking, pad redirect, cheats, resets, guards) on an engine
// without data, and - with the game data (argument 1, the CMake cache value
// DW4_TEST_DATA) - membership in real stages: sequential engines fed the same
// pads and membership steps stay net-fingerprint-equal, and a joiner restored
// from snapshot bytes plus the log equals the instance it joins.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/engine/online_membership.hpp"
#include "online/engine_adapter.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
#include <xmmintrin.h>
#define DW4_HAVE_MXCSR 1
#endif

#ifndef DW4_SOURCE_DIR
#define DW4_SOURCE_DIR "."
#endif

namespace {
using namespace dw4::engine;
using dw4::PadSample;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
const std::filesystem::path kSource = DW4_SOURCE_DIR;

// ---------------------------------------------------------------------------
// Bytes
// ---------------------------------------------------------------------------
GameSystem::PlayerSlot sample_player(const char* digimon, int level) {
    GameSystem::PlayerSlot p;
    p.joined = true;
    p.unique = 0x1234u + std::uint32_t(level);
    p.name = u"ＫＩＭ";
    p.digimon = digimon;
    p.weapons = {"w_common01", "", ""};
    p.hp = 77;
    p.max_hp = 120;
    p.stats.level = level;
    p.stats.ready = true;
    p.bits = 4321;
    p.base_flags[960] = 1;
    return p;
}

void snapshot_bytes() {
    check(snapshot_version() == 44, "snapshot version 44");
    StageSnapshot s;
    s.stage = "dng101b1";
    s.frame = 4711;
    s.flags = {{1, 1}, {409, 1}};
    s.counters = {{2, 902}};
    auto sys = std::make_shared<GameSystem>();
    sys->direct_start = true;
    sys->text_call = 67;
    sys->players[1] = sample_player("p_dorumon", 12);
    sys->gate_stage_name = "stag0101";
    sys->gate_stage_no = 3;
    s.system = sys;
    s.online.enabled = true;
    s.online.present = 0b0101;
    s.online.leaving = 0b0100;
    s.online.player_cameras = 0b0101;
    s.online.leash_off = true;
    s.online.boss_lock = true;
    PersonalSession personal;
    personal.gate_stage_name = "Player";
    personal.gate_stage_no = 2;
    personal.flags = {{572, 1}, {908, 0}};
    s.personal[2] = personal;
    s.random_wait_min = 120.0f; // (version 44: the random WAITCHECKs' minimum, a global the stage load keeps)
    const auto bytes = encode_snapshot(s);
    const auto back = decode_snapshot(bytes);
    check(back.random_wait_min == 120.0f, "the random WAITCHECK minimum survives the bytes");
    const auto* system = static_cast<const GameSystem*>(back.system.get());
    check(system && system->direct_start, "direct_start survives the bytes");
    check(system->text_call == 67, "text_call survives the bytes");
    check(system->players[1].digimon == "p_dorumon" && system->players[1].stats.level == 12, "the player slots survive");
    check(back.online == s.online, "the online rules survive the bytes");
    check(back.personal[2] == personal && !back.personal[0], "the personal values survive the bytes");
    check(encode_snapshot(back) == bytes, "decode + encode gives the same bytes");
    const std::uint8_t abc[] = {'a', 'b', 'c'};
    check(online_hash(abc) == 0xe71fa2190541574bull, "online_hash is FNV-1a 64");
    check(online_hash(bytes) == online_hash(encode_snapshot(back)), "equal bytes, equal hash");
    // Without sound streams the canonical form is the raw form.
    check(encode_snapshot(s, SnapshotForm::canonical) == bytes, "no streams: canonical == raw");
    // A version 43 state (before round I1b's integration: no minimum at the end) still loads, with the minimum 0.
    auto v43 = bytes;
    v43[0] = 43;
    v43.resize(v43.size() - sizeof(float));
    const auto from43 = decode_snapshot(v43);
    check(from43.random_wait_min == 0.0f && from43.stage == "dng101b1" && from43.personal[2] == personal && from43.online == s.online,
          "a version 43 snapshot loads, its minimum 0");
    // A 44 state under the number 43 (four bytes left over) is refused, never half read.
    auto relabelled = bytes;
    relabelled[0] = 43;
    bool refused43 = false;
    try {
        (void)decode_snapshot(relabelled);
    } catch (const std::exception&) {
        refused43 = true;
    }
    check(refused43, "bytes left over after a snapshot are refused");
    // A version 42 state no longer loads.
    auto old = bytes;
    old[0] = 42;
    bool refused = false;
    try {
        (void)decode_snapshot(old);
    } catch (const std::exception&) {
        refused = true;
    }
    check(refused, "a version 42 snapshot is refused");
}

void carries_and_barriers() {
    PlayerCarry carry;
    carry.slot = sample_player("p_vmon", 20);
    carry.chip.stage = "stag0102";
    carry.chip.bits = 99;
    carry.personal.gate_stage_name = "stag0203";
    carry.personal.gate_stage_no = 1;
    carry.personal.flags = {{24, 1}};
    carry.record = {1, 2, 3};
    const auto bytes = encode_carry(carry);
    const auto back = decode_carry(bytes);
    check(back.slot.digimon == "p_vmon" && back.slot.stats.level == 20 && back.slot.name == carry.slot.name, "the carry's slot");
    check(back.chip.stage == "stag0102" && back.chip.bits == 99, "the carry's capsule");
    check(back.personal == carry.personal && back.record == carry.record, "the carry's personal values and record");
    check(encode_carry(back) == bytes, "carry bytes are stable");
    bool truncated = false;
    try {
        (void)decode_carry(std::span<const std::uint8_t>(bytes.data(), bytes.size() - 1));
    } catch (const std::exception&) {
        truncated = true;
    }
    check(truncated, "a truncated carry throws");

    BarrierResult barrier;
    barrier.decision = Decision::new_instance;
    barrier.slot_map = {1, 0, -1, -1};
    barrier.co_arrivals.push_back({2, carry});
    barrier.own_slot = 1;
    barrier.story.emplace();
    barrier.story->flags[5] = 1;
    barrier.story->revision = 7;
    barrier.dropped.flags = {300};
    barrier.rules.enabled = true;
    barrier.rules.scoped_scenes = true;
    const auto b = encode_barrier(barrier);
    const auto bb = decode_barrier(b);
    check(bb.decision == Decision::new_instance && bb.slot_map == barrier.slot_map && bb.own_slot == 1, "the barrier's decision and slots");
    check(bb.co_arrivals.size() == 1 && bb.co_arrivals[0].first == 2 && bb.co_arrivals[0].second.slot.digimon == "p_vmon", "co-arrivals");
    check(bb.story && bb.story->flags[5] == 1 && bb.story->revision == 7 && bb.dropped.flags == barrier.dropped.flags, "story fields");
    check(bb.rules == barrier.rules, "rules");
    check(encode_barrier(bb) == b, "barrier bytes are stable");
    auto broken = b;
    broken[8] = 9; // the decision byte after magic and version
    bool unknown = false;
    try {
        (void)decode_barrier(broken);
    } catch (const std::exception&) {
        unknown = true;
    }
    check(unknown, "an unknown decision throws");
}

// ---------------------------------------------------------------------------
// Tables
// ---------------------------------------------------------------------------
void session_tables() {
    std::ifstream file(kSource / "data/online/session_values.txt");
    check(bool(file), "data/online/session_values.txt is readable");
    std::set<int> context_flags, context_counters, context_folders, personal_flags;
    bool gatestage_personal = false;
    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream in(line);
        std::string cls, kind;
        int index = -1;
        in >> cls >> kind;
        if (kind != "gatestage") in >> index;
        if (cls == "context" && kind == "flag") context_flags.insert(index);
        if (cls == "context" && kind == "counter") context_counters.insert(index);
        if (cls == "context" && kind == "folder") context_folders.insert(index);
        if (cls == "personal" && kind == "flag") personal_flags.insert(index);
        if (cls == "personal" && kind == "gatestage") gatestage_personal = true;
    }
    const auto& t = session_value_tables();
    auto as_set = [](const std::vector<std::int32_t>& v) { return std::set<int>(v.begin(), v.end()); };
    check(as_set(t.context_flags) == context_flags, "context flags match the census file");
    check(as_set(t.context_counters) == context_counters, "context counters match the census file");
    check(as_set(t.context_folders) == context_folders, "context folder entries match the census file");
    check(as_set(t.personal_flags) == personal_flags, "personal flags match the census file");
    check(gatestage_personal, "GATESTAGE is personal");
}

bool env_listed(const std::string& name, const std::vector<std::string_view>& list) {
    for (const auto entry : list) {
        if (!entry.empty() && entry.back() == '*') {
            if (name.rfind(std::string(entry.substr(0, entry.size() - 1)), 0) == 0) return true;
        } else if (name == entry) {
            return true;
        }
    }
    return false;
}

void forbidden_environment() {
    std::set<std::string> found;
    const std::regex pattern(R"re(getenv\("(DW4_[A-Z0-9_]+)"\))re");
    for (const auto& entry : std::filesystem::recursive_directory_iterator(kSource / "src")) {
        if (!entry.is_regular_file()) continue;
        const auto ext = entry.path().extension().string();
        if (ext != ".cpp" && ext != ".hpp") continue;
        std::ifstream file(entry.path());
        const std::string text((std::istreambuf_iterator<char>(file)), {});
        for (std::sregex_iterator it(text.begin(), text.end(), pattern), end; it != end; ++it) found.insert((*it)[1].str());
    }
    check(found.size() > 50, "the grep found the engine's variables");
    for (const auto& name : found)
        check(env_listed(name, online_forbidden_env()) || env_listed(name, online_presentation_env()),
              name + " is neither forbidden online nor marked presentation-only (online.cpp)");
    for (const auto name : online_forbidden_env())
        check(!env_listed(std::string(name), online_presentation_env()), std::string(name) + " is in both lists");
    check(env_listed("DW4_GOD", online_forbidden_env()) && env_listed("DW4_FIXED_RANDOM", online_forbidden_env()), "cheats and the clock are forbidden");
}

// ---------------------------------------------------------------------------
// Rules without game data
// ---------------------------------------------------------------------------
void rules_offline_defaults() {
    Engine engine{dw4::MountedResources{}};
    check(!engine.online().enabled && engine.online() == OnlineRules{}, "online is off by default");
    check(engine.pad_reader_slot(0, 2) == 0 && engine.pad_reader_slot(3, -1) == 3, "offline the pad reader is the index");
    check(engine.leader() == 0, "offline the leader is slot 0");
    check(!engine.pending_stage(), "no pending stage");
    check(engine.snapshot_bytes(SnapshotForm::raw).empty(), "no snapshot before the first load");
}

void rules_cheats_and_resets() {
    Engine engine{dw4::MountedResources{}};
    engine.cheats().god = true;
    engine.cheats().exp_rate = 300;
    engine.cheats().rand_seed = 77;
    engine.cheats().rand_enemies = 1;
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 1;
    engine.set_online(rules);
    check(!engine.cheats().god && engine.cheats().exp_rate == 100, "online: no cheats, no rebalancing");
    check(engine.cheats().rand_seed == 77 && engine.cheats().rand_enemies == 1, "online: the room's randomizer stays");
    check(!engine.console_reset().enabled(), "online: no console reset");
    engine.set_reset_enabled(true);
    std::array<PadSample, 4> pads{};
    engine.step(pads);
    check(!engine.console_reset().enabled(), "an online step switches the console reset off again");
    // The F1 menu's Cheats tab after set_online (SEAMLESS.md 9.1.10): the
    // next online step turns them off again, the randomizer stays.
    engine.cheats().god = engine.cheats().infinite_mp = engine.cheats().one_hit = true;
    engine.cheats().damage_dealt = 500;
    engine.step(pads);
    check(!engine.cheats().god && !engine.cheats().infinite_mp && !engine.cheats().one_hit && engine.cheats().damage_dealt == 100,
          "an online step switches the cheats and the rebalancing off again");
    check(engine.cheats().rand_seed == 77 && engine.cheats().rand_enemies == 1, "an online step keeps the room's randomizer");
    engine.set_online(OnlineRules{});
    engine.cheats().god = true;
    engine.step(pads);
    check(engine.cheats().god, "offline a step keeps the cheats");
}

void rules_input_masking() {
    Engine engine{dw4::MountedResources{}};
    engine.set_pad_input_enabled(true);
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0011;
    rules.leaving = 0b0010;
    engine.set_online(rules);
    std::array<PadSample, 4> pads{};
    for (auto& p : pads) {
        p.connected = true;
        p.buttons = dw4::pad_button::a;
    }
    engine.step(pads);
    const auto& states = engine.pads();
    check(states[0].connected && (states[0].buttons.held & dw4::pad_button::a), "a present slot gets its pad");
    check(states[1].connected && states[1].buttons.held == 0, "a leaving slot is neutral and connected");
    check(!states[2].connected && states[2].buttons.held == 0 && !states[3].connected, "absent slots are neutral and disconnected");
    engine.set_online(OnlineRules{});
}

void rules_pad_redirect() {
    Engine engine{dw4::MountedResources{}};
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0110; // slot 0 absent after a fork
    engine.set_online(rules);
    check(engine.leader() == 1, "the leader is the lowest present slot");
    check(engine.pad_reader_slot(0, 2) == 2, "index 0 with a present trigger reads the trigger");
    check(engine.pad_reader_slot(0, -1) == 1, "index 0 without a trigger reads the leader");
    check(engine.pad_reader_slot(0, 3) == 1, "index 0 with an absent trigger reads the leader");
    check(engine.pad_reader_slot(2, -1) == 2, "a present index reads itself");
    check(engine.pad_reader_slot(3, 2) == 1, "an absent index reads the leader");
    rules.leaving = 0b0010;
    engine.set_online(rules);
    check(engine.leader() == 2 && engine.pad_reader_slot(1, -1) == 2, "a leaving slot is not the leader and reads the leader");
    engine.set_online(OnlineRules{});
}

void rules_context_hash() {
    Engine engine{dw4::MountedResources{}};
    const auto base = engine.session_context_hash();
    engine.flags()[63] = 0; // FLGisOn made an entry
    check(engine.session_context_hash() == base, "an absent context flag hashes like 0");
    engine.flags()[150] = 1; // a dungeon flag: instance class
    check(engine.session_context_hash() == base, "instance values are not in the context");
    engine.flags()[24] = 1; // a lobby flag: personal
    check(engine.session_context_hash() == base, "personal values are not in the context");
    engine.flags()[376] = 1; // quest 1
    const auto quest = engine.session_context_hash();
    check(quest != base, "a quest flag changes the context");
    engine.counters()[2] = 902;
    check(engine.session_context_hash() != quest, "COUNTER 2 is in the context");
    engine.counters()[2] = 0;
    check(engine.session_context_hash() == quest, "COUNTER 2 = 0 hashes like absent");
    engine.get<GameSystem>()->flag_folder[11] = 1;
    check(engine.session_context_hash() != quest, "folder 11 is in the context");
}

void rules_guards() {
    // One online engine per process.
    {
        Engine a{dw4::MountedResources{}};
        OnlineRules rules;
        rules.enabled = true;
        rules.present = 1;
        a.set_online(rules);
        bool refused = false;
        try {
            Engine b{dw4::MountedResources{}};
        } catch (const std::logic_error&) {
            refused = true;
        }
        check(refused, "no second engine while an online engine runs");
        a.set_online(OnlineRules{});
        Engine b{dw4::MountedResources{}};
        bool online_refused = false;
        try {
            a.set_online(rules);
        } catch (const std::logic_error&) {
            online_refused = true;
        }
        check(online_refused, "an engine does not go online while another lives");
    }
    check(Engine::live_engines() == 0, "every engine counted out");
#ifdef DW4_HAVE_MXCSR
    // MXCSR: an entry with flush to zero repairs it for its duration.
    Engine engine{dw4::MountedResources{}};
    const unsigned before = _mm_getcsr();
    const auto repairs = Engine::mxcsr_repairs();
    std::array<PadSample, 4> pads{};
    engine.step(pads);
    check(Engine::mxcsr_repairs() == repairs, "the default MXCSR needs no repair");
    _mm_setcsr(before | 0x8040u); // FTZ + DAZ
    engine.step(pads);
    check(Engine::mxcsr_repairs() == repairs + 1, "a changed MXCSR is repaired");
    check((_mm_getcsr() & 0xFFC0u) == ((before | 0x8040u) & 0xFFC0u), "and put back afterwards");
    _mm_setcsr(before);
#elif defined(__aarch64__) && (defined(__clang__) || defined(__GNUC__))
    // FPCR (the Android port): an entry with flush to zero and default NaN
    // repairs it for its duration.
    Engine engine{dw4::MountedResources{}};
    auto fpcr = [] {
        unsigned long long value;
        __asm__ __volatile__("mrs %0, fpcr" : "=r"(value));
        return value;
    };
    auto set_fpcr = [](unsigned long long value) { __asm__ __volatile__("msr fpcr, %0" : : "r"(value)); };
    const unsigned long long before = fpcr();
    const auto repairs = Engine::mxcsr_repairs();
    std::array<PadSample, 4> pads{};
    engine.step(pads);
    check(Engine::mxcsr_repairs() == repairs, "the default FPCR needs no repair");
    set_fpcr(before | (3ull << 24)); // FZ + DN
    engine.step(pads);
    check(Engine::mxcsr_repairs() == repairs + 1, "a changed FPCR is repaired");
    check(fpcr() == (before | (3ull << 24)), "and put back afterwards");
    set_fpcr(before);
#endif
}

void rules_replay_and_split_without_players() {
    Engine engine{dw4::MountedResources{}};
    engine.set_port_events(true);
    engine.set_replay(true);
    check(!engine.port_events_enabled(), "a replay collects no port events");
    engine.set_port_events(true);
    check(!engine.port_events_enabled(), "not even when asked");
    engine.set_replay(false);
    engine.set_port_events(true);
    check(engine.port_events_enabled(), "live again");
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0011;
    engine.set_online(rules);
    // Nobody lives (no stage): the stayers have no living member and go
    // with the leavers - the original group move, no fork.
    check(engine.online_split(0b0010, ForkKind::exit), "everyone goes on");
    std::array<PadSample, 4> pads{};
    engine.step(pads);
    check(!engine.take_split(), "no fork without a living stayer");
    check(engine.online().present == 0b0011, "nobody despawned");
    engine.set_online(OnlineRules{});
}

void barrier_without_data() {
    // DISSOLVE in the load step: the own player to slot 0, the others gone,
    // the personal values written back (the loader finds no data, which
    // does not matter for GameSystem).
    Engine engine{dw4::MountedResources{}};
    auto* sys = engine.get<GameSystem>();
    sys->players[0] = sample_player("p_agumon", 5);
    sys->players[2] = sample_player("p_dorumon", 9);
    sys->gate_stage_name = "stag0101";
    sys->gate_stage_no = 1;
    engine.flags()[24] = 1;
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0101;
    engine.set_online(rules);
    check(engine.personal_session(0).gate_stage_name == std::optional<std::string>("stag0101"), "slot 0 keeps the engine-wide values");
    PersonalSession mine;
    mine.gate_stage_name = "stag0302";
    mine.gate_stage_no = 2;
    mine.flags = {{25, 1}};
    // As a joiner's carry: the personal values of slot 2.
    PlayerCarry carry = engine.carry_player(2);
    carry.personal = mine;
    engine.set_online(OnlineRules{});
    rules.present = 0b0001;
    engine.set_online(rules);
    // (online_join_player needs a stage; set the values the way it does.)
    BarrierResult barrier;
    barrier.decision = Decision::new_instance;
    barrier.slot_map = {0, -1, -1, -1};
    barrier.co_arrivals.push_back({2, carry});
    barrier.own_slot = 2;
    barrier.rules.enabled = true;
    engine.request_stage("stagxx01");
    engine.set_barrier(barrier);
    std::array<PadSample, 4> pads{};
    for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
    check(!engine.barrier_set(), "the barrier applied in the load step");
    check(sys->players[2].joined && sys->players[2].digimon == "p_dorumon", "the co-arrival is a joined player");
    check(engine.online().present == 0b0101, "present follows the joined slots");
    check(engine.online().player_cameras == 0b0101 && engine.online().leash_off, "two members: own cameras, no leash");
    check(engine.stage_snapshot() && engine.stage_snapshot()->personal[2] == mine, "the snapshot holds the co-arrival's personal values");
    check(engine.personal_session(2) == mine, "the co-arrival's personal values");
    check(engine.personal_session(0).gate_stage_name == std::optional<std::string>("stag0101"), "slot 0 keeps its own");
    check(engine.split_identity() == 2, "the own slot is the split identity");
    // Back to the lobby: DISSOLVE for this machine (slot 2).
    BarrierResult dissolve;
    dissolve.decision = Decision::dissolve;
    dissolve.own_slot = 2;
    dissolve.rules.enabled = true;
    engine.request_stage("stagml11");
    engine.set_barrier(dissolve);
    for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
    check(sys->players[0].joined && sys->players[0].digimon == "p_dorumon", "the own player moved to slot 0");
    check(!sys->players[1].joined && !sys->players[2].joined && !sys->players[3].joined, "the others are gone");
    check(sys->gate_stage_name == std::optional<std::string>("stag0302") && sys->gate_stage_no == 2, "the own GATESTAGE is back");
    check(engine.flags().count(25) && !engine.flags().count(24), "the own lobby flags are back");
    check(engine.online().present == 1 && engine.online().player_cameras == 0 && !engine.online().leash_off, "a solo visit");
    engine.set_online(OnlineRules{});
}

// DISSOLVE as the relay and the fake hub send it (round S1 review): own_slot
// names the NEW slot 0, the slot map's source of 0 is this machine's old
// slot. A member in slot 1 keeps its own character and its own personal
// values, not slot 0's (S19a on real clients showed a k10 member in the
// lobby with its k2 partner's level 7). A damaged carry from the network
// drops its co-arrival or join instead of throwing.
void dissolve_through_the_link() {
    namespace w = dw4::game::online::wire;
    Engine engine{dw4::MountedResources{}};
    auto* sys = engine.get<GameSystem>();
    sys->players[0] = sample_player("p_agumon", 7);
    sys->gate_stage_name = "stag0101";
    sys->gate_stage_no = 1;
    engine.flags()[24] = 1;
    dw4::game::online::EngineHooks hooks;
    hooks.engine = [&]() -> Engine& { return engine; };
    dw4::game::online::GameEngineLink link(hooks, {});
    link.start_online(0, 0b0001);
    // A NEW with the partner as a co-arrival in slot 1 (its own character and
    // personal values) and a co-arrival whose carry is damaged in slot 2.
    PersonalSession mine;
    mine.gate_stage_name = "stag0302";
    mine.gate_stage_no = 2;
    mine.flags = {{25, 1}};
    PlayerCarry carry;
    carry.slot = sample_player("p_dorumon", 21);
    carry.personal = mine;
    w::BarrierOk arrive;
    arrive.decision = w::Decision::new_instance;
    arrive.slot_map = {0, -1, -1, -1};
    arrive.own_slot = 0;
    arrive.co_arrivals.push_back({1, 5, encode_carry(carry)});
    arrive.co_arrivals.push_back({2, 6, {0x44, 0x57, 0x34, 0x00, 0x01, 0x02}});
    arrive.mode = w::Mode::sealed;
    engine.request_stage("stagxx01");
    link.set_barrier(arrive);
    std::array<PadSample, 4> pads{};
    for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
    check(!engine.barrier_set(), "the NEW applied");
    check(sys->players[1].joined && sys->players[1].digimon == "p_dorumon" && !sys->players[2].joined,
          "the readable co-arrival joined, the damaged one was dropped");
    check(engine.online().present == 0b0011, "two members");
    check(!link.join_player(3, std::vector<std::uint8_t>{1, 2, 3}, 0) && !sys->players[3].joined, "a damaged JOIN carry is dropped");
    // This machine is the member in slot 1 (a co-arrival restores the base's
    // snapshot: the same engine): back to the lobby.
    link.set_split_identity(1);
    w::BarrierOk dissolve;
    dissolve.decision = w::Decision::dissolve;
    dissolve.own_slot = 0;                 // the new slot (RoomHub.Dissolve, the fake hub)
    dissolve.slot_map = {-1, 0, -1, -1};   // old slot 1 -> 0
    dissolve.mode = w::Mode::hub;
    engine.request_stage("stagml11");
    link.set_barrier(dissolve);
    for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
    check(!engine.barrier_set(), "the DISSOLVE applied");
    check(sys->players[0].joined && sys->players[0].digimon == "p_dorumon" && sys->players[0].stats.level == 21,
          "the member keeps its own character (level 21), not slot 0's");
    check(!sys->players[1].joined && !sys->players[2].joined && !sys->players[3].joined, "the others are gone");
    check(sys->gate_stage_name == std::optional<std::string>("stag0302") && sys->gate_stage_no == 2, "its own GATESTAGE");
    check(engine.flags().count(25) && !engine.flags().count(24), "its own lobby flags");
    engine.set_online(OnlineRules{});
}

// 8.5 / 8.6: the barrier's room story reaches the engine in the load step,
// before the membership: the phase rises one-hot, persistent flags, keys and
// counters come in, temporaries stay, and the values the server dropped while
// the room owner was away go back to the room's. Through the link the same
// bytes give the same engine; a damaged story blob merges nothing.
void story_at_the_barrier() {
    namespace w = dw4::game::online::wire;
    RoomStory room;
    room.flags[3] = 1;
    room.flags[19] = 1;
    room.folder[1] = 1;
    room.counters[1] = 500;
    room.counters[7] = 1;
    room.revision = 12;
    const StoryKeys dropped{{392}, {5}, {7}};
    const auto prepare = [](Engine& engine) {
        auto* sys = engine.get<GameSystem>();
        sys->players[0] = sample_player("p_agumon", 5);
        engine.flags()[1] = 0;   // an absent-or-zero phase entry stays as it is
        engine.flags()[2] = 1;   // phase 2
        engine.flags()[392] = 1; // made while the owner was away (dropped)
        engine.flags()[393] = 1; // pending, not dropped: stays
        engine.flags()[23] = 1;  // a temporary: never touched
        sys->flag_folder[5] = 1; // dropped
        engine.counters()[7] = 3;
        engine.counters()[2] = 4; // a session counter
        OnlineRules rules;
        rules.enabled = true;
        rules.present = 1;
        engine.set_online(rules);
    };
    const auto verify = [](Engine& engine, const std::string& how) {
        auto* sys = engine.get<GameSystem>();
        auto& f = engine.flags();
        check(!engine.barrier_set(), how + ": the barrier applied");
        check(f.at(1) == 0 && f.at(2) == 0 && f.at(3) == 1 && !f.count(4), how + ": the phase rose one-hot to the room's");
        check(f.at(19) == 1 && f.at(393) == 1 && f.at(23) == 1, how + ": room flags came in, pending and temporary ones stay");
        check(f.at(392) == 0, how + ": the dropped flag is gone");
        check(sys->flag_folder.at(1) == 1 && sys->flag_folder.at(5) == 0, how + ": keys");
        check(engine.counters().at(1) == 500 && engine.counters().at(7) == 1 && engine.counters().at(2) == 4, how + ": counters");
        check(sys->players[0].joined && engine.online().present == 1, how + ": the membership applied after the story");
    };
    std::array<PadSample, 4> pads{};
    {
        Engine engine{dw4::MountedResources{}};
        prepare(engine);
        BarrierResult b;
        b.decision = Decision::new_instance;
        b.slot_map = {0, -1, -1, -1};
        b.own_slot = 0;
        b.rules.enabled = true;
        b.story = room;
        b.dropped = dropped;
        engine.request_stage("stagxx01");
        engine.set_barrier(b);
        for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
        verify(engine, "engine");
        engine.set_online(OnlineRules{});
    }
    {
        Engine engine{dw4::MountedResources{}};
        prepare(engine);
        dw4::game::online::EngineHooks hooks;
        hooks.engine = [&]() -> Engine& { return engine; };
        dw4::game::online::GameEngineLink link(hooks, {});
        link.start_online(0, 0b0001);
        check(story::pending(room, link.story_values()).flags == std::vector<std::int32_t>{392, 393}, "the link's story values");
        // Round I1a (19.8.3): the return home replaces the story subset with
        // the own story (protocol 49 carries no dropped set): the phase, the
        // persistent flags, the keys and COUNTER 1 and 7 become the story's;
        // temporaries and session counters stay.
        w::BarrierOk ok;
        ok.decision = w::Decision::dissolve;
        ok.slot_map = {0, -1, -1, -1};
        ok.mode = w::Mode::hub;
        ok.story_revision = room.revision;
        ok.story = story::encode_story(room);
        ok.story_mode = w::StoryMode::replace;
        engine.request_stage("stagml11");
        link.set_barrier(ok);
        for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
        {
            auto* sys = engine.get<GameSystem>();
            auto& f = engine.flags();
            check(!engine.barrier_set(), "link: the barrier applied");
            check(f.at(2) == 0 && f.at(3) == 1 && !f.count(4), "link: the phase is the story's, one-hot");
            check(f.at(19) == 1 && f.at(392) == 0 && f.at(393) == 0 && f.at(23) == 1,
                  "link: the story's persistent flags, the engine's own beyond it cleared, temporaries stay");
            check(sys->flag_folder.at(1) == 1 && sys->flag_folder.at(5) == 0, "link: the keys are the story's");
            check(engine.counters().at(1) == 500 && engine.counters().at(7) == 1 && engine.counters().at(2) == 4, "link: COUNTER 1 and 7 the story's, 2 stays");
        }
        // A damaged story blob: nothing merges (the next barrier brings it).
        ok.story.pop_back();
        engine.flags()[22] = 0;
        room.flags[22] = 1;
        ok.story = story::encode_story(room);
        ok.story.pop_back();
        engine.request_stage("stagml12");
        link.set_barrier(ok);
        for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
        check(!engine.barrier_set() && engine.flags().at(22) == 0, "a damaged story blob merges nothing");
        engine.set_online(OnlineRules{});
    }
}

// Round I1a (docs/SEAMLESS.md 19.8.3, 19.8.7, 19.30.4, 19.6.5; without game
// data): the redirect only for a parked DISSOLVE, with the generate point;
// a guest's NEW takes the host's story (replace) and settings; a DISSOLVE
// sets the own settings back; a restore keeps the snapshot's cheats (M1);
// HOME forks exactly its mask (no side rule) and the local way home is only
// for a solo engine.
void world_paths_without_data() {
    namespace w = dw4::game::online::wire;
    namespace o = dw4::game::online;
    std::array<PadSample, 4> pads{};
    {
        Engine engine{dw4::MountedResources{}};
        OnlineRules rules;
        rules.enabled = true;
        rules.present = 1;
        engine.set_online(rules);
        check(!engine.redirect_pending_stage("stagml11", 3), "no redirect without a pending stage");
        engine.request_stage("stagxx01");
        check(!engine.redirect_pending_stage("stagml11", 3), "no redirect without a barrier");
        BarrierResult b;
        b.decision = Decision::new_instance;
        b.rules.enabled = true;
        engine.set_barrier(b);
        check(!engine.redirect_pending_stage("stagml11", 3), "no redirect of a NEW");
        b.decision = Decision::dissolve;
        engine.set_barrier(b);
        check(engine.redirect_pending_stage("stagML11", 3), "a parked DISSOLVE is redirected");
        check(engine.pending_stage() && *engine.pending_stage() == "stagml11" && engine.get<PlayerPointManager>()->point_no() == 3,
              "the redirect replaced the stage and the generate point");
        for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
        check(!engine.barrier_set() && engine.stage_snapshot() && engine.stage_snapshot()->stage == "stagml11" &&
                  engine.stage_snapshot()->point_no == 3,
              "the load went to the redirect's stage and point");
        engine.set_online(OnlineRules{});
    }
    {
        // A guest's NEW through the link: the host's story replaces the own
        // subset, the host's modes and cheats are set at BARRIER_OK; the own
        // settings come back at the DISSOLVE.
        Engine engine{dw4::MountedResources{}};
        auto* sys = engine.get<GameSystem>();
        sys->players[0] = sample_player("p_agumon", 5);
        engine.flags()[2] = 1;  // the own chapter 2
        engine.flags()[24] = 1; // a temporary of the lobby
        o::EngineHooks hooks;
        hooks.engine = [&]() -> Engine& { return engine; };
        o::RoomSettings own;
        own.camera_mode = 0;
        own.light_mode = 1;
        own.fast_loading = true;
        o::GameEngineLink link(hooks, own);
        link.start_online(0, 0b0001);
        check(engine.cheats().fast_loading, "the own cheats at the session's start");
        RoomStory host;
        host.flags[4] = 1;
        host.flags[19] = 1;
        host.folder[2] = 1;
        host.counters[7] = 5;
        host.revision = 9;
        o::RoomSettings hs;
        hs.difficulty = 2;
        hs.camera_mode = 1;
        hs.light_mode = 0;
        hs.rand_seed = 4242;
        hs.rand_enemies = 1;
        w::BarrierOk ok;
        ok.decision = w::Decision::new_instance;
        ok.slot_map = {0, -1, -1, -1};
        ok.mode = w::Mode::solo;
        ok.wid = 7;
        ok.host = 5;
        ok.arrival = w::Arrival::guest_new;
        ok.owner = 5;
        ok.story_mode = w::StoryMode::replace;
        ok.story_revision = host.revision;
        ok.story = story::encode_story(host);
        ok.settings = o::to_wire(hs);
        engine.request_stage("stag0201");
        link.set_barrier(ok);
        check(sys->difficulty == 2 && sys->camera_mode == 1 && sys->light_mode == 0 && engine.cheats().rand_seed == 4242 && !engine.cheats().fast_loading,
              "the host's modes and cheats at BARRIER_OK, before the module reload");
        for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
        check(!engine.barrier_set() && engine.flags().at(4) == 1 && engine.flags().at(2) == 0 && engine.flags().at(19) == 1 &&
                  sys->flag_folder.at(2) == 1 && engine.counters().at(7) == 5 && engine.flags().at(24) == 1,
              "the host's story replaced the own subset (the lobby's temporary stays)");
        // Back home: the own story (replace) and the own settings.
        RoomStory mine;
        mine.flags[2] = 1;
        mine.revision = 4;
        w::BarrierOk home;
        home.decision = w::Decision::dissolve;
        home.slot_map = {0, -1, -1, -1};
        home.mode = w::Mode::hub;
        home.story_mode = w::StoryMode::replace;
        home.story_revision = mine.revision;
        home.story = story::encode_story(mine);
        engine.request_stage("stagml02");
        link.set_barrier(home);
        check(sys->difficulty == 0 && sys->camera_mode == 0 && sys->light_mode == 1 && engine.cheats().fast_loading && engine.cheats().rand_seed == 0,
              "the own modes and cheats back at the DISSOLVE (before the module reload)");
        check(engine.redirect_pending_stage("stagml11", 3), "a not-in-step guest's barrier into stagML02 is redirected home");
        for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
        check(engine.flags().at(2) == 1 && engine.flags().at(4) == 0 && sys->flag_folder.at(2) == 0 && engine.counters().at(7) == 0 &&
                  engine.stage_snapshot()->stage == "stagml11",
              "home on the own story, in the lobby");
        engine.set_online(OnlineRules{});
    }
    {
        // M1: a restore keeps the snapshot's cheats; the member's own settings
        // no longer go over them.
        std::vector<std::uint8_t> bytes;
        {
            Engine host{dw4::MountedResources{}};
            OnlineRules rules;
            rules.enabled = true;
            rules.present = 1;
            host.set_online(rules);
            host.cheats().rand_seed = 777;
            host.cheats().rand_enemies = 2;
            host.cheats().fast_loading = false;
            host.request_stage("stagxx01");
            for (int i = 0; i < 40 && !host.stage_snapshot(); ++i) host.step(pads);
            bytes = host.snapshot_bytes(SnapshotForm::raw);
            host.set_online(OnlineRules{});
        }
        std::optional<Engine> holder;
        o::EngineHooks hooks;
        hooks.engine = [&]() -> Engine& { return *holder; };
        hooks.fresh_engine = [&] {
            holder.reset();
            holder.emplace(dw4::MountedResources{});
        };
        o::RoomSettings own;
        own.fast_loading = true;
        own.rand_seed = 1;
        own.rand_drops = true;
        o::GameEngineLink link(hooks, own);
        check(!bytes.empty() && link.restore(bytes), "the snapshot restores");
        check(holder->cheats().rand_seed == 777 && holder->cheats().rand_enemies == 2 && !holder->cheats().fast_loading && holder->cheats().drop_seed == 0,
              "a restore keeps the snapshot's cheats (M1)");
        link.start_online(1, 0b0011);
        check(holder->cheats().rand_seed == 777 && !holder->cheats().fast_loading, "also after the session's start_online");
        holder->set_online(OnlineRules{});
    }
    {
        // HOME forks exactly its mask: the defeated or living alike (no side
        // rule), at the give-up's frame.
        for (int identity = 0; identity < 2; ++identity) {
            Engine engine{dw4::MountedResources{}};
            auto* sys = engine.get<GameSystem>();
            sys->players[0] = sample_player("p_agumon", 5);
            sys->players[1] = sample_player("p_dorumon", 5);
            OnlineRules rules;
            rules.enabled = true;
            rules.present = 0b0011;
            engine.set_online(rules);
            engine.set_split_identity(identity);
            check(!engine.online_depart_home(), "no local way home for a group");
            const auto frame = engine.frame();
            const bool departs = engine.online_home(0b0010);
            check(departs == (identity == 1), "HOME(slot 1): only slot 1's copy departs");
            check(engine.online().present == (identity == 1 ? 0b0010 : 0b0001), "each copy keeps its side");
            const auto split = engine.take_split();
            check(split && split->child == 0b0010 && split->frame == frame && split->local_leaves == (identity == 1),
                  "the fork is reported (the leavers are the child)");
            engine.set_online(OnlineRules{});
        }
        Engine engine{dw4::MountedResources{}};
        OnlineRules rules;
        rules.enabled = true;
        rules.present = 0b0011;
        engine.set_online(rules);
        engine.set_split_identity(0);
        check(!engine.online_home(0b0100), "HOME for an absent slot does nothing");
        check(engine.online().present == 0b0011 && !engine.take_split(), "no fork for an absent slot");
        engine.set_online(OnlineRules{});
        check(!engine.online_home(0b0001), "nothing offline");
    }
}

// 5.3 (the round 63 review): inside a member's own scene the instance-wide
// control commands reach that member alone - stag0302's Gekomon demo
// (demo00.lua) sends PLAYER -1 SQ_WAIT and MODELCTRL -1 ONCTRL, which in the
// original reach every player and hand every model its control back, also a
// member frozen in its exit prompt.
void scoped_commands() {
    Engine engine{dw4::MountedResources{}};
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0011;
    engine.set_online(rules);
    std::string storage;
    Packet packet;
    std::optional<std::string_view> name;
    std::int32_t index = -1;
    {
        const Engine::SceneScope scope(engine, 1);
        check(!engine.scope_message("PLAYER", name, index, "OFCTRL", packet, storage) && engine.own_input_held(1) && !engine.own_input_held(0),
              "scope: PLAYER -1 OFCTRL holds the member's own input");
        index = -1;
        check(engine.scope_message("PLAYER", name, index, "SQ_WAIT", packet, storage) && index == 1,
              "scope: PLAYER -1 SQ_WAIT reaches the member's own player alone");
        index = -1;
        check(!engine.scope_message("MODELCTRL", name, index, "ONCTRL", packet, storage) && !engine.own_input_held(1),
              "scope: MODELCTRL -1 ONCTRL gives the member its input back and no other model its control");
        index = -1;
        check(!engine.scope_message("MODELCTRL", name, index, "OFCTRL", packet, storage) && engine.own_input_held(1),
              "scope: MODELCTRL -1 OFCTRL holds the member's own input");
        index = 0;
        std::optional<std::string_view> npc = std::string_view("n_gekoa");
        check(engine.scope_message("MODELCTRL", npc, index, "SQ_DEMO0302", packet, storage) && npc && *npc == "n_gekoa" && index == 0,
              "scope: a named model's command reaches it unchanged");
        engine.hold_own_input(1, false, false);
    }
    index = -1;
    check(engine.scene_scope() < 0 && engine.scope_message("PLAYER", name, index, "SQ_WAIT", packet, storage) && index == -1,
          "no scope: every player as the original");
    engine.set_online(OnlineRules{});
}

// 6.5: a LEAVE that waits for a membership-safe step marks the slot leaving:
// its pad is neutral and connected, and its readers (a prompt it owns, a
// status window: SUBWND reads window.player through pad_reader_slot) get the
// leader's pad until the LEAVE applies.
void leaving_redirect() {
    Engine engine{dw4::MountedResources{}};
    auto* sys = engine.get<GameSystem>();
    sys->players[0] = sample_player("p_agumon", 7);
    sys->players[1] = sample_player("p_dorumon", 21);
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0011;
    engine.set_online(rules);
    check(engine.pad_reader_slot(1, 1) == 1, "slot 1 reads its own pad");
    engine.online_mark_leaving(1);
    check(engine.online().leaving == 0b0010, "slot 1 is leaving");
    check(engine.pad_reader_slot(1, 1) == 0 && engine.leader() == 0, "its readers take the leader's pad");
    engine.set_pad_input_enabled(true);
    std::array<PadSample, 4> in{};
    in[0] = PadSample{true, {}, {}, dw4::pad_button::a};
    in[1] = PadSample{false, {0.5f, 0.0f}, {}, dw4::pad_button::a}; // (the relay no longer carries it: disconnected)
    engine.step(in);
    check(engine.pads()[1].connected && engine.pads()[1].buttons.held == 0, "its pad is neutral and connected");
    check(engine.pads()[0].buttons.held & dw4::pad_button::a, "the leader plays on");
    engine.online_mark_leaving(3);
    check(engine.online().leaving == 0b0010, "an absent slot is not marked");
    engine.online_remove_player(1);
    check(engine.online().leaving == 0 && engine.online().present == 0b0001, "the LEAVE clears the mark");
    engine.set_online(OnlineRules{});
    Engine offline{dw4::MountedResources{}};
    offline.online_mark_leaving(1);
    check(offline.online().leaving == 0 && offline.pad_reader_slot(1, 1) == 1, "nothing offline");
}

// ---------------------------------------------------------------------------
// With game data
// ---------------------------------------------------------------------------
struct Planned {
    enum Kind { join, remove, split, give_up, kill, barrier } kind{};
    std::uint64_t earliest{}; // the first pre-step frame it may apply at
    int slot{};
    PlayerCarry carry;
    int point{};
    std::uint8_t mask{};
    ForkKind fork{};
    std::string stage;     // barrier: the NEXTSTAGE target
    BarrierResult result;  // barrier: BARRIER_OK
};

struct Applied {
    std::uint64_t frame{};
    std::size_t planned{};
};

struct Scenario {
    std::string name;
    std::string stage;
    int players = 1;          // joined at the start (slots 0..n-1)
    std::vector<std::string> species; // per starting slot
    std::uint64_t steps{};    // total steps from the start
    int identity = 0;         // the split identity of the recorded copy
    std::vector<Planned> plan;
    std::uint64_t join_at{};  // the joiner restores the instance's bytes at this pre-step frame (0: none)
    // B+X+START on slot 1 from this pre-step frame for 240 frames (0: none).
    std::uint64_t reset_combo_at{};
    std::array<PadSample, 4> pads(std::uint64_t frame) const;
    // The pads of chosen slots replaced (a menu's presses), and a look at the
    // engine after every step of the recorded run (A).
    std::function<void(std::uint64_t frame, std::array<PadSample, 4>& pads)> shape;
    std::function<void(Engine& engine, std::uint64_t frame)> observe;
    // The same change on every engine (the recorded run, the second engine
    // and the joiner's catch-up and live steps) before the step of a
    // pre-step frame: what a member brings along, like a weapon in its
    // Device Folder.
    std::function<void(Engine& engine, std::uint64_t frame)> edit;
    // After every step of run_scenario's runs (the recorded run and the
    // second engine; not the joiner): that machine's presentation, its view
    // slot run_scenario's `view_slot` (its sound output, Listening).
    std::function<void(Engine& engine)> listen;
};

PadSample pad_for(std::uint64_t frame, int slot) {
    PadSample p;
    p.connected = true;
    // Walk in a slot-specific direction that turns every few seconds, attack
    // and jump now and then; sticks on the GameCube's 1/74 steps.
    const std::uint64_t phase = (frame / std::uint64_t(150 + 40 * slot) + std::uint64_t(slot)) % 8;
    static const int dirs[8][2] = {{0, 60}, {42, 42}, {60, 0}, {42, -42}, {0, -60}, {-42, -42}, {-60, 0}, {-42, 42}};
    if ((frame / 90) % 5 != 4) {
        p.left.x = float(dirs[phase][0]) / 74.0f;
        p.left.y = float(dirs[phase][1]) / 74.0f;
    }
    if ((frame + std::uint64_t(slot) * 11) % 37 < 2) p.buttons |= dw4::pad_button::a;
    if ((frame + std::uint64_t(slot) * 7) % 211 < 2) p.buttons |= dw4::pad_button::x;
    return p;
}

struct Recording {
    std::map<std::uint64_t, std::uint64_t> fingerprints; // post-step frame -> net fingerprint
    std::vector<Applied> applied;
    std::vector<std::uint8_t> join_bytes;               // the visit's snapshot at join_at
    std::vector<std::array<PadSample, 4>> join_log;     // the steps of the visit before join_at
    std::uint64_t join_serial{};
    std::vector<SplitResult> splits;
    std::uint8_t final_present{};
    std::string final_stage;
    int generated_players{};
    int max_generated{};
    bool rebooted{};
    std::size_t carry_bytes{}; // encode_carry of slot 0 at the end
    double seconds{};
};

std::array<PadSample, 4> pads_at(std::uint64_t frame) {
    std::array<PadSample, 4> pads{};
    for (int s = 0; s < 4; ++s) pads[std::size_t(s)] = pad_for(frame, s);
    return pads;
}

std::array<PadSample, 4> Scenario::pads(std::uint64_t frame) const {
    auto out = pads_at(frame);
    if (reset_combo_at && frame >= reset_combo_at && frame < reset_combo_at + 240)
        out[1].buttons = dw4::pad_button::b | dw4::pad_button::x | dw4::pad_button::start;
    if (shape) shape(frame, out);
    return out;
}

bool predicate_for(const Engine& engine, Planned::Kind kind) {
    return kind == Planned::join ? engine.joinable() : engine.membership_safe();
}

void apply_planned(Engine& engine, const Planned& p) {
    switch (p.kind) {
    case Planned::join: engine.online_join_player(p.slot, p.carry, p.point); break;
    case Planned::remove: engine.online_remove_player(p.slot); break;
    case Planned::split: break; // applied inside the step (below)
    case Planned::give_up: engine.online_intent(p.slot, IntentKind::give_up, 0); break;
    case Planned::kill: {
        // A defeat as in a fight: no HP left (GAMERAM ADDHP, absolute 0),
        // then the death sequence, whose end (SQ_ERAS) leaves the capsule.
        const Messenger::PortOnly port_only(engine.messenger());
        Packet packet;
        parse_packet_arguments("I<" + std::to_string(p.slot) + ">/I<0>/I<0>/I<0>", packet);
        engine.messenger().send(engine, "GAMERAM", std::nullopt, 0, "ADDHP", packet);
        const auto& digimon = engine.get<GameSystem>()->players[std::size_t(p.slot)].digimon;
        Packet dead;
        engine.messenger().send(engine, "PLAYER", std::string_view(digimon), p.slot, "SQ_DEAD", dead);
        break;
    }
    case Planned::barrier:
        // A NEXTSTAGE and, while parked, BARRIER_OK.
        engine.request_stage(p.stage);
        engine.set_barrier(p.result);
        break;
    }
}

// One step as the hosts run it (the traversal after every step that
// updated), with the split of a planned fork applied inside the step through
// the same call the online overrides make.
void host_step(Engine& engine, const std::array<PadSample, 4>& pads, const Planned* split) {
    if (split) (void)engine.online_split(split->mask, split->fork);
    engine.step(pads);
    if (!engine.held()) engine.traverse_scene();
}

// `replayed`: the applied events of an earlier run to repeat at their frames
// (B and the joiner), else the plan decides by the predicates (A).
// `view_slot`: the member whose machine this engine is (presentation only).
Recording run_scenario(const std::filesystem::path& data, const Scenario& sc, const std::vector<Applied>* replayed, int view_slot = 0) {
    Recording rec;
    const auto t0 = std::chrono::steady_clock::now();
    Engine engine(data);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_online_tests_cards");
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    for (int s = 0; s < sc.players; ++s) {
        sys->players[std::size_t(s)].joined = true;
        if (s < int(sc.species.size())) sys->players[std::size_t(s)].digimon = sc.species[std::size_t(s)];
    }
    OnlineRules rules;
    rules.enabled = true;
    rules.present = std::uint8_t((1u << sc.players) - 1u);
    engine.set_online(rules);
    engine.set_split_identity(sc.identity);
    engine.set_view_slot(view_slot);
    engine.request_stage(sc.stage);
    std::size_t next_plan = 0, next_replay = 0;
    std::uint64_t log_serial = 0;
    std::vector<std::array<PadSample, 4>> log;
    for (std::uint64_t i = 0; i < sc.steps; ++i) {
        const std::uint64_t frame = engine.frame();
        if (sc.join_at && frame == sc.join_at) {
            rec.join_bytes = engine.snapshot_bytes(SnapshotForm::raw);
            rec.join_log = log;
            rec.join_serial = engine.stage_snapshot() ? engine.stage_snapshot()->serial : 0;
        }
        const Planned* split = nullptr;
        if (replayed) {
            while (next_replay < replayed->size() && (*replayed)[next_replay].frame == frame) {
                const auto& p = sc.plan[(*replayed)[next_replay].planned];
                check(predicate_for(engine, p.kind), sc.name + ": a replayed event's predicate holds at its frame");
                if (p.kind == Planned::split) split = &p;
                else apply_planned(engine, p);
                ++next_replay;
            }
        } else if (next_plan < sc.plan.size() && frame >= sc.plan[next_plan].earliest && predicate_for(engine, sc.plan[next_plan].kind)) {
            const auto& p = sc.plan[next_plan];
            rec.applied.push_back({frame, next_plan});
            if (p.kind == Planned::split) split = &p;
            else apply_planned(engine, p);
            ++next_plan;
        }
        const auto pads = sc.pads(frame);
        if (sc.edit) sc.edit(engine, frame);
        host_step(engine, pads, split);
        if (auto s = engine.take_split()) rec.splits.push_back(*s);
        rec.fingerprints[engine.frame()] = engine.net_fingerprint();
        if (!replayed && sc.observe) sc.observe(engine, engine.frame());
        if (sc.listen) sc.listen(engine);
        rec.rebooted = rec.rebooted || engine.rebooting();
        if (const auto* models = engine.get<ModelCtrlManager>()) {
            int generated = 0;
            for (int s = 0; s < 4; ++s)
                if (const auto* p = models->player(s); p && p->generated) ++generated;
            rec.max_generated = std::max(rec.max_generated, generated);
        }
        if (const auto* snapshot = engine.stage_snapshot(); snapshot && snapshot->serial != log_serial) {
            log_serial = snapshot->serial;
            log.clear();
        } else {
            log.push_back(pads);
        }
    }
    if (!replayed) check(next_plan == sc.plan.size(), sc.name + ": every planned event applied (" + std::to_string(next_plan) + "/" +
                                                       std::to_string(sc.plan.size()) + ")");
    rec.final_present = engine.online().present;
    rec.final_stage = engine.stage_name();
    if (const auto* models = engine.get<ModelCtrlManager>())
        for (int s = 0; s < 4; ++s)
            if (const auto* p = models->player(s); p && p->generated) ++rec.generated_players;
    rec.carry_bytes = encode_carry(engine.carry_player(0)).size();
    rec.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    engine.set_online(OnlineRules{});
    return rec;
}

// The joiner: a fresh engine from the instance's snapshot bytes, the visit's
// log replayed (catch-up, replay mode), then live with the same pads and
// events as the instance.
Recording run_joiner(const std::filesystem::path& data, const Scenario& sc, const Recording& a) {
    Recording rec;
    Engine engine(data);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_online_tests_cards");
    const auto snapshot = decode_snapshot(a.join_bytes);
    engine.restore(snapshot);
    check(engine.online().enabled, sc.name + ": the restored engine is online");
    // An observer while it catches up: no split identity, the instance's
    // fork sides instead (6.7).
    engine.set_split_identity(-1);
    std::vector<ForkSide> sides;
    for (const auto& split : a.splits) sides.push_back({split.frame, split.leavers, split.local_leaves});
    engine.set_fork_sides(sides);
    if (!engine.held()) engine.traverse_scene();
    engine.set_replay(true);
    for (const auto& pads : a.join_log) {
        const std::uint64_t frame = engine.frame();
        for (const auto& applied : a.applied)
            if (applied.frame == frame && sc.plan[applied.planned].kind != Planned::split) apply_planned(engine, sc.plan[applied.planned]);
        const Planned* split = nullptr;
        for (const auto& applied : a.applied)
            if (applied.frame == frame && sc.plan[applied.planned].kind == Planned::split) split = &sc.plan[applied.planned];
        if (sc.edit) sc.edit(engine, frame);
        host_step(engine, pads, split);
        (void)engine.take_split();
    }
    engine.set_replay(false);
    engine.set_split_identity(sc.identity);
    check(engine.frame() == sc.join_at, sc.name + ": the catch-up ends at the join frame");
    const auto at = a.fingerprints.find(engine.frame());
    check(at != a.fingerprints.end() && at->second == engine.net_fingerprint(), sc.name + ": the joiner equals the instance after the catch-up");
    std::size_t next = 0;
    while (next < a.applied.size() && a.applied[next].frame < engine.frame()) ++next;
    for (std::uint64_t frame = engine.frame(); frame < a.fingerprints.rbegin()->first;) {
        const Planned* split = nullptr;
        while (next < a.applied.size() && a.applied[next].frame == frame) {
            const auto& p = sc.plan[a.applied[next].planned];
            if (p.kind == Planned::split) split = &p;
            else apply_planned(engine, p);
            ++next;
        }
        if (sc.edit) sc.edit(engine, frame);
        host_step(engine, sc.pads(frame), split);
        (void)engine.take_split();
        rec.fingerprints[engine.frame()] = engine.net_fingerprint();
        frame = engine.frame();
    }
    engine.set_online(OnlineRules{});
    return rec;
}

std::size_t compare(const Recording& a, const Recording& b, const std::string& what) {
    std::size_t compared = 0;
    for (const auto& [frame, fp] : b.fingerprints) {
        const auto it = a.fingerprints.find(frame);
        if (it == a.fingerprints.end()) continue;
        check(it->second == fp, what + ": net fingerprints differ from frame " + std::to_string(frame));
        ++compared;
    }
    return compared;
}

PlayerCarry carry_of(const char* digimon, int level, const char* weapon) {
    PlayerCarry c;
    c.slot = GameSystem::PlayerSlot{};
    c.slot.digimon = digimon;
    c.slot.weapons = {weapon, "", ""};
    c.slot.stats.level = level;
    c.personal.gate_stage_name = "GateOff";
    c.personal.gate_stage_no = -1;
    return c;
}

// 6.7: the transition steps take the pads of the barrier tick. Two machines
// that execute the same NEXTSTAGE but sample different pads while they run
// the module reload, its held fields and the load step still take the same
// load snapshot (the load step's pads are in it) and stay equal.
struct TransitionRun {
    std::vector<std::uint8_t> canonical; // the new visit's snapshot
    std::map<std::uint64_t, std::uint64_t> fingerprints;
    std::uint64_t barrier_frame{}, load_frame{};
};

TransitionRun run_transition(const std::filesystem::path& data, bool noise) {
    TransitionRun run;
    Engine engine(data);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_online_tests_cards");
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    sys->players[1].joined = true;
    sys->players[1].digimon = "p_dorumon";
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0011;
    engine.set_online(rules);
    engine.set_split_identity(0);
    engine.request_stage("dng101b1");
    std::uint64_t serial = 0;
    bool posted = false;
    for (int i = 0; i < 3200; ++i) {
        const std::uint64_t frame = engine.frame();
        if (!posted && frame >= 1100 && engine.membership_safe()) {
            // STAGECTL NEXTSTAGE delivered inside the next step, as a script's.
            Packet next;
            next.strings.emplace_back("dng101b2");
            engine.messenger().post(engine.time() + kFrameNs, "STAGECTL", std::nullopt, -1, "NEXTSTAGE", std::move(next));
            posted = true;
        }
        auto pads = pads_at(frame);
        // While the transition runs, this machine's controllers do anything.
        if (noise && engine.pending_stage())
            for (auto& p : pads) {
                p.buttons = dw4::pad_button::b | dw4::pad_button::x | std::uint32_t(frame % 7 == 0 ? dw4::pad_button::start : 0);
                p.left = {float(frame % 74) / 74.0f, -0.5f};
            }
        const bool before = engine.pending_stage().has_value();
        host_step(engine, pads, nullptr);
        if (!before && engine.pending_stage() && !run.barrier_frame) run.barrier_frame = engine.frame();
        if (const auto* snapshot = engine.stage_snapshot(); snapshot && snapshot->serial != serial) {
            serial = snapshot->serial;
            if (snapshot->stage == "dng101b2") {
                run.canonical = engine.snapshot_bytes(SnapshotForm::canonical);
                run.load_frame = engine.frame();
            }
        }
        run.fingerprints[engine.frame()] = engine.net_fingerprint();
    }
    engine.set_online(OnlineRules{});
    return run;
}

void transition_pads(const std::filesystem::path& data) {
    const auto quiet = run_transition(data, false);
    const auto noisy = run_transition(data, true);
    std::cout << "  transition: barrier tick at frame " << quiet.barrier_frame << ", dng101b2 load step at " << quiet.load_frame << '\n';
    check(quiet.barrier_frame && quiet.load_frame > quiet.barrier_frame, "the NEXTSTAGE ran and dng101b2 loaded");
    check(!quiet.canonical.empty() && quiet.canonical == noisy.canonical, "the load snapshots are equal whatever the pads of the transition steps");
    check(quiet.fingerprints == noisy.fingerprints, "and the machines stay equal");
}

// The point a barrier names (BARRIER, the entrance a JOIN puts the joiner in
// at): the one the exit leads to, which its SETGENERATEPOS set before its
// NEXTSTAGE, not the one the departing stage was entered at (the stage
// snapshot's; that put a quest member who came through stag0401 point 3 in at
// point 0, across the field from its instance: S16 with real clients).
void barrier_point(const std::filesystem::path& data) {
    Engine engine(data);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_online_tests_cards");
    engine.get<GameSystem>()->direct_start = true;
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0001;
    engine.set_online(rules);
    engine.set_split_identity(0);
    engine.request_stage("dng101b1");
    dw4::game::online::EngineHooks hooks;
    hooks.engine = [&]() -> Engine& { return engine; };
    const dw4::game::online::GameEngineLink link(hooks, {});
    bool posted = false;
    // (Until the exit's stage is pending: dng101b1's own request is pending at first.)
    for (int i = 0; i < 3000 && !(posted && engine.pending_stage()); ++i) {
        if (!posted && engine.frame() >= 1100 && engine.membership_safe()) {
            // An exit's pair of messages, as the lobby gate's (mate00.lua: point 3 of stag0401).
            Packet point;
            point.ints.push_back(3);
            engine.messenger().post(engine.time() + kFrameNs, "PLAYERPOINT", std::nullopt, -1, "SETGENERATEPOS", std::move(point));
            Packet next;
            next.strings.emplace_back("stag0401");
            engine.messenger().post(engine.time() + kFrameNs, "STAGECTL", std::nullopt, -1, "NEXTSTAGE", std::move(next));
            posted = true;
        }
        host_step(engine, pads_at(engine.frame()), nullptr);
    }
    check(engine.pending_stage() && *engine.pending_stage() == "stag0401", "the exit's NEXTSTAGE is pending (the barrier)");
    check(engine.stage_snapshot() && engine.stage_snapshot()->point_no == 0, "dng101b1 was entered at point 0");
    check(link.pending_point() == 3, "the barrier names the point the exit leads to (3), not the departing stage's entrance (" +
                                         std::to_string(link.pending_point()) + ")");
    engine.set_online(OnlineRules{});
}

// ---------------------------------------------------------------------------
// A machine's sound (SEAMLESS.md 5.3, fix-own-window-sound): after every step
// the engine's audio is rendered as the online client renders it
// (GameEngineLink's advance_music: one field of samples through
// SoundManager::render, so the real mixer and its filter run, with the owners
// the run gave the sounds and this engine's listener, its view slot), and
// every sound is noted: its first frame, name and member (held_sounds) and
// the output's verdict (keep_output_sounds: the member the mixer took it for,
// played or left out).
// ---------------------------------------------------------------------------
struct Listening {
    struct Sound {
        std::uint64_t frame{};
        std::string name;
        int owner = -1;
        bool held{};                // the game held it (held_sounds)
        bool heard{}, dropped{};    // the output played it / left it out
        int output_owner = -2;      // the member the output took it for
    };
    std::map<std::uint64_t, Sound> sounds; // by play id
    int listener = -1;
    std::vector<std::int16_t> pcm;
    // After a step (`frame`: the engine's frame after it).
    void step(Engine& engine) {
        auto* sound = engine.get<SoundManager>();
        if (!sound) return;
        sound->keep_output_sounds(true);
        listener = engine.online().enabled ? engine.view_slot() : -1;
        for (const auto& held : sound->held_sounds()) {
            auto& s = sounds[held.serial];
            if (!s.held) s = {engine.frame(), held.name, held.owner, true};
        }
        constexpr std::uint64_t rate = SoundManager::kOutputRate;
        const auto upto = [](std::uint64_t f) { return f * rate * 1001 / 60000; };
        const std::uint64_t f = engine.frame();
        const std::size_t n = std::size_t(upto(f) - upto(f ? f - 1 : 0));
        pcm.resize(n * 2);
        if (!engine.rebooting()) sound->render(pcm.data(), n);
        for (const auto& o : sound->take_output_sounds()) {
            auto& s = sounds[o.serial];
            (o.heard ? s.heard : s.dropped) = true;
            s.output_owner = o.owner;
        }
    }
    // The output's filter on this machine: every sound it met went by the
    // member the game gave it (a removed or wrong filter, a sound the output
    // took for another member, fails), played if it is the instance's or the
    // listener's own, left out if another member's.
    std::string verdicts(int& own_heard, int& other_dropped, int& instance_heard) const {
        std::string wrong;
        own_heard = other_dropped = instance_heard = 0;
        for (const auto& [serial, s] : sounds) {
            if (!s.heard && !s.dropped) continue;
            const bool should = s.owner < 0 || s.owner == listener;
            const bool right = s.held && s.output_owner == s.owner && (should ? s.heard && !s.dropped : s.dropped && !s.heard);
            if (!right)
                wrong += " " + s.name + "#" + std::to_string(serial) + "@" + std::to_string(s.frame) + " (owner " + std::to_string(s.owner) +
                         ", output's " + std::to_string(s.output_owner) + (s.heard ? ", played" : "") + (s.dropped ? ", left out" : "") + ")";
            if (s.owner >= 0 && s.owner == listener && s.heard) ++own_heard;
            if (s.owner >= 0 && s.owner != listener && s.dropped) ++other_dropped;
            if (s.owner < 0 && s.heard) ++instance_heard;
        }
        return wrong;
    }
    void print(std::uint64_t from, std::uint64_t to) const {
        for (const auto& [serial, s] : sounds)
            if (s.held && s.frame >= from && s.frame < to)
                std::cout << ' ' << s.name << '@' << s.frame << '/' << s.owner << (s.heard ? "+" : "") << (s.dropped ? "-" : "");
    }
};

// ---------------------------------------------------------------------------
// Own talks and gifts (SEAMLESS.md 5.3, the round 63 review): members of one
// online instance in a stage, driven by `act` before every step (their pads,
// port-only sends); the net fingerprints of every step.
// ---------------------------------------------------------------------------
using MembersAct = std::function<void(Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads)>;

std::map<std::uint64_t, std::uint64_t> run_members(const std::filesystem::path& data, const std::string& stage, int players,
                                                   std::uint64_t steps, const std::function<void(Engine&)>& setup,
                                                   const MembersAct& act) {
    std::map<std::uint64_t, std::uint64_t> fingerprints;
    Engine engine(data);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_online_tests_cards");
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    for (int s = 0; s < players; ++s) sys->players[std::size_t(s)].joined = true;
    if (setup) setup(engine);
    OnlineRules rules;
    rules.enabled = true;
    rules.present = std::uint8_t((1u << players) - 1u);
    engine.set_online(rules);
    engine.set_split_identity(0);
    engine.request_stage(stage);
    for (std::uint64_t i = 0; i < steps; ++i) {
        std::array<PadSample, 4> pads{};
        for (int s = 0; s < players; ++s) pads[std::size_t(s)].connected = true;
        act(engine, engine.frame(), pads);
        host_step(engine, pads, nullptr);
        fingerprints[engine.frame()] = engine.net_fingerprint();
    }
    engine.set_online(OnlineRules{});
    return fingerprints;
}

// The input scripts' SEND PLAYER MOVETRANS: a member placed before an NPC.
void place_member(Engine& engine, int slot, const char* where) {
    Packet packet;
    parse_packet_arguments(where, packet);
    const Messenger::PortOnly port(engine.messenger());
    engine.messenger().send(engine, "PLAYER", std::nullopt, slot, "MOVETRANS", packet);
}

std::string seq_of(Engine& engine, std::string_view name, int index) {
    auto* models = engine.get<ModelCtrlManager>();
    const auto* ram = models ? models->find(name, index) : nullptr;
    return ram ? ram->seq_name : std::string();
}

// Each member presses A every 60 frames from `from` until its first own talk
// has run and ended (started / ended: the frames, 0 none yet); `both`: two
// own talks ran at once.
struct TalkTracker {
    std::array<std::uint64_t, 4> started{}, ended{};
    bool both = false;
    void press(Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads, std::uint8_t members, std::uint64_t from) {
        int talking = 0;
        for (int s = 0; s < 4; ++s) {
            if (!(members & (1u << s))) continue;
            const bool running = engine.own_scene_running(s);
            talking += running ? 1 : 0;
            if (running && !started[std::size_t(s)]) started[std::size_t(s)] = frame;
            if (!running && started[std::size_t(s)] && !ended[std::size_t(s)]) ended[std::size_t(s)] = frame;
            if (!ended[std::size_t(s)] && frame >= from && (frame - from) % 60 < 3) pads[std::size_t(s)].buttons = dw4::pad_button::a;
        }
        both = both || talking > 1;
    }
    bool done(std::uint8_t members) const {
        for (int s = 0; s < 4; ++s)
            if ((members & (1u << s)) && !ended[std::size_t(s)]) return false;
        return true;
    }
};

// The sounds of own talks (fix-own-window-sound review, SEAMLESS.md 5.3): a
// talk or map recorder is the talking member's own scene; the sounds of its
// window copies (i_talkwn@N, i_talkky@N, the portrait n_*ic@N, the floor map
// j_map*@N) and its scripts belong to that member, start while its talk runs
// and play on its machine alone; the instance's sounds play everywhere. `ear`
// listened on the machine of its view slot.
void talk_sounds(const Listening& ear, const TalkTracker& talks, std::uint8_t talkers, const std::string& what) {
    constexpr std::uint64_t kAfter = 40; // a talk's closing sounds after its scene ended
    std::cout << "  " << what << " sounds (name@frame/owner, + played, - left out on machine " << ear.listener << "):";
    for (int s = 0; s < 2; ++s)
        if (talkers & (1u << s)) {
            std::cout << " talk " << s << ":";
            ear.print(talks.started[std::size_t(s)], talks.ended[std::size_t(s)] + kAfter);
        }
    std::cout << '\n';
    std::string strays;
    std::array<int, 4> own{};
    std::array<std::set<std::string>, 4> own_names;
    for (const auto& [serial, s] : ear.sounds) {
        if (!s.held || s.owner < 0) continue;
        const auto o = std::size_t(s.owner);
        const bool talking = o < 4 && (talkers & (1u << o)) && talks.started[o] && s.frame + 2 >= talks.started[o] &&
                             s.frame <= talks.ended[o] + kAfter;
        if (talking) {
            ++own[o];
            own_names[o].insert(s.name);
        } else {
            strays += " " + s.name + "@" + std::to_string(s.frame) + "/" + std::to_string(s.owner);
        }
    }
    // (An own talk's sound the instance plays instead: a name the talk's own
    // sounds have, started by the instance while that talk ran.)
    std::string leaked;
    for (const auto& [serial, s] : ear.sounds)
        for (std::size_t o = 0; o < 4; ++o)
            if (s.held && s.owner < 0 && own_names[o].contains(s.name) && talks.started[o] && s.frame >= talks.started[o] &&
                s.frame <= talks.ended[o] + kAfter)
                leaked += " " + s.name + "@" + std::to_string(s.frame);
    for (int s = 0; s < 2; ++s)
        if (talkers & (1u << s))
            check(own[std::size_t(s)] > 0, what + ": slot " + std::to_string(s) + "'s talk starts sounds as its own");
    check(strays.empty(), what + ": every own sound belongs to its member's talk, started while it ran:" + strays);
    check(leaked.empty(), what + ": no own talk's sound is the instance's (heard on every machine):" + leaked);
    int own_heard = 0, other_dropped = 0, instance_heard = 0;
    const auto wrong = ear.verdicts(own_heard, other_dropped, instance_heard);
    check(wrong.empty(), what + ": the output on machine " + std::to_string(ear.listener) +
                             " plays the instance's sounds and its member's own, leaves out the other's:" + wrong);
    const bool talked_here = ear.listener >= 0 && (talkers & (1u << ear.listener));
    const bool talked_elsewhere = (talkers & ~(1u << std::max(ear.listener, 0)) & 0x3u) != 0;
    check((!talked_here || own_heard > 0) && (!talked_elsewhere || other_dropped > 0) && instance_heard > 0,
          what + ": machine " + std::to_string(ear.listener) + " played " + std::to_string(own_heard) + " own and " +
              std::to_string(instance_heard) + " instance sounds, left out " + std::to_string(other_dropped) + " of the other member");
}

void own_talks(const std::filesystem::path& data) {
    // a) stag0101: slot 0 before the field recorder n_recorder#1, slot 1
    // before n_recorder#0 across the field; both strike theirs in the same
    // frame. The review's harness: both talks ran at once and shared the
    // talk globals (g_npcRamNo, g_messPlayerNo), slot 0's close set
    // n_recorder#0 back and slot 0's scene never ended. Now talks wait for
    // each other (the original's one talk at a time): one starts, the other
    // member's strike only hits, and its talk runs after the first ended.
    // Their sounds: the first run listens on slot 0's machine, the second on
    // slot 1's (talk_sounds).
    {
        TalkTracker talks;
        std::uint64_t idle_at = 0;
        std::string seq0, seq1;
        bool idle = false;
        Listening ear0, ear1;
        const auto act = [&](Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads) {
            if (frame) ear0.step(engine);
            if (frame == 900) {
                place_member(engine, 0, "V<482,50,136>/V<0,180,0>");
                place_member(engine, 1, "V<-380,57,-209>/V<0,180,0>");
            }
            talks.press(engine, frame, pads, 0b0011, 960);
            if (!idle_at && talks.done(0b0011)) idle_at = frame + 60;
            if (idle_at && frame == idle_at) {
                seq0 = seq_of(engine, "n_recorder", 0);
                seq1 = seq_of(engine, "n_recorder", 1);
                idle = engine.busy_slots() == 0 && !engine.own_input_held(0) && !engine.own_input_held(1);
            }
        };
        const auto a = run_members(data, "stag0101", 2, 3200, nullptr, act);
        std::cout << "  stag0101 two recorders: talks " << talks.started[0] << "-" << talks.ended[0] << " / " << talks.started[1] << "-"
                  << talks.ended[1] << ", at once " << talks.both << ", recorders " << seq0 << " / " << seq1 << ", idle " << idle << '\n';
        check(talks.started[0] && talks.started[1] && talks.ended[0] && talks.ended[1], "own talks: both members read their recorders");
        // (Both struck at frame 960 and every 60 frames after it.)
        const int first = talks.started[0] <= talks.started[1] ? 0 : 1;
        check(!talks.both && talks.started[std::size_t(1 - first)] >= talks.ended[std::size_t(first)] &&
                  talks.started[std::size_t(first)] < 1100,
              "own talks: the second talk waits for the first (one talk at a time)");
        check(seq0 == "SQ_WAIT" && seq1 == "SQ_WAIT" && idle, "own talks: both recorders back in SQ_WAIT, no scene and no hold left");
        TalkTracker again;
        const auto b = run_members(data, "stag0101", 2, 3200, nullptr, [&](Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads) {
            if (!frame) engine.set_view_slot(1); // (presentation: slot 1's machine)
            else ear1.step(engine);
            if (frame == 900) {
                place_member(engine, 0, "V<482,50,136>/V<0,180,0>");
                place_member(engine, 1, "V<-380,57,-209>/V<0,180,0>");
            }
            again.press(engine, frame, pads, 0b0011, 960);
        });
        check(a == b, "own talks: a second engine agrees (on slot 1's machine)");
        talk_sounds(ear0, talks, 0b0011, "own talks (recorders, slot 0's machine)");
        talk_sounds(ear1, again, 0b0011, "own talks (recorders, slot 1's machine)");
    }
    // b) dngq5b1v (Trader Hole, very hard), the common FLAGFOLDER holds the
    // Strange Figurine (11) that Agumon#0 trades for a Mighty Talon (weapon
    // 175, n_agumon_00v.lua / itemchange2.lua) and Guilmon#0 for a Battle
    // Hawk. Slot 1 alone at Agumon: the Mighty Talon goes into slot 1's
    // device folder, not slot 0's (the scripts name player 0: online that is
    // the talking member). Then slot 0 at Agumon and slot 1 at Guilmon at
    // once: one trade, the other talk after it finds no figurine any more.
    // (The NPC talks' sounds: the run listens on the machine of `view`, talk_sounds.)
    const auto trader = [&](std::uint8_t talkers, const char* where1, std::array<std::size_t, 2>& devices, bool& got175_0, bool& got175_1,
                            bool& figurine, bool& both, int view, const std::string& what) {
        TalkTracker talks;
        Listening ear;
        std::array<std::size_t, 2> before{};
        bool measured = false;
        run_members(
            data, "dngq5b1v", 2, 2900,
            [](Engine& engine) {
                auto* sys = engine.get<GameSystem>();
                sys->difficulty = 2;
                sys->flag_folder[11] = 1;
            },
            [&](Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads) {
                if (!frame) engine.set_view_slot(view);
                else ear.step(engine);
                auto* sys = engine.get<GameSystem>();
                // The quest's opening message (slot 0, the leader's pad).
                if (frame >= 320 && frame <= 640 && (frame - 320) % 80 < 3) pads[0].buttons = dw4::pad_button::a;
                if (frame == 700) {
                    if (talkers & 1) place_member(engine, 0, "V<-80,10,26>/V<0,180,0>");
                    place_member(engine, 1, where1);
                    before = {sys->players[0].devices.size(), sys->players[1].devices.size()};
                }
                if (frame > 700) talks.press(engine, frame, pads, talkers, 760);
                if (frame > 700 && !measured && talks.done(talkers)) {
                    measured = true;
                    devices = {sys->players[0].devices.size() - before[0], sys->players[1].devices.size() - before[1]};
                    auto has175 = [&](int s) {
                        const auto& d = sys->players[std::size_t(s)].devices;
                        return std::any_of(d.begin(), d.end(), [](const ItemDevice& item) { return item.record == 175; });
                    };
                    got175_0 = has175(0);
                    got175_1 = has175(1);
                    const auto found = sys->flag_folder.find(11);
                    figurine = found != sys->flag_folder.end() && found->second;
                }
            });
        both = talks.both;
        talk_sounds(ear, talks, talkers, what);
        return measured;
    };
    {
        std::array<std::size_t, 2> added{};
        bool got0 = false, got1 = false, figurine = true, both = false;
        const bool ran = trader(0b0010, "V<-80,10,26>/V<0,180,0>", added, got0, got1, figurine, both, 0,
                                "own talks (NPC, slot 1 alone, slot 0's machine)");
        std::cout << "  dngq5b1v slot 1 trades alone: devices +" << added[0] << " / +" << added[1] << ", Mighty Talon " << got0 << " / " << got1
                  << ", figurine left " << figurine << '\n';
        check(ran && added[0] == 0 && added[1] == 1 && !got0 && got1 && !figurine,
              "own talks: an exchange trades with the talking member's own folder");
    }
    {
        std::array<std::size_t, 2> added{};
        bool got0 = false, got1 = false, figurine = true, both = false;
        const bool ran = trader(0b0011, "V<80,10,26>/V<0,180,0>", added, got0, got1, figurine, both, 1,
                                "own talks (NPC, both, slot 1's machine)");
        std::cout << "  dngq5b1v Agumon and Guilmon at once: devices +" << added[0] << " / +" << added[1] << ", at once " << both
                  << ", figurine left " << figurine << '\n';
        check(ran && !both && added[0] + added[1] == 1 && !figurine, "own talks: one figurine, one exchange (the talks wait for each other)");
    }
}

// SOUND PLAY's repeat lock online (803151B0: a sound effect of a name started
// less than 49 999 998 ns of world time ago is ignored; fix-own-window-sound's
// review): a member's own sound effect (started inside its scope, like its
// window's) has its own lock, so it swallows neither another member's sound
// of that name nor the instance's, which the other machines hear; it waits
// for its own lock and the instance's (that sound plays on its machine too).
// Two members in stag0101; CURSOR_MOVE played by slot 0's scope, slot 1's
// scope and the instance (-1) at frame 600, each once more in that frame;
// the instance and both scopes at 606; both scopes at 612. ('+' started.)
void own_sound_locks(const std::filesystem::path& data) {
    std::string got;
    run_members(data, "stag0101", 2, 620, nullptr, [&](Engine& engine, std::uint64_t frame, std::array<PadSample, 4>&) {
        auto play = [&](int scope) {
            auto* sound = engine.get<SoundManager>();
            std::set<std::uint64_t> before;
            for (const auto& held : sound->held_sounds()) before.insert(held.serial);
            {
                const Engine::SceneScope in(engine, scope);
                const Messenger::PortOnly port(engine.messenger());
                Packet packet;
                packet.strings.emplace_back("CURSOR_MOVE");
                engine.messenger().send(engine, "SOUND", std::nullopt, -1, "PLAY", packet);
            }
            for (const auto& held : sound->held_sounds())
                if (!before.contains(held.serial) && held.name == "CURSOR_MOVE" && held.owner == scope) return '+';
            return '.';
        };
        std::vector<int> order;
        if (frame == 600) order = {0, 1, -1, 0, 1, -1};
        if (frame == 606) order = {-1, 0, 1};
        if (frame == 612) order = {0, 1};
        for (const int scope : order) got += play(scope);
        if (!order.empty()) got += ' ';
    });
    std::cout << "  stag0101 repeat lock (slot 0, slot 1, instance): " << got << '\n';
    check(got.starts_with("+++"), "own sound locks: a member's own sound swallows neither another member's nor the instance's (" + got + ")");
    check(got == "+++... +.. ++ ", "own sound locks: each waits for its own lock, an own sound for the instance's too (" + got + ")");
}

// The floor map (fix-dungeon-minimap, docs/ROUND_FIX_MAP_NOTES.md): a
// dungeon floor's map j_map<floor> (KIND_MAPBASE) and its cursors j_mapcur
// (KIND_MAPCURSOR, one RAM per joined player), which the map recorder's hit
// script and start.lua (once the floor's map was read) generate. The
// original's class updates (vtable +C0: beNDMWMdlMapBase 803B3A18,
// beNDMWMdlMapCursor 803B3EE8) put the players' centre at the map's origin
// and open each cursor (SQ_OPEN0n) at its player's place on the map. The port
// had neither: every cursor stayed in SQ_WAIT, which never shows it, so no
// player ever saw where he was on the map, offline or online.
struct MapCheck {
    int opened{};       // cursors open, shown, at their player's place
    std::string wrong;  // what was not as the original has it
};

// The generated players' places (taken before a step: the map classes update
// before the players, so a step's map uses the places the step began with).
using PlayerPlaces = std::array<std::optional<Vec3f>, 4>;
PlayerPlaces player_places(Engine& engine) {
    PlayerPlaces out;
    for (const auto& ram : engine.get<ModelCtrlManager>()->rams())
        if (ram->is_player && ram->generated && ram->node && ram->index >= 0 && ram->index < 4)
            out[std::size_t(ram->index)] = Vec3f{ram->node->matrix(3, 0), ram->node->matrix(3, 1), ram->node->matrix(3, 2)};
    return out;
}

// After a step: `map` / `cursor` are the names on this engine ("j_map101b1"
// or a member's own copies "j_map101b1@0" / "j_mapcur@0"); `players` the
// joined slots; `before` the players' places when the step began.
MapCheck check_floor_map(Engine& engine, const std::string& map, const std::string& cursor, std::uint8_t players, const PlayerPlaces& before) {
    MapCheck out;
    auto* models = engine.get<ModelCtrlManager>();
    const auto* actions = engine.get<ActionManager>();
    auto place = [](const ModelCtrlManager::ModelRam* ram) {
        return ram && ram->node ? Vec3f{ram->node->matrix(3, 0), ram->node->matrix(3, 1), ram->node->matrix(3, 2)} : Vec3f{};
    };
    // The players' centre as the original takes it (the sum, then x 1/2, / 3, x 1/4).
    Vec3f centre{};
    int count = 0;
    for (const auto& p : before)
        if (p) {
            centre = centre + *p;
            ++count;
        }
    if (count == 2) centre = {centre.x * 0.5f, 0.0f, centre.z * 0.5f};
    if (count == 3) centre = {centre.x / 3.0f, 0.0f, centre.z / 3.0f};
    if (count == 4) centre = {centre.x * 0.25f, 0.0f, centre.z * 0.25f};
    const auto* base = models->find(map, 0);
    if (!base || !base->generated) {
        out.wrong += " no " + map;
        return out;
    }
    const Vec3f b = place(base);
    if (b.x != -centre.x || b.y != 0.0f || b.z != -centre.z)
        out.wrong += " " + map + " at (" + std::to_string(b.x) + ", " + std::to_string(b.y) + ", " + std::to_string(b.z) +
                     "), the players' centre (" + std::to_string(centre.x) + ", " + std::to_string(centre.z) + ")";
    for (int s = 0; s < 4; ++s) {
        const auto* c = models->find(cursor, s);
        const std::string tag = " " + cursor + "#" + std::to_string(s);
        if (!((players >> s) & 1u)) {
            // (A cursor whose player left stays closed: SQ_CLOSE, the WINCLOSE fade, which ends in no SQ_ERAS.)
            if (c && c->generated && c->seq_name != "SQ_CLOSE") out.wrong += tag + " without a player in " + c->seq_name;
            continue;
        }
        if (!c || !c->generated) {
            out.wrong += tag + " not generated";
            continue;
        }
        const bool open = c->seq_name.starts_with("SQ_OPEN"), shown = !actions || actions->drawn(c->node);
        if (!open) out.wrong += tag + " in " + c->seq_name;
        if (!shown) out.wrong += tag + " not shown";
        const Vec3f p = before[std::size_t(s)].value_or(Vec3f{}), at = place(c);
        if (at.x != p.x + b.x || at.y != 0.0f || at.z != p.z + b.z)
            out.wrong += tag + " at (" + std::to_string(at.x) + ", " + std::to_string(at.z) + "), its player on the map at (" +
                         std::to_string(p.x + b.x) + ", " + std::to_string(p.z + b.z) + ")";
        else if (open && shown)
            ++out.opened;
    }
    return out;
}

// Whether this machine's picture leaves the node out: a subtree root of
// Engine::picture_hidden_roots (another member's own copies) holds it.
bool picture_leaves_out(Engine& engine, const Node* node) {
    std::vector<const Node*> hidden;
    engine.picture_hidden_roots(hidden);
    const std::function<bool(const Node*, int)> holds = [&](const Node* n, int depth) {
        if (!n || depth > 96) return false;
        if (n == node) return true;
        for (const auto* child : n->children)
            if (holds(child, depth + 1)) return true;
        return false;
    };
    for (const auto* root : hidden)
        if (holds(root, 0)) return true;
    return false;
}

// The picture's floor map offsets (Engine::picture_map_shifts) on the machine
// whose member is `view` (presentation only).
std::vector<std::pair<const Node*, Vec3f>> map_shifts(Engine& engine, int view) {
    const int saved = engine.view_slot();
    engine.set_view_slot(view);
    std::vector<std::pair<const Node*, Vec3f>> shifts;
    engine.picture_map_shifts(shifts);
    engine.set_view_slot(saved);
    return shifts;
}

// On the machine of `view`, after a step: the picture must show the view's
// own cursor `cursor`#view exactly in the frame's middle (0, 0) and the floor
// map `map` at -(the view's player when the step began: both map classes
// update before the players move), and move every cursor by the map's
// offset. "" when so.
std::string check_map_shift(Engine& engine, int view, const std::string& map, const std::string& cursor, const PlayerPlaces& before) {
    const auto shifts = map_shifts(engine, view);
    const auto shift_of = [&](const Node* node) -> std::optional<Vec3f> {
        for (const auto& [n, by] : shifts)
            if (n == node) return by;
        return std::nullopt;
    };
    auto* models = engine.get<ModelCtrlManager>();
    const auto* base = models->find(map, 0);
    const auto* own = models->find(cursor, view);
    const auto& began = before[std::size_t(view)];
    if (!base || !base->node || !own || !own->node || !began) return " no map, no own cursor or no player " + std::to_string(view);
    const auto by = shift_of(base->node);
    if (!by) return " " + map + " not moved";
    std::string wrong;
    const float x = base->node->matrix(3, 0) + by->x, z = base->node->matrix(3, 2) + by->z;
    if (std::abs(x + began->x) > 1e-3f || std::abs(z + began->z) > 1e-3f)
        wrong += " " + map + " shown at (" + std::to_string(x) + ", " + std::to_string(z) + "), player " + std::to_string(view) +
                 " at (" + std::to_string(began->x) + ", " + std::to_string(began->z) + ") when the step began";
    if (own->node->matrix(3, 0) + by->x != 0.0f || own->node->matrix(3, 2) + by->z != 0.0f)
        wrong += " " + cursor + "#" + std::to_string(view) + " shown at (" + std::to_string(own->node->matrix(3, 0) + by->x) + ", " +
                 std::to_string(own->node->matrix(3, 2) + by->z) + "), not in the middle";
    int moved = 0;
    for (int s = 0; s < 4; ++s) {
        const auto* c = models->find(cursor, s);
        if (!c || !c->generated) continue;
        const auto with = shift_of(c->node);
        if (!with || with->x != by->x || with->z != by->z) wrong += " " + cursor + "#" + std::to_string(s) + " not moved with the map";
        else ++moved;
    }
    if (!moved) wrong += " no cursor";
    return wrong;
}

// The picture itself (the second review of round fix-map): render() on the
// machine of `view` after a step, then its draw items. The view's own cursor
// `cursor`#view must stand in the frame's middle, the origin of its parent
// space (the per-slot cameras' offset puts it at (0, 0) there), and the floor
// map `map` at -(the view's player when the step began). Unlike
// check_map_shift this sees whether the picture pass adds the offsets
// (TraversalContext::picture_shifts in the traversal), not only the list.
// The cursors share their geometry nodes, so one item of the own cursor's
// subtree in the middle is asked for; without the offset the own cursor
// stands at its player's place on the map, away from the middle while
// another member pulls the map's centre aside (required here). "" when so.
std::string check_map_picture(Engine& engine, int view, const std::string& map, const std::string& cursor, const PlayerPlaces& before) {
    auto* models = engine.get<ModelCtrlManager>();
    const auto* base = models->find(map, 0);
    const auto* own = models->find(cursor, view);
    const auto& began = before[std::size_t(view)];
    if (!base || !base->node || !own || !own->node || !began) return " no map, no own cursor or no player " + std::to_string(view);
    const auto holds = [](const Node* root, const Node* node) {
        const std::function<bool(const Node*, int)> visit = [&](const Node* n, int depth) {
            if (!n || depth > 96) return false;
            if (n == node) return true;
            for (const auto* child : n->children)
                if (visit(child, depth + 1)) return true;
            return false;
        };
        return visit(root, 0);
    };
    // The world matrix of a node's parent space: the placements on its path
    // from the root, none of them animated (else false).
    const auto parent_world = [&](const Node* target, Mat4& out) {
        std::vector<const Node*> path;
        const std::function<bool(const Node*, int)> find = [&](const Node* n, int depth) {
            if (!n || depth > 96) return false;
            path.push_back(n);
            if (n == target) return true;
            for (const auto* child : n->children)
                if (find(child, depth + 1)) return true;
            path.pop_back();
            return false;
        };
        if (!find(engine.global_root(), 0)) return false;
        out = Mat4{};
        for (std::size_t i = 0; i + 1 < path.size(); ++i) {
            const Node* n = path[i];
            if (n->kind == NodeKind::billboard || n->kind == NodeKind::bone_select || n->kind == NodeKind::actor) return false;
            if (n->kind != NodeKind::transform && n->kind != NodeKind::model_node) continue;
            if ((n->sequence && n->sequence->valid) || n->runtime_matrix) return false;
            out = n->matrix * out;
        }
        return true;
    };
    Mat4 map_parent, cursor_parent;
    if (!parent_world(base->node, map_parent) || !parent_world(own->node, cursor_parent))
        return " " + map + " or " + cursor + " not placed by plain matrices";
    const auto at = [](float x, float z, const Mat4& m) {
        return Vec3f{x * m(0, 0) + z * m(2, 0) + m(3, 0), x * m(0, 1) + z * m(2, 1) + m(3, 1), x * m(0, 2) + z * m(2, 2) + m(3, 2)};
    };
    const Vec3f middle = at(0.0f, 0.0f, cursor_parent), map_place = at(-began->x, -began->z, map_parent);
    const Vec3f unshifted = at(own->node->matrix(3, 0), own->node->matrix(3, 2), cursor_parent);
    const auto close_to = [](const DrawItem& item, const Vec3f& p) {
        return std::abs(item.model(3, 0) - p.x) < 1e-3f && std::abs(item.model(3, 2) - p.z) < 1e-3f;
    };
    const int saved = engine.view_slot();
    engine.set_view_slot(view);
    std::vector<DrawItem> items;
    FrameCamera camera;
    Vec4f clear;
    engine.render(items, camera, clear, nullptr);
    engine.set_view_slot(saved);
    int cursor_items = 0, in_middle = 0, map_items = 0, map_placed = 0;
    std::string first;
    for (const auto& item : items) {
        if (holds(own->node, item.node)) {
            ++cursor_items;
            if (close_to(item, middle)) ++in_middle;
        } else if (holds(base->node, item.node)) {
            ++map_items;
            if (close_to(item, map_place)) ++map_placed;
            else if (first.empty()) first = " (" + std::to_string(item.model(3, 0)) + ", " + std::to_string(item.model(3, 2)) + ")";
        }
    }
    std::string wrong;
    if (std::abs(unshifted.x - middle.x) < 1.0f && std::abs(unshifted.z - middle.z) < 1.0f)
        wrong += " " + cursor + "#" + std::to_string(view) + " at the map's centre (the picture cannot tell)";
    if (!in_middle)
        wrong += " " + cursor + "#" + std::to_string(view) + " not in the frame's middle (" + std::to_string(cursor_items) + " items of the cursors)";
    if (!map_placed)
        wrong += " " + map + " not at -(player " + std::to_string(view) + ") (" + std::to_string(map_items) + " items" + first + ")";
    return wrong;
}

// Whether a member's own copies of the floor map or of its cursors are still
// generated.
bool own_floor_map_live(Engine& engine, int slot) {
    for (const auto& ram : engine.get<ModelCtrlManager>()->rams())
        if (ram->generated && Engine::own_copy_slot(ram->info_name) == slot &&
            (ram->info.str(7) == "KIND_MAPBASE" || ram->info.str(7) == "KIND_MAPCURSOR"))
            return true;
    return false;
}

void floor_map(const std::filesystem::path& data) {
    // a) Offline, two players in dng101b1 whose map was read before (flag
    // 291: start.lua generates the map and a cursor per joined player; COUNTER
    // 2 = 101, the dungeon last entered, keeps the dungeon flags 100-299 its
    // start.lua clears otherwise). The cursors open and stand at their
    // players' places on the map; player 2 is moved (MOVETRANS) and its cursor
    // follows in the next update.
    {
        Engine engine(data);
        engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_online_tests_cards");
        auto* sys = engine.get<GameSystem>();
        sys->direct_start = true;
        sys->players[0].joined = sys->players[1].joined = true;
        engine.flags()[291] = 1;
        engine.counters()[2] = 101;
        engine.request_stage("dng101b1");
        MapCheck at_start, moved;
        std::size_t shifts = 99;
        for (std::uint64_t i = 0; i < 1000; ++i) {
            std::array<PadSample, 4> pads{};
            pads[0].connected = pads[1].connected = true;
            if (engine.frame() == 960) place_member(engine, 1, "V<-250,30,300>/V<0,90,0>");
            const std::uint64_t frame = engine.frame();
            const auto before = player_places(engine);
            host_step(engine, pads, nullptr);
            if (frame == 950) at_start = check_floor_map(engine, "j_map101b1", "j_mapcur", 0b0011, before);
            if (frame == 960) {
                moved = check_floor_map(engine, "j_map101b1", "j_mapcur", 0b0011, before);
                shifts = map_shifts(engine, 0).size();
            }
        }
        std::cout << "  dng101b1 floor map offline (flag 291): " << at_start.opened << " cursors open" << at_start.wrong << "; after a move "
                  << moved.opened << moved.wrong << "; picture offsets " << shifts << '\n';
        check(at_start.wrong.empty() && at_start.opened == 2,
              "floor map: offline, both players' cursors open at their places, the map centred on them:" + at_start.wrong);
        check(moved.wrong.empty() && moved.opened == 2, "floor map: offline, the moved player's cursor follows:" + moved.wrong);
        check(shifts == 0, "floor map: offline, the picture shows the map as the original centres it (no offset)");
    }
    // Slot 0 reads the map recorder (n_recorderdng#0, its own scene,
    // SEAMLESS.md 5.3): it is placed in the recorder's alcove behind
    // g_d1door#0 (a placed member needs no wave to open the door), 6 off the
    // recorder facing it, on its front side first, else on its back side; A
    // then starts the talk (`talk_at`: the frame its own scene runs).
    const auto read_recorder = [](Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads, std::uint64_t& talk_at) {
        auto* models = engine.get<ModelCtrlManager>();
        if ((frame == 900 || (frame == 1100 && !talk_at)))
            if (const auto* recorder = models->find("n_recorderdng", 0); recorder && recorder->node) {
                const auto& m = recorder->node->matrix;
                const float side = frame == 900 ? 6.0f : -6.0f;
                const float x = m(3, 0) + side * m(2, 0), y = m(3, 1) + 2.0f, z = m(3, 2) + side * m(2, 2);
                const float yaw = std::atan2(-side * m(2, 0), -side * m(2, 2)) * 57.2957795f;
                char where[96];
                std::snprintf(where, sizeof where, "V<%.2f,%.2f,%.2f>/V<0,%.2f,0>", x, y, z, yaw);
                place_member(engine, 0, where);
            }
        if (frame >= 960 && !talk_at) {
            if (engine.own_scene_running(0)) talk_at = frame;
            else if ((frame - 960) % 40 < 3) pads[0].buttons = dw4::pad_button::a;
        }
    };
    // b) Online, two members in dng101b1: slot 0 reads the map recorder; its
    // own copies of the map and of both members' cursors (j_map101b1@0,
    // j_mapcur@0 #0 / #1) open and follow both members while slot 1 is moved
    // about. Slot 0 closes the talk (the message's layers WN00 / WN01 come
    // back, funcCloseMessage): only slot 0's picture keeps its map. Then the
    // membership steps (the review of round fix-map): slot 1 leaves (its
    // cursor on slot 0's map closes, SQ_CLOSE; slot 0's stays open alone, the
    // map centred on it), takes the slot again (its closed cursor reopens at
    // its place; with the per-slot cameras of two members slot 0's picture
    // centres its map on slot 0, slot 1's moves nothing of it; slot 0 walks,
    // and its drawn picture, render(), keeps its own cursor in the frame's
    // middle: the second review) and slot 0 leaves (its own map and cursors
    // are removed with it). A second engine (slot 1's machine, which renders
    // nothing) agrees step by step.
    {
        struct Run {
            bool record{};
            std::uint64_t talk_at{}, talk_end{}, left{}, rejoined{}, reader_left{};
            PlayerPlaces before;
            MapCheck reading, moved, alone, rejoin;
            std::string close_seq, shift_here, walk_shift, walk_picture;
            std::size_t shifts_there = 99;
            bool kept_here{}, left_out_there{}, reader_gone{};
            float walked{};
        };
        const auto act = [&read_recorder](Run& run, Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads) {
            read_recorder(engine, frame, pads, run.talk_at);
            if (frame == 900) place_member(engine, 1, "V<-296,30,268>/V<0,0,0>");
            // 200 frames into the talk, then slot 1 moved at 300; from 320 A
            // until the talk has ended.
            const std::uint64_t at = run.talk_at;
            if (at && frame == at + 300) place_member(engine, 1, "V<-250,30,300>/V<0,90,0>");
            if (at && frame >= at + 320 && !run.talk_end) {
                if (!engine.own_scene_running(0)) run.talk_end = frame;
                else if ((frame - at - 320) % 40 < 3) pads[0].buttons = dw4::pad_button::a;
            }
            // The membership steps, on both engines alike: slot 1 leaves 100
            // after the talk, takes the slot again 300 later, slot 0 leaves 200
            // after that.
            if (run.talk_end && frame >= run.talk_end + 100 && !run.left && engine.membership_safe()) {
                engine.online_remove_player(1);
                run.left = frame;
            }
            if (run.left && frame >= run.left + 300 && !run.rejoined && engine.joinable()) {
                engine.online_join_player(1, carry_of("p_agumon", 1, ""), 0);
                run.rejoined = frame;
            }
            // Slot 0 walks from 30 to 49 after the rejoin, with the per-slot
            // cameras of two members (the second review: the picture's map
            // and cursors stand on the places the step began with, while the
            // player's node already holds its end).
            if (run.rejoined && frame >= run.rejoined + 30 && frame < run.rejoined + 50) pads[0].left.y = -1.0f;
            if (run.rejoined && frame >= run.rejoined + 200 && !run.reader_left && engine.membership_safe()) {
                engine.online_remove_player(0);
                run.reader_left = frame;
            }
            if (!run.record) return;
            if (at && (frame == at + 201 || frame == at + 301))
                (frame == at + 201 ? run.reading : run.moved) = check_floor_map(engine, "j_map101b1@0", "j_mapcur@0", 0b0011, run.before);
            if (run.talk_end && frame == run.talk_end + 30) {
                // (Presentation: slot 0's picture keeps its own cursor, slot 1's leaves it out.)
                const auto* own = engine.get<ModelCtrlManager>()->find("j_mapcur@0", 0);
                run.kept_here = own && own->node && !picture_leaves_out(engine, own->node);
                engine.set_view_slot(1);
                run.left_out_there = own && own->node && picture_leaves_out(engine, own->node);
                engine.set_view_slot(0);
            }
            if (run.rejoined && frame == run.rejoined + 40) {
                // (In the step just done slot 0 walked: its own cursor in the middle of its picture.)
                if (const auto* own = engine.get<ModelCtrlManager>()->player(0); own && own->node && run.before[0])
                    run.walked = std::hypot(own->node->matrix(3, 0) - run.before[0]->x, own->node->matrix(3, 2) - run.before[0]->z);
                run.walk_shift = check_map_shift(engine, 0, "j_map101b1@0", "j_mapcur@0", run.before);
                run.walk_picture = check_map_picture(engine, 0, "j_map101b1@0", "j_mapcur@0", run.before);
            }
            if (run.left && frame == run.left + 1) run.close_seq = seq_of(engine, "j_mapcur@0", 1);
            if (run.left && frame == run.left + 60) run.alone = check_floor_map(engine, "j_map101b1@0", "j_mapcur@0", 0b0001, run.before);
            if (run.rejoined && frame == run.rejoined + 11) {
                run.rejoin = check_floor_map(engine, "j_map101b1@0", "j_mapcur@0", 0b0011, run.before);
                run.shift_here = check_map_shift(engine, 0, "j_map101b1@0", "j_mapcur@0", run.before);
                run.shifts_there = map_shifts(engine, 1).size();
            }
            if (run.reader_left && frame == run.reader_left + 1) run.reader_gone = !own_floor_map_live(engine, 0);
            run.before = player_places(engine);
        };
        constexpr std::uint64_t kSteps = 2400;
        Run a_run;
        a_run.record = true;
        const auto a = run_members(data, "dng101b1", 2, kSteps, nullptr,
                                   [&](Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads) { act(a_run, engine, frame, pads); });
        std::cout << "  dng101b1 floor map online (slot 0 reads the recorder from frame " << a_run.talk_at << " to " << a_run.talk_end
                  << "): " << a_run.reading.opened << " cursors open" << a_run.reading.wrong << "; slot 1 moved: " << a_run.moved.opened
                  << a_run.moved.wrong << "; slot 0's picture keeps its cursor " << a_run.kept_here << ", slot 1's leaves it out "
                  << a_run.left_out_there << '\n';
        std::cout << "  slot 1 left at " << a_run.left << ": its cursor " << a_run.close_seq << ", " << a_run.alone.opened << " open"
                  << a_run.alone.wrong << "; took the slot again at " << a_run.rejoined << ": " << a_run.rejoin.opened << " open"
                  << a_run.rejoin.wrong << ", slot 0's picture centred on it" << a_run.shift_here << " (slot 1's: " << a_run.shifts_there
                  << " offsets); slot 0 left at " << a_run.reader_left << ": its own map " << (a_run.reader_gone ? "removed" : "still live") << '\n';
        check(a_run.talk_at != 0 && a_run.talk_end != 0, "floor map: online, slot 0 reads the map recorder and closes the talk");
        check(a_run.reading.wrong.empty() && a_run.reading.opened == 2,
              "floor map: online, slot 0's own map shows both members' cursors at their places:" + a_run.reading.wrong);
        check(a_run.moved.wrong.empty() && a_run.moved.opened == 2,
              "floor map: online, slot 1's cursor follows it on slot 0's map:" + a_run.moved.wrong);
        std::cout << "  slot 0 walked " << a_run.walked << " in the step at " << (a_run.rejoined ? a_run.rejoined + 39 : 0)
                  << ": its own cursor in the middle of its picture (offsets" << (a_run.walk_shift.empty() ? " yes" : a_run.walk_shift) << ", drawn"
                  << (a_run.walk_picture.empty() ? " yes" : a_run.walk_picture) << ")\n";
        check(a_run.kept_here && a_run.left_out_there, "floor map: online, slot 0's own cursor shows in slot 0's picture only");
        check(a_run.walked > 0.1f && a_run.walk_shift.empty(),
              "floor map: online, while slot 0 walks its own cursor stays in the middle of its picture, the map at its place when the step "
              "began:" + a_run.walk_shift);
        check(a_run.walked > 0.1f && a_run.walk_picture.empty(),
              "floor map: online, slot 0's drawn picture (render) shows its own cursor in the frame's middle:" + a_run.walk_picture);
        check(a_run.left && a_run.close_seq == "SQ_CLOSE", "floor map: online, the leaver's cursor on slot 0's map closes (" + a_run.close_seq + ")");
        check(a_run.alone.wrong.empty() && a_run.alone.opened == 1,
              "floor map: online, slot 0's cursor stays open alone, its map centred on it:" + a_run.alone.wrong);
        check(a_run.rejoined && a_run.rejoin.wrong.empty() && a_run.rejoin.opened == 2,
              "floor map: online, a member who takes the slot again finds his cursor open at his place:" + a_run.rejoin.wrong);
        check(a_run.rejoined && a_run.shift_here.empty(),
              "floor map: online, slot 0's picture centres its own map and both cursors on slot 0:" + a_run.shift_here);
        check(a_run.shifts_there == 0, "floor map: online, slot 1's picture moves nothing of slot 0's own map");
        check(a_run.reader_left && a_run.reader_gone, "floor map: online, the reader's own map and its cursors go when he leaves");
        Run b_run;
        const auto b = run_members(data, "dng101b1", 2, kSteps, nullptr, [&](Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads) {
            if (!frame) engine.set_view_slot(1); // (presentation: slot 1's machine)
            act(b_run, engine, frame, pads);
        });
        check(b_run.talk_at == a_run.talk_at && b_run.talk_end == a_run.talk_end && b_run.left == a_run.left &&
                  b_run.rejoined == a_run.rejoined && b_run.reader_left == a_run.reader_left && a == b,
              "floor map: online, a second engine (slot 1's machine) agrees");
    }
    // c) Online, one member in dng101b1 whose map was read before (flag 291
    // with COUNTER 2 = 101: start.lua's map, the instance's, which every
    // machine shows); he reads the map recorder too (his own copy
    // j_map101b1@0). A second member joins mid-floor (the review's finding 1:
    // no script gives him a cursor): he gets one on both maps (j_mapcur#1,
    // j_mapcur@0#1), open at his place; each machine's picture centres the
    // instance's map on its own member. He leaves: his cursors close, the
    // first member's stay open alone.
    {
        std::uint64_t talk_at = 0, joined = 0, left = 0;
        PlayerPlaces before;
        MapCheck alone, alone_own, both, both_own, after, after_own;
        std::string close_seq, close_seq_own, shift0, shift0_own, shift1, picture1;
        std::size_t shifts1 = 99;
        bool shown_there = false;
        run_members(
            data, "dng101b1", 1, 1800,
            [](Engine& engine) {
                engine.flags()[291] = 1;
                engine.counters()[2] = 101;
            },
            [&](Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads) {
                auto* models = engine.get<ModelCtrlManager>();
                read_recorder(engine, frame, pads, talk_at);
                if (talk_at && frame == talk_at + 201) {
                    alone = check_floor_map(engine, "j_map101b1", "j_mapcur", 0b0001, before);
                    alone_own = check_floor_map(engine, "j_map101b1@0", "j_mapcur@0", 0b0001, before);
                }
                if (talk_at && frame >= talk_at + 250 && !joined && engine.joinable()) {
                    engine.online_join_player(1, carry_of("p_agumon", 1, ""), 0);
                    joined = frame;
                }
                if (joined && !left) pads[1].connected = true;
                if (joined && frame == joined + 11) {
                    both = check_floor_map(engine, "j_map101b1", "j_mapcur", 0b0011, before);
                    both_own = check_floor_map(engine, "j_map101b1@0", "j_mapcur@0", 0b0011, before);
                    const auto* cursor = models->find("j_mapcur", 1);
                    engine.set_view_slot(1);
                    shown_there = cursor && cursor->node && !picture_leaves_out(engine, cursor->node);
                    engine.set_view_slot(0);
                    // (Each machine's picture centres the maps it draws on its own member.)
                    shift0 = check_map_shift(engine, 0, "j_map101b1", "j_mapcur", before);
                    shift0_own = check_map_shift(engine, 0, "j_map101b1@0", "j_mapcur@0", before);
                    shift1 = check_map_shift(engine, 1, "j_map101b1", "j_mapcur", before);
                    picture1 = check_map_picture(engine, 1, "j_map101b1", "j_mapcur", before); // (the drawn picture of slot 1's machine)
                    shifts1 = map_shifts(engine, 1).size(); // (the instance's map and its two cursors: slot 0's copy is not slot 1's)
                }
                if (joined && frame >= joined + 200 && !left && engine.membership_safe()) {
                    engine.online_remove_player(1);
                    left = frame;
                }
                if (left && frame == left + 1) {
                    close_seq = seq_of(engine, "j_mapcur", 1);
                    close_seq_own = seq_of(engine, "j_mapcur@0", 1);
                }
                if (left && frame == left + 60) {
                    after = check_floor_map(engine, "j_map101b1", "j_mapcur", 0b0001, before);
                    after_own = check_floor_map(engine, "j_map101b1@0", "j_mapcur@0", 0b0001, before);
                }
                before = player_places(engine);
            });
        std::cout << "  dng101b1 floor map online, the instance's (flag 291) and slot 0's own (read from " << talk_at << "): " << alone.opened
                  << " / " << alone_own.opened << " open" << alone.wrong << alone_own.wrong << "; slot 1 joined at " << joined << ": "
                  << both.opened << " / " << both_own.opened << " open" << both.wrong << both_own.wrong << ", on its machine " << shown_there
                  << ", each picture centred on its member" << shift0 << shift0_own << shift1 << " (slot 1's: " << shifts1 << " offsets, drawn"
                  << (picture1.empty() ? " centred" : picture1) << "); left at "
                  << left << ": its cursors " << close_seq << " / " << close_seq_own << ", " << after.opened << " / " << after_own.opened << " open"
                  << after.wrong << after_own.wrong << '\n';
        check(talk_at != 0, "floor map: online, slot 0 reads the map recorder on a floor whose map was read before");
        check(alone.wrong.empty() && alone.opened == 1 && alone_own.wrong.empty() && alone_own.opened == 1,
              "floor map: online, the instance's map and slot 0's own show its cursor:" + alone.wrong + alone_own.wrong);
        check(joined && both.wrong.empty() && both.opened == 2,
              "floor map: online, a member who joins mid-floor gets his cursor on the instance's map:" + both.wrong);
        check(joined && both_own.wrong.empty() && both_own.opened == 2,
              "floor map: online, a member who joins mid-floor gets his cursor on slot 0's own map:" + both_own.wrong);
        check(shown_there, "floor map: online, the joiner's cursor on the instance's map shows on the joiner's machine");
        check(joined && shift0.empty() && shift0_own.empty() && shift1.empty() && shifts1 == 3,
              "floor map: online, each member's picture centres the maps it draws on that member:" + shift0 + shift0_own + shift1);
        check(joined && picture1.empty(), "floor map: online, the joiner's drawn picture (render) centres the instance's map on him:" + picture1);
        check(left && close_seq == "SQ_CLOSE" && close_seq_own == "SQ_CLOSE",
              "floor map: online, the leaver's cursors close (" + close_seq + " / " + close_seq_own + ")");
        check(after.wrong.empty() && after.opened == 1 && after_own.wrong.empty() && after_own.opened == 1,
              "floor map: online, the staying member's cursors stay open alone:" + after.wrong + after_own.wrong);
    }
}

// Gifts look at the partner's room when they are given (the review: two
// members' own windows gave a device each to a partner with 35 at once, who
// had 37 then, one more than a folder and a save hold). Three members in
// stag0101 with 35 devices each; slot 0 and slot 2 give one to slot 1.
void own_gifts(const std::filesystem::path& data) {
    std::array<std::size_t, 3> counts{};
    // The status window: START, Folder, the device folder, the fourth device,
    // Give, the partner (slot 2: the second line, slot 1), then B to close.
    const auto give = [](std::uint64_t t, bool second_partner) -> std::uint32_t {
        namespace b = dw4::pad_button;
        static constexpr std::pair<std::uint64_t, std::uint32_t> steps[] = {
            {0, b::start}, {100, b::down}, {200, b::a}, {300, b::a},  {400, b::down}, {460, b::down}, {520, b::down}, {600, b::a},
            {700, b::down}, {760, b::down}, {860, b::a}, {1060, b::b}, {1120, b::b}, {1180, b::b}, {1240, b::b},  {1300, b::b}, {1360, b::b}};
        for (const auto& [at, button] : steps)
            if (t >= at && t < at + 3) return button;
        if (t >= 900 && t < 903) return second_partner ? b::down : 0;
        if (t >= 960 && t < 963) return b::a;
        return 0;
    };
    run_members(
        data, "stag0101", 3, 2700, nullptr, [&](Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads) {
            auto* sys = engine.get<GameSystem>();
            if (frame == 600)
                for (int s = 0; s < 3; ++s) {
                    auto& devices = sys->players[std::size_t(s)].devices;
                    while (devices.size() < 35) devices.push_back(ItemDevice{0, 50, false, 1, 0});
                }
            if (frame >= 1000) {
                pads[0].buttons = give(frame - 1000, false);
                pads[2].buttons = give(frame - 1000, true);
            }
            if (frame == 2600)
                for (int s = 0; s < 3; ++s) counts[std::size_t(s)] = sys->players[std::size_t(s)].devices.size();
        });
    std::cout << "  stag0101 two gifts to a partner with 35 devices: " << counts[0] << " / " << counts[1] << " / " << counts[2] << '\n';
    check(counts[1] == 36 && counts[0] + counts[1] + counts[2] == 105 && counts[0] + counts[2] == 69,
          "own gifts: the partner's folder takes one, the other gift finds it full (36, nothing lost)");
}

// Round I1a (19.6.5, 19.6.10) with the game data: HOME for slot 1 of a
// stage group of two in stag0101 at frame 1300, on the stayer's copy, the
// leaver's copy and an observer that replays with the recorded fork side:
// the stayer and the observer stay equal, the leaver takes the home
// departure to stagML11 point 3; a solo engine's local way home goes the
// same way.
struct HomeRun {
    std::map<std::uint64_t, std::uint64_t> fingerprints;
    std::optional<SplitResult> split;
    std::string pending;
    int point = -1;
    std::uint8_t present_after{};
    bool departed = false;
};

HomeRun run_home(const std::filesystem::path& data, int identity, std::uint8_t present, std::uint8_t mask, const std::vector<ForkSide>& sides,
                 bool local = false) {
    HomeRun r;
    Engine engine(data);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_online_tests_cards");
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    const char* species[2] = {"p_agumon", "p_dorumon"};
    for (int s = 0; s < 2; ++s)
        if (present & (1u << s)) {
            sys->players[std::size_t(s)].joined = true;
            sys->players[std::size_t(s)].digimon = species[s];
        }
    OnlineRules rules;
    rules.enabled = true;
    rules.present = present;
    engine.set_online(rules);
    engine.set_split_identity(identity);
    engine.set_view_slot(std::max(identity, 0));
    if (!sides.empty()) engine.set_fork_sides(sides);
    engine.request_stage("stag0101");
    bool homed = false;
    for (int i = 0; i < 3200; ++i) {
        if (!homed && engine.frame() >= 1300 && engine.membership_safe()) {
            homed = true;
            r.departed = local ? engine.online_depart_home() : engine.online_home(mask);
            r.split = engine.take_split();
        }
        host_step(engine, pads_at(engine.frame()), nullptr);
        if (homed && !r.split)
            if (auto split = engine.take_split()) r.split = split;
        r.fingerprints[engine.frame()] = engine.net_fingerprint();
        if (homed && engine.pending_stage() && r.pending.empty()) {
            r.pending = std::string(*engine.pending_stage());
            r.point = engine.get<PlayerPointManager>()->point_no();
            break;
        }
    }
    r.present_after = engine.online().present;
    engine.set_online(OnlineRules{});
    return r;
}

void home_with_data(const std::filesystem::path& data) {
    const auto stayer = run_home(data, 0, 0b0011, 0b0010, {});
    check(!stayer.departed && stayer.split && stayer.split->child == 0b0010 && !stayer.split->local_leaves && stayer.present_after == 0b0001 &&
              stayer.pending.empty(),
          "HOME(slot 1): the stayer's copy keeps slot 0 and plays on");
    const auto leaver = run_home(data, 1, 0b0011, 0b0010, {});
    check(leaver.departed && leaver.split && leaver.split->local_leaves && leaver.pending == "stagml11" && leaver.point == 3,
          "HOME(slot 1): the leaver's copy takes the home departure to stagML11 point 3 (" + leaver.pending + " " + std::to_string(leaver.point) + ")");
    // An observer (no own slot) finds the recorded side again (ForkKind::home: the give-up's frame).
    const auto observer = run_home(data, -1, 0b0011, 0b0010, {ForkSide{stayer.split->frame + 1, 0b0010, false}});
    std::size_t compared = 0, differ = 0;
    for (const auto& [frame, fp] : stayer.fingerprints)
        if (const auto it = observer.fingerprints.find(frame); it != observer.fingerprints.end()) {
            ++compared;
            if (it->second != fp) ++differ;
        }
    check(compared > 1500 && differ == 0, "the observer replays the stayer's side (" + std::to_string(compared) + " frames, " +
                                              std::to_string(differ) + " differ)");
    const auto all = run_home(data, 0, 0b0011, 0b0011, {});
    check(all.departed && !all.split && all.pending == "stagml11" && all.point == 3, "HOME for every present slot: the group move, no fork");
    const auto solo = run_home(data, 0, 0b0001, 0, {}, true);
    check(solo.departed && solo.pending == "stagml11" && solo.point == 3, "the local way home of a solo engine (19.6.10)");
    std::cout << "  home: stayer and observer equal over " << compared << " frames; the leaver departs to " << leaver.pending << " point "
              << leaver.point << '\n';
}

void data_scenarios(const std::filesystem::path& data) {
    home_with_data(data);
    // 0. The floor map and its cursors (fix-dungeon-minimap), offline and in a
    // member's own map recorder scene.
    floor_map(data);
    // 1. dng101b1: Agumon alone, a Dorumon joins mid-stage (another species:
    // its package loads now), a Veemon joins as the third, the Dorumon leaves
    // through a fork (this copy stays), the Veemon leaves.
    Scenario s1;
    s1.name = "dng101b1 joins and fork";
    s1.stage = "dng101b1";
    s1.players = 1;
    s1.steps = 5200;
    s1.identity = 0;
    Planned j1;
    j1.kind = Planned::join;
    j1.earliest = 1400;
    j1.slot = 1;
    j1.carry = carry_of("p_dorumon", 3, "w_common01");
    j1.point = 0;
    Planned j2 = j1;
    j2.earliest = 2400;
    j2.slot = 2;
    j2.carry = carry_of("p_vmon", 4, "");
    Planned f1;
    f1.kind = Planned::split;
    f1.earliest = 3300;
    f1.mask = 0b0010;
    f1.fork = ForkKind::exit;
    Planned r1;
    r1.kind = Planned::remove;
    r1.earliest = 4200;
    r1.slot = 2;
    Planned r0;
    r0.kind = Planned::remove;
    r0.earliest = 3700;
    r0.slot = 1; // gone on the other side: every copy ignores it
    s1.plan = {j1, j2, f1, r0, r1};
    s1.join_at = 3900;
    const auto a = run_scenario(data, s1, nullptr);
    std::cout << "  " << s1.name << ": " << a.fingerprints.size() << " steps in " << a.seconds << " s, events at";
    for (const auto& e : a.applied) std::cout << ' ' << e.frame;
    std::cout << ", final present " << int(a.final_present) << ", generated " << a.generated_players << ", carry of slot 0 "
              << a.carry_bytes << " B\n";
    check(a.splits.size() == 1 && a.splits[0].leavers == 0b0010 && !a.splits[0].local_leaves, "the fork: slot 1 left, this copy stayed");
    check(a.final_present == 0b0001 && a.generated_players == 1, "one member left at the end");
    const auto b = run_scenario(data, s1, &a.applied);
    const auto n = compare(a, b, s1.name + " (second engine)");
    check(n == a.fingerprints.size(), "the second engine compared every step");
    std::cout << "  second engine: " << n << " steps equal\n";
    check(!a.join_bytes.empty(), "the instance had a snapshot at the join frame");
    const auto c = run_joiner(data, s1, a);
    const auto m = compare(a, c, s1.name + " (joiner)");
    std::cout << "  joiner from " << a.join_bytes.size() << " snapshot bytes + " << a.join_log.size() << " steps: " << m << " steps equal after\n";
    check(m > 1200, "the joiner compared the rest of the run");

    // 2. The other side of the same fork: the copy of the leaver (identity 1).
    Scenario s2 = s1;
    s2.name = "dng101b1 fork, leaver's copy";
    s2.identity = 1;
    s2.plan = {j1, j2, f1};
    s2.steps = 3800;
    s2.join_at = 0;
    const auto a2 = run_scenario(data, s2, nullptr);
    check(a2.splits.size() == 1 && a2.splits[0].local_leaves && a2.final_present == 0b0010, "the leaver's copy keeps slot 1 only");
    const auto b2 = run_scenario(data, s2, &a2.applied);
    check(compare(a2, b2, s2.name) == a2.fingerprints.size(), "the leaver's copies agree");

    // 3. stag0102 (a field with four players at the end: the q_ packages).
    Scenario s3;
    s3.name = "stag0102 three joins";
    s3.stage = "stag0102";
    s3.players = 1;
    s3.steps = 4200;
    Planned k1 = j1;
    k1.earliest = 1500;
    k1.carry = carry_of("p_vmon", 6, "");
    Planned k2 = j1;
    k2.earliest = 2000;
    k2.slot = 2;
    k2.carry = carry_of("p_hekabut", 6, "");
    Planned k3 = j1;
    k3.earliest = 2500;
    k3.slot = 3;
    k3.carry = carry_of("p_dorumon", 6, "");
    // An in-stage fork (a story trigger's participants keep the instance).
    Planned f3;
    f3.kind = Planned::split;
    f3.earliest = 3200;
    f3.mask = 0b0011;
    f3.fork = ForkKind::in_stage;
    s3.plan = {k1, k2, k3, f3};
    s3.join_at = 2200;
    // 7.4: B+X+START held on slot 1 for four seconds reboots nobody online.
    s3.reset_combo_at = 2700;
    const auto a3 = run_scenario(data, s3, nullptr);
    std::cout << "  " << s3.name << ": events at";
    for (const auto& e : a3.applied) std::cout << ' ' << e.frame;
    std::cout << ", generated " << a3.generated_players << '\n';
    check(a3.splits.size() == 1 && a3.splits[0].in_stage && a3.splits[0].kept == 0b0011 && a3.splits[0].local_leaves,
          "the in-stage fork: the participants keep the instance");
    check(a3.final_present == 0b0011 && a3.generated_players == 2, "two players in stag0102 after the fork");
    check(a3.max_generated == 4, "four players of four species in stag0102");
    check(a3.final_stage == "stag0102" && !a3.rebooted, "no console reset online");
    const auto b3 = run_scenario(data, s3, &a3.applied);
    check(compare(a3, b3, s3.name) == a3.fingerprints.size(), "stag0102: the second engine agrees");
    const auto c3 = run_joiner(data, s3, a3);
    check(compare(a3, c3, s3.name + " (joiner)") > 1500, "stag0102: the joiner agrees");

    // 4. Arriving together: two members leave dng101b1 for dng101b2, the
    // second as a co-arrival spawned in the base's load step (before any
    // stage script); a joiner restores the new visit's bytes. Then the group
    // dissolves into the lobby (this machine: slot 1).
    Scenario s4;
    s4.name = "dng101b1 co-arrival and dissolve";
    s4.stage = "dng101b1";
    s4.players = 1;
    s4.steps = 4600;
    s4.identity = 0;
    Planned arrive;
    arrive.kind = Planned::barrier;
    arrive.earliest = 900;
    arrive.stage = "dng101b2";
    arrive.result.decision = Decision::new_instance;
    arrive.result.slot_map = {0, -1, -1, -1};
    arrive.result.co_arrivals.push_back({1, carry_of("p_hekabut", 1, "")});
    arrive.result.own_slot = 0;
    arrive.result.rules.enabled = true;
    Planned leave;
    leave.kind = Planned::barrier;
    leave.earliest = 3400;
    leave.stage = "stagml11";
    leave.result.decision = Decision::dissolve;
    leave.result.own_slot = 1;
    leave.result.rules.enabled = true;
    s4.plan = {arrive, leave};
    s4.join_at = 2600;
    const auto a4 = run_scenario(data, s4, nullptr);
    std::cout << "  " << s4.name << ": events at";
    for (const auto& e : a4.applied) std::cout << ' ' << e.frame;
    std::cout << ", final stage " << a4.final_stage << ", present " << int(a4.final_present) << ", generated " << a4.generated_players << std::endl;
    check(a4.max_generated == 2, "the co-arrival is generated in dng101b2 with the base member");
    check(a4.final_stage == "stagml11" && a4.final_present == 1 && a4.generated_players == 1, "dissolved into a solo lobby");
    const auto b4 = run_scenario(data, s4, &a4.applied);
    check(compare(a4, b4, s4.name) == a4.fingerprints.size(), "co-arrival: the second engine agrees");
    const auto c4 = run_joiner(data, s4, a4);
    check(compare(a4, c4, s4.name + " (joiner)") > 1500, "co-arrival: a joiner of the new visit agrees");

    // 5. Give up: slot 1 is defeated and gives up; in the copy of slot 0
    // the stage goes on, in slot 1's the stage's game over runs.
    for (const int identity : {0, 1}) {
        Scenario s5;
        s5.name = "dng101b1 give up, copy " + std::to_string(identity);
        s5.stage = "dng101b1";
        s5.players = 2;
        s5.species = {"p_agumon", "p_dorumon"};
        s5.steps = 3600;
        s5.identity = identity;
        Planned kill;
        kill.kind = Planned::kill;
        kill.earliest = 1200;
        kill.slot = 1;
        Planned up;
        up.kind = Planned::give_up;
        up.earliest = 1500;
        up.slot = 1;
        s5.plan = {kill, up};
        const auto a5 = run_scenario(data, s5, nullptr);
        std::cout << "  " << s5.name << ": events at";
        for (const auto& e : a5.applied) std::cout << ' ' << e.frame;
        std::cout << ", final stage " << a5.final_stage << ", present " << int(a5.final_present) << std::endl;
        check(a5.splits.size() == 1 && a5.splits[0].leavers == 0b0010, "give up forks the defeated member off");
        if (identity == 0) check(a5.final_stage == "dng101b1" && a5.final_present == 1, "the living member plays on");
        else check(a5.final_present == 0b0010 && a5.final_stage == "stagml11", "the member who gave up gets the game over");
        const auto b5 = run_scenario(data, s5, &a5.applied);
        check(compare(a5, b5, s5.name) == a5.fingerprints.size(), "give up: the second engine agrees");
    }

    // 6. Own windows (SEAMLESS.md 5.3, round 63): two members in dng101b1;
    // slot 0 opens its status window with START and walks its pages while
    // slot 1 plays on, slot 1 opens its own while slot 0's is open, a third
    // member joins while both are open; nothing pauses (slot 1's player moves
    // and the enemies run while slot 0 is in its menu), both close again and
    // their players take their pads again. A second engine and a joiner
    // restored while the windows are open stay equal.
    {
        constexpr std::uint64_t open0 = 1500, open1 = 1700;
        Scenario s6;
        s6.name = "dng101b1 own menus";
        s6.stage = "dng101b1";
        s6.players = 2;
        s6.species = {"p_agumon", "p_dorumon"};
        s6.steps = 3000;
        s6.identity = 0;
        s6.join_at = open1 + 80;
        Planned j;
        j.kind = Planned::join;
        j.earliest = open1 + 40;
        j.slot = 2;
        j.carry = carry_of("p_vmon", 4, "");
        j.point = 0;
        s6.plan = {j};
        // A member's menu: still, then a press every 120 frames. Slot 0:
        // START, A (Equipment), B, DOWN, A (Folder), B, B (close), B; slot 1
        // another sequence (fix-own-window-sound's review: its window's sounds
        // must not pass for slot 0's): START, DOWN, UP, DOWN, A (Folder), B, B
        // (close), B. Slot 1's presses fall 80 frames after and 40 before slot 0's.
        namespace pb = dw4::pad_button;
        static constexpr std::array<std::uint32_t, 8> presses0 = {pb::start, pb::a, pb::b, pb::down, pb::a, pb::b, pb::b, pb::b};
        static constexpr std::array<std::uint32_t, 8> presses1 = {pb::start, pb::down, pb::up, pb::down, pb::a, pb::b, pb::b, pb::b};
        auto menu_pad = [](std::uint64_t frame, std::uint64_t open, const std::array<std::uint32_t, 8>& presses, PadSample& pad) {
            if (frame + 30 < open || frame > open + 900) return;
            pad = PadSample{};
            pad.connected = true;
            if (frame < open) return;
            const std::uint64_t t = frame - open;
            if (t % 120 < 3 && t / 120 < presses.size()) pad.buttons = presses[t / 120];
        };
        s6.shape = [&](std::uint64_t frame, std::array<PadSample, 4>& pads) {
            menu_pad(frame, open0, presses0, pads[0]);
            menu_pad(frame, open1, presses1, pads[1]);
        };
        // Each machine's sound: the recorded run is slot 0's, the second
        // engine slot 1's (run_scenario's view slot).
        std::array<Listening, 2> ears;
        s6.listen = [&](Engine& engine) { ears[std::size_t(engine.view_slot() & 1)].step(engine); };
        struct Seen {
            bool own0{}, both{}, joined_in_menus{}, closed{}, control_back{}, one_moved{}, enemies_ran{}, copies{};
            dw4::engine::Vec3f one_at{};
            std::uint64_t enemies_at{};
        } seen;
        // Every sound the game starts (fix-own-window-sound), with its first
        // frame, the member it belongs to (the owners the output's filter
        // reads, SoundManager::held_sounds) and whether an instance cursor (an
        // original's, not a member's copy "name@slot") ran then.
        struct Started {
            std::uint64_t frame{};
            std::string name;
            int owner = -1;
            bool instance_cursor{};
        };
        std::vector<Started> started;
        std::set<std::uint64_t> started_serials;
        auto enemies = [](Engine& engine) {
            std::uint64_t h = 0;
            if (const auto* models = engine.get<ModelCtrlManager>())
                for (const auto& ram : models->rams())
                    if (ram->category == "ENEMY" && ram->generated && ram->node)
                        h = h * 1000003u + std::uint64_t(std::int64_t(ram->node->matrix(3, 0) * 16) ^ std::int64_t(ram->node->matrix(3, 2) * 16));
            return h;
        };
        s6.observe = [&](Engine& engine, std::uint64_t frame) {
            if (const auto* sound = engine.get<SoundManager>()) {
                bool instance_cursor = false;
                if (const auto* selects = engine.get<SelectCtrlManager>())
                    for (const auto& open : selects->open_selects()) instance_cursor = instance_cursor || Engine::own_copy_slot(open.name) < 0;
                for (const auto& held : sound->held_sounds())
                    if (started_serials.insert(held.serial).second) started.push_back({frame, held.name, held.owner, instance_cursor});
            }
            auto* models = engine.get<ModelCtrlManager>();
            const auto* one = models ? models->player(1) : nullptr;
            if (frame == open0 + 60) {
                // (Its player stands without its input but keeps its control: it can be hit.)
                const auto* zero = models ? models->player(0) : nullptr;
                seen.own0 = engine.own_window_open(0) && !engine.own_window_open(1) && engine.busy_slots() == 0b0001 &&
                            engine.own_input_held(0) && !engine.own_input_held(1) && zero && zero->control_enabled;
                if (one && one->node) seen.one_at = {one->node->matrix(3, 0), 0, one->node->matrix(3, 2)};
                seen.enemies_at = enemies(engine);
                seen.enemies_ran = models && std::none_of(models->rams().begin(), models->rams().end(), [](const auto& ram) { return ram->frozen; });
                seen.copies = models && models->find("i_stmenu01@0", 0) && models->find("i_stbase@0", 0) && !models->find("i_stmenu01@1", 0);
            }
            if (frame == open0 + 180 && one && one->node) {
                const float dx = one->node->matrix(3, 0) - seen.one_at.x, dz = one->node->matrix(3, 2) - seen.one_at.z;
                seen.one_moved = dx * dx + dz * dz > 1.0f;
            }
            if (frame == open1 + 60) {
                seen.both = engine.own_window_open(0) && engine.own_window_open(1) && models && models->find("i_stmenu01@1", 0);
                seen.enemies_ran = seen.enemies_ran && models &&
                                   std::none_of(models->rams().begin(), models->rams().end(), [](const auto& ram) { return ram->frozen; });
            }
            if (frame == open1 + 120) seen.joined_in_menus = (engine.online().present & 0b0100) && engine.own_window_open(0) && engine.own_window_open(1);
            if (frame == open1 + 1100) {
                seen.closed = !engine.own_window_open(0) && !engine.own_window_open(1) && engine.busy_slots() == 0;
                const auto* zero = models ? models->player(0) : nullptr;
                seen.control_back = zero && zero->control_enabled && one && one->control_enabled && !engine.own_input_held(0) &&
                                    !engine.own_input_held(1);
            }
        };
        const auto a6 = run_scenario(data, s6, nullptr);
        std::cout << "  " << s6.name << ": events at";
        for (const auto& e : a6.applied) std::cout << ' ' << e.frame;
        std::cout << "; own window " << seen.own0 << ", copies " << seen.copies << ", slot 1 moved " << seen.one_moved << ", nothing frozen "
                  << seen.enemies_ran << ", both " << seen.both << ", joined " << seen.joined_in_menus << ", closed " << seen.closed
                  << ", control " << seen.control_back << '\n';
        check(seen.own0 && seen.copies, "own menus: slot 0's window is its own, with its own copies, its player on control without input");
        check(seen.one_moved && seen.enemies_ran, "own menus: slot 0's window pauses nothing");
        check(seen.both, "own menus: two windows at once");
        check(seen.joined_in_menus && !a6.applied.empty() && a6.applied[0].frame < open1 + 120, "own menus: a member joins while both are open");
        check(seen.closed && seen.control_back, "own menus: both close, both players take their pads again");
        // The windows' sound effects (fix-own-window-sound, 2026-12-02, and
        // its review): the cues of the window models' SE sets (beSeInfo: the
        // frames' and the menu's WINDOW_OPEN / WINDOW_CLOSE, the cursor's
        // CURSOR_MOVE / CURSOR_DECIDE / CURSOR_CANCEL) start for a member's own
        // copies as for the originals and belong to that member, none of them
        // to the instance. (Before, a copy "name@slot" found no SE set: an own
        // window was silent on every machine, host, guest and alone.) A cursor
        // sound of the instance comes only from an instance cursor (here the
        // joiner's digivolution prompt, the shared overlay i_zzstchgwn).
        // Each own sound answers a press of its own member: it starts within
        // kReact frames after one (the two members' presses lie 40 frames
        // apart at least, so a sound given to the other member fails), and
        // each window moves its cursor as often as its member pressed DOWN or
        // UP (slot 0 once, slot 1 three times).
        constexpr std::uint64_t kReact = 36;
        const std::array<std::uint64_t, 2> opens{open0, open1};
        const std::array<const std::array<std::uint32_t, 8>*, 2> sequences{&presses0, &presses1};
        auto answers = [&](int slot, std::uint64_t frame) {
            const auto open = opens[std::size_t(slot)];
            for (std::uint64_t k = 0; k < 8; ++k)
                if (frame > open + 120 * k && frame <= open + 120 * k + kReact) return true;
            return false;
        };
        std::array<int, 2> moves{};
        for (int s = 0; s < 2; ++s)
            for (const auto b : *sequences[std::size_t(s)]) moves[std::size_t(s)] += (b == pb::down || b == pb::up) ? 1 : 0;
        std::array<std::set<std::string>, 2> own_names;
        std::array<int, 2> own_moves{};
        std::string strays;
        int cursor_instance = 0, window_sounds = 0;
        for (const auto& s : started) {
            if (s.owner >= 0) {
                ++window_sounds;
                if (s.owner < 2 && answers(s.owner, s.frame)) {
                    own_names[std::size_t(s.owner)].insert(s.name);
                    if (s.name == "CURSOR_MOVE") ++own_moves[std::size_t(s.owner)];
                } else {
                    strays += " " + s.name + "@" + std::to_string(s.frame) + "/" + std::to_string(s.owner);
                }
            }
            if (s.owner < 0 && s.frame >= open0 && s.frame < open1 + 1100 && s.name.starts_with("CURSOR_") && !s.instance_cursor) ++cursor_instance;
        }
        std::cout << "  window sounds (name@frame/owner):";
        for (const auto& s : started)
            if (s.frame >= open0 && s.frame < open1 + 1100 && (s.owner >= 0 || s.name.starts_with("CURSOR_") || s.name.starts_with("WINDOW_")))
                std::cout << ' ' << s.name << '@' << s.frame << '/' << s.owner;
        std::cout << "; " << window_sounds << " own sounds, " << cursor_instance << " cursor sounds of the instance without an instance cursor; moves "
                  << own_moves[0] << " / " << own_moves[1] << '\n';
        for (const char* cue : {"WINDOW_OPEN", "CURSOR_DECIDE", "CURSOR_CANCEL", "CURSOR_MOVE", "WINDOW_CLOSE"}) {
            check(own_names[0].contains(cue), std::string("own menus: slot 0's window starts ") + cue + " as slot 0's own");
            check(own_names[1].contains(cue), std::string("own menus: slot 1's window starts ") + cue + " as slot 1's own");
        }
        check(strays.empty(), "own menus: every own sound answers a press of its own member:" + strays);
        check(own_moves == moves, "own menus: each window's cursor sounds follow its own member's presses (" + std::to_string(own_moves[0]) + " / " +
                                      std::to_string(own_moves[1]) + " CURSOR_MOVE, pressed " + std::to_string(moves[0]) + " / " +
                                      std::to_string(moves[1]) + ")");
        check(cursor_instance == 0, "own menus: no own window's cursor sound belongs to the instance (heard on every machine)");
        // The second engine is slot 1's machine (another view slot and
        // listener: presentation only, the simulation stays equal).
        const auto b6 = run_scenario(data, s6, &a6.applied, 1);
        check(compare(a6, b6, s6.name) == a6.fingerprints.size(), "own menus: the second engine (slot 1's machine) agrees");
        // Each machine's output (the real mixer, render -> mix_frame, with the
        // owners the runs gave): slot 0's machine plays slot 0's window and the
        // instance's sounds and leaves out slot 1's window, slot 1's the other
        // way round; the window sounds each machine plays answer its own
        // member's presses, its cursor moves as many as its member made. (A
        // filter removed, or the members' sounds swapped, fails.)
        for (int machine = 0; machine < 2; ++machine) {
            const auto& ear = ears[std::size_t(machine)];
            int own_heard = 0, other_dropped = 0, instance_heard = 0, heard_moves = 0;
            const auto wrong = ear.verdicts(own_heard, other_dropped, instance_heard);
            std::string foreign;
            for (const auto& [serial, s] : ear.sounds) {
                if (!s.heard || s.owner < 0) continue;
                if (!answers(machine, s.frame)) foreign += " " + s.name + "@" + std::to_string(s.frame);
                if (s.name == "CURSOR_MOVE") ++heard_moves;
            }
            const std::string m = "own menus: slot " + std::to_string(machine) + "'s machine";
            std::cout << "  " << m << " (listener " << ear.listener << "): played " << own_heard << " own window sounds (" << heard_moves
                      << " CURSOR_MOVE) and " << instance_heard << " of the instance, left out " << other_dropped << " of the other window\n";
            check(ear.listener == machine, m + " listens as its member");
            check(wrong.empty(), m + ": the output plays the instance's sounds and its own window's, leaves out the other's:" + wrong);
            check(own_heard >= 5 && other_dropped >= 5 && instance_heard > 0, m + ": both windows' sounds reached its output");
            check(foreign.empty(), m + ": every window sound it plays answers its own member's presses:" + foreign);
            check(heard_moves == moves[std::size_t(machine)], m + ": it plays its own window's cursor moves (" + std::to_string(heard_moves) + ", pressed " +
                                                                   std::to_string(moves[std::size_t(machine)]) + ")");
        }
        const auto c6 = run_joiner(data, s6, a6);
        const auto m6 = compare(a6, c6, s6.name + " (joiner)");
        std::cout << "  joiner restored with both windows open: " << m6 << " steps equal after\n";
        check(m6 > 1000, "own menus: the joiner compared the rest of the run");
    }
    // 6b. The pause loadout in an own window (round pause loadout, protocol
    // 52): two members in dng101b1; slot 0 opens its status window and, on
    // Equipment > Weapon Slot, equips a Device Folder weapon X into socket 3
    // (its package loads at once, journaled) and swaps sockets 1 and 3 (X in
    // hand) while slot 1 fights on. A second engine and a joiner restored
    // after the swap stay equal.
    {
        constexpr std::uint64_t open0 = 1500;
        Scenario s6b;
        s6b.name = "dng101b1 own Weapon Slot";
        s6b.stage = "dng101b1";
        s6b.players = 2;
        s6b.species = {"p_agumon", "p_dorumon"};
        s6b.steps = 4000;
        s6b.identity = 0;
        s6b.join_at = open0 + 1320;
        int x = -1;
        std::string x_model;
        s6b.edit = [&](Engine& engine, std::uint64_t frame) {
            if (frame != 600) return;
            auto* sys = engine.get<GameSystem>();
            auto* db = engine.get<DatabaseManager>();
            auto& p = sys->players[0];
            if (x < 0) {
                // A weapon Agumon can use, with a model none of its start weapons has and whose package is not loaded.
                std::vector<std::string> models;
                for (const auto& d : p.devices) models.push_back(db->text("weapon", d.record, "MODEL"));
                for (int r = 1; r < db->rows("weapon") && x < 0; ++r) {
                    const auto soubi = std::uint32_t(db->number("weapon", r, "SOUBI").value_or(0));
                    const int skill = db->number("weapon", r, "SKILL").value_or(0);
                    const int need = db->number("weapon", r, "SKILLPOINT").value_or(0);
                    const std::string model = db->text("weapon", r, "MODEL");
                    const int level = skill >= 0 && skill < int(p.stats.skill.size()) ? p.stats.skill[std::size_t(skill)] : 0;
                    if (!model.empty() && r != 276 && (soubi & (1u << p.stats.species)) && level >= need &&
                        std::find(models.begin(), models.end(), model) == models.end() && !engine.get<WeaponManager>()->labels(model)) {
                        x = r;
                        x_model = model;
                    }
                }
            }
            p.devices.push_back(ItemDevice{0, x, false, 0, 0});
        };
        // Slot 0: START, Equipment, Weapon Slot, socket 3, Equip Weapon Unit., X (line 3); socket 1, Equip, X (socket 3's: the
        // swap); B until the window is closed.
        s6b.shape = [&](std::uint64_t frame, std::array<PadSample, 4>& pads) {
            namespace b = dw4::pad_button;
            static constexpr std::pair<std::uint64_t, std::uint32_t> steps[] = {
                {0, b::start},   {120, b::a},    {220, b::a},     {300, b::down},  {340, b::down}, {400, b::a},
                {480, b::a},     {560, b::down}, {600, b::down},  {640, b::down},  {720, b::a},    {840, b::up},
                {880, b::up},    {940, b::a},    {1020, b::a},    {1100, b::down}, {1140, b::down}, {1180, b::down},
                {1260, b::a},    {1380, b::b},   {1460, b::b},    {1540, b::b},    {1620, b::b},   {1700, b::b},
                {1780, b::b}};
            if (frame + 30 < open0 || frame > open0 + 1900) return;
            pads[0] = PadSample{};
            pads[0].connected = true;
            if (frame < open0) return;
            for (const auto& [at, button] : steps)
                if (frame - open0 >= at && frame - open0 < at + 3) pads[0].buttons = button;
        };
        struct Seen {
            bool loaded_before{}, equipped{}, loaded{}, swapped{}, in_hand{}, closed{}, one_fought{};
            std::size_t packages{};
        } seen;
        s6b.observe = [&](Engine& engine, std::uint64_t frame) {
            auto& p = engine.get<GameSystem>()->players[0];
            auto* weapons = engine.get<WeaponManager>();
            if (frame == 700) seen.loaded_before = x >= 0 && weapons->labels(x_model) != nullptr;
            if (frame == open0 + 800) {
                seen.equipped = p.power_socket == std::vector<int>({0, 1, 3}) && p.devices.size() == 4 && p.devices[3].flag;
                seen.loaded = weapons->labels(x_model) != nullptr;
            }
            if (frame == open0 + 1340) {
                seen.swapped = p.power_socket == std::vector<int>({3, 1, 0});
                seen.in_hand = p.weapons[0] == x_model && p.stats.weapon_model == x_model;
            }
            if (frame == open0 + 1990) {
                seen.closed = !engine.own_window_open(0) && engine.busy_slots() == 0;
                for (const auto& e : engine.topology_journal())
                    if (e.kind == Engine::TopologyEntry::package && e.frame > open0 && e.frame < open0 + 800) ++seen.packages;
                const auto* one = engine.get<ModelCtrlManager>()->player(1);
                seen.one_fought = one && one->control_enabled;
            }
        };
        const auto a6b = run_scenario(data, s6b, nullptr);
        std::cout << "  " << s6b.name << ": X record " << x << " (" << x_model << "); loaded before " << seen.loaded_before << ", equipped "
                  << seen.equipped << ", loaded " << seen.loaded << ", swapped " << seen.swapped << ", in hand " << seen.in_hand
                  << ", journaled packages " << seen.packages << ", closed " << seen.closed << '\n';
        check(x > 0 && !seen.loaded_before, "own Weapon Slot: X's package is not loaded before");
        check(seen.equipped && seen.loaded && seen.packages >= 1, "own Weapon Slot: X into socket 3, its package loaded and journaled");
        check(seen.swapped && seen.in_hand, "own Weapon Slot: sockets 1 and 3 swapped, X in hand");
        check(seen.closed && seen.one_fought, "own Weapon Slot: the window closes, slot 1 kept its control");
        const auto b6b = run_scenario(data, s6b, &a6b.applied);
        check(compare(a6b, b6b, s6b.name) == a6b.fingerprints.size(), "own Weapon Slot: the second engine agrees");
        const auto c6b = run_joiner(data, s6b, a6b);
        const auto m6b = compare(a6b, c6b, s6b.name + " (joiner)");
        std::cout << "  joiner restored after the swap: " << m6b << " steps equal after\n";
        check(m6b > 1000, "own Weapon Slot: the joiner compared the rest of the run");
    }
    // 7. Own talks wait for each other and trade with the talker's folders;
    // gifts look at the partner's room when given (the round 63 review).
    own_talks(data);
    own_gifts(data);
    own_sound_locks(data);

    // 8. The transition steps take the pads of the barrier tick.
    transition_pads(data);
    // 9. The barrier names the point the exit leads to.
    barrier_point(data);
}

} // namespace

// The room's story and modes at the title's Game Start (SEAMLESS.md 8.5): on
// the step of every TITLE2 GAMESTART (Engine::title_game_start), not at
// game_started's rising edge. That flag stays set after "Continue? No" took the
// player back to the title, and the title's option menu sets it without a game
// start: the next Game Start of the session got neither (round 56 review).
void title_application_at_every_game_start() {
    Engine engine{dw4::MountedResources{}};
    dw4::game::online::EngineHooks hooks;
    hooks.engine = [&]() -> Engine& { return engine; };
    dw4::game::online::RoomSettings settings;
    settings.difficulty = 2;
    settings.camera_mode = 1;
    settings.light_mode = 0;
    dw4::game::online::GameEngineLink link(hooks, settings);
    RoomStory room;
    room.flags[19] = 1;
    room.revision = 3;
    link.set_room_story(room);
    auto* sys = engine.get<GameSystem>();
    // The option menu's reload: game_started without a game start.
    sys->game_started = true;
    sys->difficulty = 0;
    sys->camera_mode = 0;
    link.after_live_step();
    check(!link.game_start() && sys->difficulty == 0 && sys->camera_mode == 0 && !engine.flags().count(19), "no application without GAMESTART");
    // GAMESTART (TITLE2): the story and the modes on that step, once.
    engine.title_game_start = true;
    check(link.game_start(), "the host sees the Game Start");
    link.after_live_step();
    // Round I1a (19.8.7): the original difficulty dialog's choice stays (0
    // here) and becomes the own settings' difficulty; the camera and light
    // mode are the own Online > Settings.
    check(!engine.title_game_start && sys->difficulty == 0 && link.settings().difficulty == 0 && sys->camera_mode == 1 && sys->light_mode == 0 &&
              engine.flags().at(19) == 1,
          "the own story and modes at the Game Start, the dialog's difficulty");
    sys->difficulty = 1;
    engine.title_game_start = true;
    link.after_live_step();
    check(sys->difficulty == 1 && link.settings().difficulty == 1, "a Hard Game Start makes the own difficulty Hard");
    // "Continue? No": the title again; its character select writes its own
    // difficulty and the record's story (game_started stays set).
    sys->difficulty = 0;
    engine.flags()[19] = 0;
    link.after_live_step();
    check(sys->difficulty == 0, "nothing between two Game Starts");
    engine.title_game_start = true;
    link.after_live_step();
    check(sys->difficulty == 0 && link.settings().difficulty == 0 && sys->camera_mode == 1 && engine.flags().at(19) == 1,
          "the session's next Game Start gets the story and modes again, with that dialog's difficulty");
}

int main(int argc, char** argv) {
    try {
        snapshot_bytes();
        carries_and_barriers();
        session_tables();
        forbidden_environment();
        rules_offline_defaults();
        rules_cheats_and_resets();
        rules_input_masking();
        rules_pad_redirect();
        rules_context_hash();
        rules_guards();
        rules_replay_and_split_without_players();
        barrier_without_data();
        dissolve_through_the_link();
        story_at_the_barrier();
        world_paths_without_data();
        title_application_at_every_game_start();
        leaving_redirect();
        scoped_commands();
        std::string data = argc > 1 ? argv[1] : "";
        if (data.empty())
            if (const char* env = std::getenv("DW4_TEST_DATA")) data = env;
        if (!data.empty() && std::filesystem::exists(data)) {
            std::cout << "online scenarios with the game data in " << data << '\n';
            data_scenarios(data);
        } else {
            std::cout << "online scenarios skipped (no game data: DW4_TEST_DATA)\n";
        }
        std::cout << checks << " online checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Online test failure: " << error.what() << '\n';
        return 1;
    }
}
