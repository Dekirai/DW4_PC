// The tick state's completeness (docs/SEAMLESS.md 6.13.3, round J).
//
// Without game data: XXH64's reference values, the header and section
// layout, refusals of foreign bytes and of another layout's version. With
// the game data (argument 1 or DW4_TEST_DATA): in real stages, online with
// one to four players walking, attacking and jumping, at state-safe ticks
// after the load end
//  - idempotence: the state applied into the engine it was taken from saves
//    the same bytes again;
//  - divergence trials: the state saved at T, 1-60 steps with random wrong
//    pads, the state applied in place, the same steps with the true pads:
//    every net fingerprint must equal the straight run's (a field the
//    serializer misses keeps the wrong pads' value and shows); a trial whose
//    window made a node lazily or changed the topology is skipped and counted;
//  - the rebuild (6.13.2 steps 1-6): a fresh engine restores the visit's
//    load snapshot, replays the visit's ticks up to the load end, applies the
//    state of T, makes up T's traversal and runs on with the true pads, equal
//    to the straight run. Its states are taken as the session takes them,
//    after the step and before its traversal, two of them in steps that
//    started a motion; without that traversal such a rebuild goes another way
//    (the counter-proof, stag0101);
//  - the randomizer's enemy shuffle: a wave that starts after such a join has
//    the host's enemies (stag0001).
// Arguments after the data: a stage, players, steps, trial spacing (one
// scenario instead of the set), for development; then the own window's
// frame, a dump range (its state-safe straight states kept and their
// canonical and raw XXH64 printed, "state hash F canonical H raw H") and a
// join frame. (Steps, window and join count on the pad program's clock,
// program_lead; the dump range and every printed frame on the engine's.)
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/engine/online_membership.hpp"
#include "dw4/engine/tick_state.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::PadSample;
int checks{};
int failures{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
void soft(bool condition, const std::string& message) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cout << "  FAIL " << message << '\n';
    }
}

void hash_vectors() {
    // XXH64 reference values (xxhsum).
    check(xxh64({}) == 0xEF46DB3751D8E999ull, "XXH64 of nothing");
    const std::string abc = "abc";
    check(xxh64({reinterpret_cast<const std::uint8_t*>(abc.data()), abc.size()}) == 0x44BC2CF5AD770999ull, "XXH64 of abc");
    std::string long_text;
    for (int i = 0; i < 100; ++i) long_text += char('a' + i % 26);
    const auto h1 = xxh64({reinterpret_cast<const std::uint8_t*>(long_text.data()), long_text.size()});
    long_text[50] ^= 1;
    const auto h2 = xxh64({reinterpret_cast<const std::uint8_t*>(long_text.data()), long_text.size()});
    check(h1 != h2, "XXH64 sees one bit");
}

void refusals() {
    std::vector<std::uint8_t> junk(64, 7);
    bool threw = false;
    try {
        (void)decode_tick_header(junk);
    } catch (const TickStateError& e) {
        threw = e.section() == "header";
    }
    check(threw, "foreign bytes are refused in the header");
    // The version: tick layout 4 since online protocol 59 (release 0.3.0: the
    // models' section with the mark of a monster /spawn made, two bytes per
    // model; the level sync's order and the player slots' caps). A header of
    // this build decodes; one of layout 3 (an older build's checkpoint) is
    // refused in the header, so it never reaches a section reader.
    check(tick_state_version() == 52001u, "tick layout 1 of snapshot 52 (online protocol 66)");
    auto header = [](std::uint32_t version) {
        std::vector<std::uint8_t> bytes(64, 0); // (form 0, an empty stage, frame, K, topology and sections 0)
        const std::uint32_t words[2] = {0x54345744u, version}; // "DW4T", the version (little endian)
        std::memcpy(bytes.data(), words, sizeof(words));
        return bytes;
    };
    const auto mine = decode_tick_header(header(tick_state_version()));
    check(mine.version == tick_state_version() && mine.sections == 0, "a header of this layout decodes");
    for (const std::uint32_t old : {49004u, 50000u, 50002u}) {
        threw = false;
        try {
            (void)decode_tick_header(header(old));
        } catch (const TickStateError& e) {
            threw = e.section() == "header" && std::string(e.what()).find("another version") != std::string::npos;
        }
        check(threw, "a tick state of layout " + std::to_string(old % 1000) + " is refused in the header");
    }
}

PadSample pad_for(std::uint64_t frame, int slot) {
    PadSample p;
    p.connected = true;
    const std::uint64_t phase = (frame / std::uint64_t(150 + 40 * slot) + std::uint64_t(slot)) % 8;
    static const int dirs[8][2] = {{0, 60}, {42, 42}, {60, 0}, {42, -42}, {0, -60}, {-42, -42}, {-60, 0}, {-42, 42}};
    if ((frame / 90) % 5 != 4) {
        p.left.x = float(dirs[phase][0]) / 74.0f;
        p.left.y = float(dirs[phase][1]) / 74.0f;
    }
    if ((frame + std::uint64_t(slot) * 11) % 37 < 2) p.buttons |= dw4::pad_button::a;
    if ((frame + std::uint64_t(slot) * 7) % 211 < 2) p.buttons |= dw4::pad_button::x;
    if ((frame + std::uint64_t(slot) * 13) % 401 < 2) p.buttons |= dw4::pad_button::b;
    return p;
}

std::array<PadSample, 4> pads_at(std::uint64_t frame) {
    std::array<PadSample, 4> pads{};
    for (int s = 0; s < 4; ++s) pads[std::size_t(s)] = pad_for(frame, s);
    return pads;
}

std::array<PadSample, 4> wrong_pads(std::mt19937& rng) {
    std::array<PadSample, 4> pads{};
    static const std::uint32_t buttons[] = {dw4::pad_button::a, dw4::pad_button::b, dw4::pad_button::x, dw4::pad_button::y,
                                            dw4::pad_button::r, dw4::pad_button::l, dw4::pad_button::z};
    for (auto& p : pads) {
        p.connected = true;
        p.left.x = float(int(rng() % 149) - 74) / 74.0f;
        p.left.y = float(int(rng() % 149) - 74) / 74.0f;
        for (const auto b : buttons)
            if (rng() % 6 == 0) p.buttons |= b;
    }
    return pads;
}

// The pad program and the frames of a scenario (steps, menu_at, join_at,
// rebuild_from) were chosen with the original's load, 312 to 389 steps in
// these stages. Online loads fast since 0.3.0 (17 or 18 steps), so the
// program's clock runs ahead of the engine's by the steps the load no longer
// takes: from the load end on the members get the pads they got before.
// Without it dng101b1 and dng102b3 stood in an open fork (no state-safe tick)
// for most of their run: 14 and 5 states instead of 49 and 44, six rebuilds
// and dng101b1's own window were missing, and nothing failed (run() asks now).
std::uint64_t program_lead(std::string_view stage) {
    static constexpr std::pair<std::string_view, std::uint64_t> kLeads[] = {
        {"stag0101", 347}, {"dng101b1", 295}, {"stag0102", 372}, {"stagbs02", 342}, {"dng102b3", 348}, {"stagbs01", 334}, {"dngq1b2e", 332}};
    for (const auto& [name, lead] : kLeads)
        if (name == stage) return lead;
    return 340;
}

struct Scenario {
    std::string stage;
    int players = 2;
    std::vector<std::string> species;
    std::uint64_t steps = 3000;
    std::uint64_t every = 97;
    // Slot 1's own status window (round 63) from this frame: START, then
    // A (Equipment) / B / DOWN / A (Folder) / B / B / B, 120 frames apart;
    // its copies of the window models and lines stay after it closes. 0: none.
    std::uint64_t menu_at = 0;
    // Diagnosis: the straight run keeps its raw states of these frames, and
    // a trial's true-pad steps are compared with them section by section.
    std::uint64_t dump_from = 0, dump_to = 0;
    // A member joins (online_join_player, slot `players`, p_girumon) at the
    // first joinable tick from this frame (0: none).
    std::uint64_t join_at = 0;
    // One more rebuild from the first state at or after this frame (0: none).
    std::uint64_t rebuild_from = 0;
    // An online event's rates for the whole visit (event_play).
    BonusRates event{};
    // The level sync's order for the whole visit (the event's EXP takes slot 1 over its cap).
    GuestLevel order{};
    // The program's frame at an engine's frame (`stage` in lower case, as the engine's stage names).
    std::uint64_t program(std::uint64_t frame) const { return frame + program_lead(stage); }
    std::array<PadSample, 4> pads(std::uint64_t engine_frame) const {
        const std::uint64_t frame = program(engine_frame);
        auto out = pads_at(frame);
        if (menu_at && frame + 30 >= menu_at && frame <= menu_at + 1000) {
            auto& pad = out[1];
            pad = PadSample{};
            pad.connected = true;
            static constexpr std::uint32_t presses[] = {dw4::pad_button::start, dw4::pad_button::a, dw4::pad_button::b, dw4::pad_button::down,
                                                        dw4::pad_button::a,     dw4::pad_button::b, dw4::pad_button::b, dw4::pad_button::b};
            if (frame >= menu_at) {
                const std::uint64_t t = frame - menu_at;
                if (t % 120 < 3 && t / 120 < std::size(presses)) pad.buttons = presses[t / 120];
            }
        }
        return out;
    }
};

// Under an event the pads above are not enough (they defeat nobody): every 30
// frames a wave of stag0101 (its Very Hard list has everything) comes again
// and falls, with its EXP, and the Bits and X-Data on the ground come to
// player 1. A function of the engine's state alone, so every run of the same
// frame does the same.
void event_play(Engine& engine) {
    auto* models = engine.get<ModelCtrlManager>();
    const auto* player = models ? models->player(0) : nullptr;
    if (engine.online().bonus == BonusRates{} || !engine.load_end_frame() || !player || !player->node) return;
    const auto generator = [&](std::string_view command) {
        Packet packet;
        packet.strings.emplace_back("GENE-14");
        engine.messenger().send(engine, "GENERATER", std::nullopt, -1, command, packet);
    };
    switch (engine.frame() % 30) {
    case 0:
        for (auto& ram : models->rams())
            if (ram->category == "ITEM") ram->generated = false;
        generator("RESTART");
        break;
    case 10:
        generator("STOP");
        for (const auto& wave : engine.get<GeneraterManager>()->waves())
            if (wave.name == "GENE-14")
                for (const int member : wave.members)
                    if (auto* enemy = models->find(wave.enemy, member); enemy && enemy->generated) {
                        engine.get<GameSystem>()->experience_up(engine, 0, enemy->record);
                        enemy->hp = 0;
                        enemy->generated = false;
                    }
        break;
    default:
        for (auto& ram : models->rams())
            if (ram->category == "ITEM" && ram->generated && ram->item_table == 1 && ram->node) ram->node->matrix = player->node->matrix;
    }
}

void host_step(Engine& engine, const std::array<PadSample, 4>& pads) {
    event_play(engine);
    engine.step(pads);
    if (!engine.held()) engine.traverse_scene();
}

Engine& start(std::unique_ptr<Engine>& holder, const std::filesystem::path& data, const Scenario& sc) {
    holder = std::make_unique<Engine>(data);
    Engine& engine = *holder;
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_tick_state_tests_cards");
    // A session's common sound banks come long before any online visit (the
    // original loads them at boot, 802F902C; the port with the session's first
    // sound effect), so they stand before the stage's, as a restored engine
    // has them (SoundManager::restore); a direct start would load them after
    // the stage's, and a request two banks hold would find another bank than
    // a classic joiner's. (missing_cues loads them and changes nothing else.)
    if (auto* sound = engine.get<SoundManager>()) (void)sound->missing_cues(engine, {});
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    for (int s = 0; s < sc.players; ++s) {
        sys->players[std::size_t(s)].joined = true;
        if (s < int(sc.species.size())) sys->players[std::size_t(s)].digimon = sc.species[std::size_t(s)];
    }
    OnlineRules rules;
    rules.enabled = true;
    rules.present = std::uint8_t((1u << sc.players) - 1u);
    if (rules.bonus = sc.event; sc.event != BonusRates{}) sys->difficulty = 2;
    rules.guest_level = sc.order;
    engine.set_online(rules);
    engine.set_split_identity(0);
    engine.request_stage(sc.stage);
    return engine;
}

struct Straight {
    std::map<std::uint64_t, std::uint64_t> fingerprints; // post-step frame -> net fingerprint
    std::vector<std::uint8_t> snapshot;                  // the visit's load snapshot
    std::vector<std::array<PadSample, 4>> load_log;      // the visit's steps from the load step to the load end
    std::uint64_t load_frame{}, load_end{};
    std::map<std::uint64_t, std::vector<std::uint8_t>> states; // Scenario::dump_from..dump_to
    std::uint64_t joined{}; // the pre-step frame of the join (0: none)
    // The canonical states at a few state-safe frames (the classic joiner's
    // comparison) and every step's pads since the load step.
    std::map<std::uint64_t, std::vector<std::uint8_t>> canonical;
    std::vector<std::array<PadSample, 4>> visit_log;
    // The STATEHASH (canonical hash) at every state-safe frame that is a
    // multiple of kHashEvery after the load end: a rebuilt engine's own
    // STATEHASH reports soon after its join are compared with these.
    std::map<std::uint64_t, std::uint64_t> state_hashes;
};

constexpr std::uint64_t kHashEvery = 20;

PlayerCarry joiner_carry() {
    PlayerCarry c;
    c.slot = GameSystem::PlayerSlot{};
    c.slot.digimon = "p_girumon";
    c.slot.weapons = {"w_common02", "", ""};
    c.slot.stats.level = 5;
    c.personal.gate_stage_name = "GateOff";
    c.personal.gate_stage_no = -1;
    return c;
}

Straight run_straight(const std::filesystem::path& data, const Scenario& sc) {
    Straight out;
    std::unique_ptr<Engine> holder;
    Engine& engine = start(holder, data, sc);
    std::uint64_t serial = 0;
    bool fresh_visit = false;
    for (std::uint64_t i = program_lead(sc.stage); i < sc.steps; ++i) {
        const auto pads = sc.pads(engine.frame());
        if (sc.join_at && !out.joined && sc.program(engine.frame()) >= sc.join_at && engine.joinable()) {
            out.joined = engine.frame();
            engine.online_join_player(sc.players, joiner_carry(), 0);
        }
        host_step(engine, pads);
        if (const auto* s = engine.stage_snapshot(); s && s->serial != serial && !out.load_end) {
            serial = s->serial;
            out.snapshot = engine.snapshot_bytes(SnapshotForm::raw);
            out.load_frame = engine.frame();
            out.load_log.clear();
            out.visit_log.clear();
            fresh_visit = true;
        } else if (serial && !out.load_end) {
            out.load_log.push_back(pads);
        }
        if (!out.load_end && engine.load_end_frame()) out.load_end = engine.load_end_frame();
        // The first visit only (a boss stage may end in another stage).
        if (out.load_end && (engine.stage_name() != sc.stage || engine.pending_stage())) break;
        out.fingerprints[engine.frame()] = engine.net_fingerprint();
        if (sc.dump_to) {
            static std::string last;
            const auto why = engine.state_unsafe_reason();
            if (why != last) std::cout << "  straight " << engine.frame() << ": " << (why.empty() ? std::string("safe") : why) << " busy " << int(engine.busy_slots()) << std::endl;
            last = why;
        }
        if (serial && !fresh_visit) out.visit_log.push_back(pads);
        fresh_visit = false;
        if (out.load_end && engine.frame() >= out.load_end + 300 && engine.frame() % 500 == 0 && out.canonical.size() < 6 && engine.state_safe())
            out.canonical[engine.frame()] = engine.save_tick_state(TickForm::canonical);
        if (out.load_end && engine.frame() > out.load_end && engine.frame() % kHashEvery == 0 && engine.state_safe())
            out.state_hashes[engine.frame()] = engine.tick_state_hash();
        if (sc.dump_to && engine.frame() >= sc.dump_from && engine.frame() <= sc.dump_to && engine.state_safe()) {
            out.states[engine.frame()] = engine.save_tick_state();
            // The kept states' hashes (canonical = the STATEHASH, raw), one line each: two builds' lists
            // compare their tick-state bytes for the same run.
            std::cout << "  state hash " << engine.frame() << " canonical " << std::hex << engine.tick_state_hash() << " raw "
                      << xxh64(out.states[engine.frame()]) << std::dec << std::endl;
        }
    }
    if (const auto& p = engine.get<GameSystem>()->players[0]; sc.event != BonusRates{})
        soft(p.bits > 0 && p.xdata > 0 && p.stats.level > 1, sc.stage + ": the event's Bits, X-Data and EXP were paid");
    if (const auto& p = engine.get<GameSystem>()->players[1]; !sc.order.none())
        soft(p.stats.lowered() && p.stats.level_cap == sc.order.cap && p.stats.grade_cap == sc.order.grade,
             sc.stage + ": slot 1 passed the level sync's cap");
    engine.set_online(OnlineRules{});
    return out;
}

bool dense_rebuilds() {
    static const bool on = [] {
        const char* text = std::getenv("DW4_TICKSTATE_REBUILDS");
        return text && std::string(text) == "all";
    }();
    return on;
}

struct Trials {
    int saved{}, idempotent{}, trials{}, passed{}, skipped{}, rebuilds{};
    double save_ms{}, apply_ms{}, hash_ms{};
    std::size_t bytes{};
    std::map<std::string, int> unsafe;
};

double ms_since(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

// A shown model started a motion in this step: until the traversal evaluates
// it, every update of the combiner starts it anew (MotionState::fresh).
bool motion_started(const Engine& engine) {
    std::vector<const Ram*> rams;
    engine.get<ActionManager>()->tick_rams(rams);
    return std::any_of(rams.begin(), rams.end(), [](const Ram* ram) {
        const auto& action = static_cast<const ActionManager::ActionRam&>(*ram);
        return action.action_active && action.visible && action.motion.fresh;
    });
}

// A state for the rebuild, taken between T's step and its traversal.
struct Kept {
    std::uint64_t at{};
    std::vector<std::uint8_t> bytes;
    bool motion{}; // motion_started
};

// The in-place trials on one engine that follows the straight run's pads.
void run_trials(const std::filesystem::path& data, const Scenario& sc, const Straight& straight, Trials& t, std::vector<Kept>& kept) {
    std::unique_ptr<Engine> holder;
    Engine& engine = start(holder, data, sc);
    std::mt19937 rng(0x5EED);
    std::uint64_t next_trial = 0;
    bool rebuild_from_taken = false;
    int reported = 0;
    int motions = 0;
    std::uint64_t next_motion = straight.load_end + 200;
    while (engine.frame() < straight.fingerprints.rbegin()->first) {
        if (straight.joined && engine.frame() == straight.joined) engine.online_join_player(sc.players, joiner_carry(), 0);
        // (host_step, with the session's place for a state: Session::after_step.)
        const auto true_pads = sc.pads(engine.frame());
        event_play(engine);
        engine.step(true_pads);
        const auto frame = engine.frame();
        std::vector<std::uint8_t> live;
        if (straight.load_end && frame >= straight.load_end && engine.state_safe()) {
            const bool motion = motions < 2 && frame >= next_motion && motion_started(engine);
            if (motion || frame >= next_trial) live = engine.save_tick_state();
            if (motion) {
                kept.push_back({frame, live, true});
                ++motions;
                next_motion = frame + 500;
            }
        }
        if (!engine.held()) engine.traverse_scene();
        if (!straight.fingerprints.contains(frame)) break;
        if (straight.fingerprints.at(frame) != engine.net_fingerprint()) {
            soft(false, sc.stage + ": the trial engine left the straight run at frame " + std::to_string(frame));
            break;
        }
        if (!straight.load_end || frame < straight.load_end || frame < next_trial) continue;
        const auto why = engine.state_unsafe_reason();
        if (!why.empty()) {
            ++t.unsafe[why];
            continue;
        }
        next_trial = frame + sc.every;
        auto t0 = std::chrono::steady_clock::now();
        std::vector<std::uint8_t> bytes;
        try {
            bytes = engine.save_tick_state();
        } catch (const std::exception& e) {
            soft(false, sc.stage + ": save at " + std::to_string(frame) + ": " + e.what());
            break;
        }
        t.save_ms += ms_since(t0);
        t.bytes = std::max(t.bytes, bytes.size());
        ++t.saved;
        if (t.saved == 1 && std::getenv("DW4_TICKSTATE_SECTIONS")) {
            std::cout << "  sections:";
            for (const auto& section : tick_sections(bytes))
                if (section.bytes.size() > 2048) std::cout << ' ' << section.name << '=' << section.bytes.size() / 1024 << "K";
            std::cout << std::endl;
        }
        t0 = std::chrono::steady_clock::now();
        (void)engine.tick_state_hash();
        t.hash_ms += ms_since(t0);
        // States for the rebuild: the first and then every 12th (after a
        // member's window, its copies come back through the journal).
        // (DW4_TICKSTATE_REBUILDS=all, diagnosis: every state, each rebuild for kRebuildHashSteps steps.)
        const bool extra = sc.rebuild_from && sc.program(frame) >= sc.rebuild_from && !std::exchange(rebuild_from_taken, true);
        if (t.saved == 1 || (t.saved % 12 == 0 && kept.size() < 6 + std::size_t(motions)) || extra || (dense_rebuilds() && kept.size() < 80))
            kept.push_back({frame, std::move(live)});
        // Idempotence: applied into itself, it saves the same bytes.
        t0 = std::chrono::steady_clock::now();
        try {
            engine.apply_tick_state(bytes);
        } catch (const TickStateError& e) {
            soft(false, sc.stage + ": apply at " + std::to_string(frame) + ": " + e.what());
            break;
        }
        t.apply_ms += ms_since(t0);
        const auto again = engine.save_tick_state();
        if (again == bytes) ++t.idempotent;
        else soft(false, sc.stage + ": not idempotent at " + std::to_string(frame) + " (" + first_differing_section(bytes, again) + ")");
        // The divergence trial.
        int window = 1 + int(rng() % 60);
        // (No window across the join: its tick comes from the straight run.)
        if (straight.joined && frame < straight.joined && frame + std::uint64_t(window) + 1 >= straight.joined) {
            next_trial = straight.joined + 1;
            continue;
        }
        const auto nodes_before = engine.scenes().node_count();
        const auto topology_before = engine.topology_hash();
        for (int k = 0; k < window && engine.online().enabled; ++k) host_step(engine, wrong_pads(rng));
        const bool topology_changed = engine.topology_hash() != topology_before || engine.scenes().node_count() != nodes_before ||
                                      engine.stage_name() != sc.stage || engine.pending_stage();
        try {
            engine.apply_tick_state(bytes);
        } catch (const TickStateError& e) {
            if (topology_changed && e.section() == "topology") {
                ++t.skipped;
                // The engine is lost for this run: rebuild it from the straight run.
                break;
            }
            soft(false, sc.stage + ": apply after the window at " + std::to_string(frame) + ": " + e.what());
            break;
        }
        if (topology_changed) ++t.skipped;
        ++t.trials;
        bool equal = true;
        bool diagnosed = false;
        for (int k = 0; k < window; ++k) {
            host_step(engine, sc.pads(engine.frame()));
            const auto f = engine.frame();
            if (!straight.fingerprints.contains(f)) break;
            if (const auto kept = straight.states.find(f); kept != straight.states.end() && !diagnosed && engine.state_safe()) {
                const auto mine = engine.save_tick_state();
                if (mine != kept->second) {
                    diagnosed = true;
                    // DW4_TICKSTATE_DUMP=DIR: both states for tools/online/tickstate_diff.py.
                    if (const char* dir = std::getenv("DW4_TICKSTATE_DUMP")) {
                        const auto base = std::filesystem::path(dir) / (sc.stage + "_" + std::to_string(f));
                        std::ofstream(base.string() + "_straight.bin", std::ios::binary)
                            .write(reinterpret_cast<const char*>(kept->second.data()), std::streamsize(kept->second.size()));
                        std::ofstream(base.string() + "_trial.bin", std::ios::binary)
                            .write(reinterpret_cast<const char*>(mine.data()), std::streamsize(mine.size()));
                    }
                    std::cout << "  trial at " << frame << ": the state differs first at frame " << f << " in "
                              << first_differing_section(kept->second, mine) << std::endl;
                }
            }
            if (straight.fingerprints.at(f) != engine.net_fingerprint()) {
                equal = false;
                if (reported < 8 && straight.states.count(f))
                    std::cout << "  (at " << f << " the trial engine is " << (engine.state_safe() ? std::string("safe") : engine.state_unsafe_reason())
                              << ", its state " << (engine.state_safe() && engine.save_tick_state() == straight.states.at(f) ? "equal" : "other") << ")" << std::endl;
                if (reported++ < 8)
                    std::cout << "  FAIL " << sc.stage << ": trial at " << frame << " (window " << window << ") differs from frame " << f
                              << (topology_changed ? " (a node was made in the window)" : "") << '\n';
                break;
            }
        }
        if (equal) ++t.passed;
        else if (!topology_changed) {
            ++failures;
            break; // the engine is off the straight run now
        } else {
            break;
        }
    }
    engine.set_online(OnlineRules{});
}

// 6.13.2 steps 1-6: a fresh engine from the visit's load snapshot, its load
// ticks, the state of T applied, T's traversal, then the true pads. Without
// the traversal (`settle` false, the counter-proof) a difference is no
// failure. True: equal to the straight run to the end.
constexpr int kRebuildReplaySteps = 20;  // the joiner's catch-up from T (replay mode)
constexpr int kRebuildHashSteps = 1200; // its STATEHASH compared over two periods
bool run_rebuild(const std::filesystem::path& data, const Scenario& sc, const Straight& straight, const Kept& state, Trials& t,
                 bool settle = true) {
    const auto at = state.at;
    const auto& bytes = state.bytes;
    Engine engine(data);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_tick_state_tests_cards");
    engine.restore(decode_snapshot(straight.snapshot));
    if (!engine.held()) engine.traverse_scene();
    engine.set_split_identity(0);
    engine.set_replay(true);
    for (const auto& pads : straight.load_log) host_step(engine, pads);
    engine.set_replay(false);
    soft(engine.frame() == straight.load_end, sc.stage + ": the rebuild reaches the load end (" + std::to_string(engine.frame()) + " vs " +
                                                  std::to_string(straight.load_end) + ")");
    soft(engine.load_end_frame() == straight.load_end, sc.stage + ": the rebuild's own load end equals K");
    try {
        engine.apply_tick_state(bytes);
    } catch (const TickStateError& e) {
        soft(false, sc.stage + ": rebuild apply of " + std::to_string(at) + ": " + e.what());
        engine.set_online(OnlineRules{});
        return false;
    }
    soft(engine.frame() == at, sc.stage + ": the rebuilt engine is at T");
    const auto again = engine.save_tick_state();
    soft(again == bytes, sc.stage + ": the rebuild saves T's bytes (" + (again == bytes ? std::string() : first_differing_section(bytes, again)) + ")");
    if (settle && !engine.held()) engine.traverse_scene();
    // As a joiner: its first steps from T are a catch-up in replay mode, then
    // it plays live; its STATEHASH reports from its join on are compared with
    // the members' (6.13.4). Since protocol 48 it joins about 25 ticks after T,
    // so its first report may come right after the rebuild (S3: c rebuilt at
    // 1753, its STATEHASH of 1800 differed while every NETFP was equal).
    engine.set_replay(true);
    int steps = 0, hashes = 0;
    bool hash_failed = false;
    while (engine.frame() < straight.fingerprints.rbegin()->first && !(dense_rebuilds() && steps >= kRebuildHashSteps)) {
        if (steps == kRebuildReplaySteps) engine.set_replay(false);
        if (straight.joined && engine.frame() == straight.joined) engine.online_join_player(sc.players, joiner_carry(), 0);
        host_step(engine, sc.pads(engine.frame()));
        ++steps;
        if (!straight.fingerprints.contains(engine.frame())) break;
        if (straight.fingerprints.at(engine.frame()) != engine.net_fingerprint()) {
            soft(!settle, sc.stage + ": the rebuild of " + std::to_string(at) + " differs from frame " + std::to_string(engine.frame()));
            if (!settle)
                std::cout << "  rebuild of " << at << " without its traversal: another net fingerprint " << steps << " steps after T\n";
            engine.set_online(OnlineRules{});
            return false;
        }
        if (const auto h = straight.state_hashes.find(engine.frame());
            !hash_failed && steps <= kRebuildHashSteps && h != straight.state_hashes.end() && engine.state_safe()) {
            ++hashes;
            if (engine.tick_state_hash() != h->second && !settle) {
                hash_failed = true;
                std::cout << "  rebuild of " << at << " without its traversal: another STATEHASH " << steps << " steps after T\n";
            } else if (engine.tick_state_hash() != h->second) {
                hash_failed = true;
                std::string where;
                if (const auto kept = straight.states.find(engine.frame()); kept != straight.states.end()) {
                    const auto mine = engine.save_tick_state();
                    where = " in " + first_differing_section(kept->second, mine);
                    // DW4_TICKSTATE_DUMP=DIR: both states for tools/online/tickstate_diff.py.
                    if (const char* dir = std::getenv("DW4_TICKSTATE_DUMP")) {
                        const auto base =
                            std::filesystem::path(dir) / (sc.stage + "_rebuild_" + std::to_string(at) + "_" + std::to_string(engine.frame()));
                        std::ofstream(base.string() + "_straight.bin", std::ios::binary)
                            .write(reinterpret_cast<const char*>(kept->second.data()), std::streamsize(kept->second.size()));
                        std::ofstream(base.string() + "_rebuild.bin", std::ios::binary)
                            .write(reinterpret_cast<const char*>(mine.data()), std::streamsize(mine.size()));
                    }
                }
                soft(false, sc.stage + ": the rebuild of " + std::to_string(at) + " has another STATEHASH at frame " +
                                std::to_string(engine.frame()) + " (" + std::to_string(steps) + " steps after T" + where + ")");
            }
        }
    }
    if (settle) {
        ++t.rebuilds;
        std::cout << "  rebuild of " << at << (state.motion ? " (a motion started)" : "") << ": equal for " << steps << " steps, " << hashes
                  << " STATEHASH compared\n";
    }
    engine.set_online(OnlineRules{});
    return !hash_failed;
}

// A classic joiner (the catch-up of today, 6.6): the visit's load snapshot
// and every tick since in replay mode. Its canonical tick state must equal
// the straight run's at the same frames: the members' STATEHASH reports of
// an instance a member joined by catch-up are compared (6.13.4).
void run_classic(const std::filesystem::path& data, const Scenario& sc, const Straight& straight) {
    if (straight.canonical.empty()) return;
    Engine engine(data);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_tick_state_tests_cards");
    engine.restore(decode_snapshot(straight.snapshot));
    if (!engine.held()) engine.traverse_scene();
    engine.set_split_identity(-1);
    engine.set_replay(true);
    int compared = 0;
    std::size_t at = 0;
    while (at < straight.visit_log.size() && engine.frame() < straight.canonical.rbegin()->first) {
        if (straight.joined && engine.frame() == straight.joined) engine.online_join_player(sc.players, joiner_carry(), 0);
        host_step(engine, straight.visit_log[at++]);
        if (const auto it = straight.canonical.find(engine.frame()); it != straight.canonical.end()) {
            ++compared;
            if (!engine.state_safe()) {
                soft(false, sc.stage + ": the classic joiner is not state-safe at " + std::to_string(it->first) + " (" + engine.state_unsafe_reason() + ")");
                continue;
            }
            const auto mine = engine.save_tick_state(TickForm::canonical);
            if (mine != it->second) {
                soft(false, sc.stage + ": the classic joiner's canonical state differs at " + std::to_string(it->first) + " in " +
                                first_differing_section(it->second, mine));
                if (const char* dir = std::getenv("DW4_TICKSTATE_DUMP")) {
                    const auto base = std::filesystem::path(dir) / (sc.stage + "_classic_" + std::to_string(it->first));
                    std::ofstream(base.string() + "_straight.bin", std::ios::binary)
                        .write(reinterpret_cast<const char*>(it->second.data()), std::streamsize(it->second.size()));
                    std::ofstream(base.string() + "_classic.bin", std::ios::binary)
                        .write(reinterpret_cast<const char*>(mine.data()), std::streamsize(mine.size()));
                }
                break;
            }
        }
    }
    std::cout << "  classic joiner: " << compared << " canonical states compared" << std::endl;
    engine.set_online(OnlineRules{});
}

// Round I1b's integration (fix-019's S22b): what a stage load keeps must be in
// the stage snapshot. An engine plays stag0101 with its random WAITCHECK
// minimum set (stag0101's WAITCHECK 'R' with 'S' sets 120, the original's
// global 80535A60) and changes to stag0102; a fresh engine restores the
// change's snapshot and replays the steps since (a classic joiner, a save
// state, a fallback): its canonical tick state equals the straight engine's at
// state-safe frames after the load end. Before, its minimum was 0 there.
void stage_change_restore(const std::filesystem::path& data) {
    const auto t0 = std::chrono::steady_clock::now();
    Scenario sc{"stag0101", 2, {"p_agumon", "p_dorumon"}};
    std::unique_ptr<Engine> holder;
    Engine& engine = start(holder, data, sc);
    std::uint64_t steps = 0;
    while (!engine.load_end_frame() && steps < 3000) {
        host_step(engine, sc.pads(engine.frame()));
        ++steps;
    }
    check(engine.load_end_frame() != 0, "stage change restore: stag0101 reached its load end");
    for (int i = 0; i < 200; ++i) host_step(engine, sc.pads(engine.frame()));
    auto* actions = engine.get<ActionManager>();
    check(actions != nullptr, "stage change restore: the action manager");
    actions->set_random_wait_min(120.0f);
    // The loot boxes (0.2.6): the number travels in the player slot.
    engine.get<GameSystem>()->players[1].boxes_opened = 0x123456;
    const auto serial = engine.stage_snapshot() ? engine.stage_snapshot()->serial : 0;
    engine.request_stage("stag0102");
    std::vector<std::uint8_t> snapshot;
    std::vector<std::array<PadSample, 4>> visit;
    std::map<std::uint64_t, std::vector<std::uint8_t>> canonical;
    std::uint64_t load_end = 0;
    std::uint64_t print = 0; // the fingerprint at the first kept state, as a save state file stores it
    for (steps = 0; steps < 4000 && canonical.size() < 3; ++steps) {
        const auto pads = sc.pads(engine.frame());
        host_step(engine, pads);
        if (snapshot.empty()) {
            if (const auto* s = engine.stage_snapshot(); s && s->serial != serial) snapshot = engine.snapshot_bytes(SnapshotForm::raw);
            continue;
        }
        visit.push_back(pads);
        if (!load_end && engine.load_end_frame()) load_end = engine.load_end_frame();
        if (load_end && engine.frame() >= load_end + 60 && engine.frame() % 100 == 0 && engine.state_safe()) {
            canonical[engine.frame()] = engine.save_tick_state(TickForm::canonical);
            if (canonical.size() == 1) print = engine.fingerprint();
        }
    }
    check(!snapshot.empty() && load_end != 0 && !canonical.empty(), "stage change restore: stag0102 loaded");
    check(decode_snapshot(snapshot).random_wait_min == 120.0f, "stage change restore: the snapshot keeps the random WAITCHECK minimum");
    {
        const auto kept = decode_snapshot(snapshot);
        const auto* system = static_cast<const GameSystem*>(kept.system.get());
        check(system && system->players[1].boxes_opened == 0x123456 && system->players[0].boxes_opened == 0 && !kept.classic_keeper && !kept.classic_xdata,
              "stage change restore: the snapshot keeps the boxes opened, a live load the keeper's new menu and the shop's new prices");
    }
    const auto straight_min = actions->random_wait_min();
    engine.set_online(OnlineRules{});
    holder.reset();

    { // (one online engine at a time: this one ends before the old list's)
        Engine restored(data);
        restored.set_card_root(std::filesystem::temp_directory_path() / "dw4_tick_state_tests_cards");
        restored.restore(decode_snapshot(snapshot));
        if (!restored.held()) restored.traverse_scene();
        restored.set_split_identity(-1);
        restored.set_replay(true);
        int compared = 0;
        for (std::size_t at = 0; at < visit.size() && restored.frame() < canonical.rbegin()->first; ++at) {
            host_step(restored, visit[at]);
            if (const auto it = canonical.find(restored.frame()); it != canonical.end()) {
                ++compared;
                const auto mine = restored.save_tick_state(TickForm::canonical);
                soft(mine == it->second, "stage change restore: the restored engine's tick state at " + std::to_string(it->first) +
                                             (mine == it->second ? std::string() : " differs in " + first_differing_section(it->second, mine)));
                if (compared == 1) {
                    // The boxes opened: restored with the slot, and in the tick state (a join, a repair, a return).
                    auto& slot = restored.get<GameSystem>()->players[1];
                    check(slot.boxes_opened == 0x123456 && !restored.classic_keeper() && !restored.classic_xdata(),
                          "stage change restore: the restored slot's boxes opened");
                    const auto raw = restored.save_tick_state();
                    slot.boxes_opened = 9;
                    check(restored.save_tick_state(TickForm::canonical) != mine, "stage change restore: the tick state holds the boxes opened");
                    restored.apply_tick_state(raw);
                    check(restored.get<GameSystem>()->players[1].boxes_opened == 0x123456,
                          "stage change restore: a tick state brings the boxes opened back");
                }
            }
        }
        soft(compared == int(canonical.size()), "stage change restore: every kept state compared");
        soft(restored.get<ActionManager>()->random_wait_min() == straight_min, "stage change restore: the restored minimum equals the straight one");
        restored.set_online(OnlineRules{});
        std::cout << "stage change restore (stag0101 -> stag0102, minimum 120): " << compared << " states compared; " << ms_since(t0) / 1000.0
                  << " s\n";
    }

    { // A 0.2.10 state (snapshot 47): the X-Data shop's old prices, the keeper's new menu.
        Engine from47(data);
        from47.set_card_root(std::filesystem::temp_directory_path() / "dw4_tick_state_tests_cards");
        from47.restore(decode_snapshot(encode_snapshot_as(decode_snapshot(snapshot), 47)));
        const auto again = decode_snapshot(from47.snapshot_bytes(SnapshotForm::raw));
        check(from47.classic_xdata() && !from47.classic_keeper(), "old prices: a restored 47 state has them, not the keeper's old list");
        check(again.classic_xdata && !again.classic_keeper, "old prices: saved again in that stage, they stay");
        from47.set_online(OnlineRules{});
    }

    // D14: a 0.2.5 state (snapshot 44) plays the Appraisal Keeper's old list
    // until the next stage load; saved again in that stage it keeps it. The
    // X-Data shop's old prices (every state before 48) end the same way.
    const auto t1 = std::chrono::steady_clock::now();
    Engine old(data);
    old.set_card_root(std::filesystem::temp_directory_path() / "dw4_tick_state_tests_cards");
    old.restore(decode_snapshot(encode_snapshot_as(decode_snapshot(snapshot), 44)));
    if (!old.held()) old.traverse_scene();
    old.set_split_identity(-1);
    old.set_replay(true);
    check(old.classic_keeper() && old.stage_snapshot() && old.stage_snapshot()->classic_keeper, "old list: a restored 44 state has it");
    check(old.classic_xdata() && old.stage_snapshot()->classic_xdata, "old prices: a restored 44 state has them");
    {
        const auto again = decode_snapshot(old.snapshot_bytes(SnapshotForm::raw));
        check(again.classic_keeper, "old list: saved again in that stage, it stays");
        check(again.classic_xdata, "old prices: saved again in that stage, they stay");
    }
    check(old.get<GameSystem>()->players[1].boxes_opened == 0, "old list: a 44 state's slots have no boxes opened");
    for (std::size_t at = 0; at < visit.size() && old.frame() < canonical.begin()->first; ++at) host_step(old, visit[at]);
    check(old.load_end_frame() != 0 && old.classic_keeper(), "old list: kept while the stage runs");
    check(old.classic_xdata(), "old prices: kept while the stage runs");
    // (A state file stores the fingerprint and compares it after the replay.)
    soft(old.frame() == canonical.begin()->first && old.fingerprint() == print, "old prices: the replay ends with the saved session's fingerprint");
    const auto old_serial = old.stage_snapshot()->serial;
    old.request_stage("stag0101");
    for (steps = 0; steps < 3000 && old.stage_snapshot()->serial == old_serial; ++steps) host_step(old, sc.pads(old.frame()));
    check(old.stage_snapshot()->serial != old_serial && !old.classic_keeper() && !old.stage_snapshot()->classic_keeper,
          "old list: the next stage load ends it");
    check(!old.classic_xdata() && !old.stage_snapshot()->classic_xdata, "old prices: the next stage load ends them");
    old.set_online(OnlineRules{});
    std::cout << "old list (a 44 state, then a stage load after " << steps << " steps): " << ms_since(t1) / 1000.0 << " s\n";
}

// 0.3.0's total test (S22a): two members with their own cameras, one leaves
// (an exit it took alone), the other plays on and changes the stage. A guest
// that joins it there starts from the load snapshot, and its whole state equals
// the host's: before, the host's held the step the union pass last ran at in
// the stage before, the guest's none.
void split_then_stage_change(const std::filesystem::path& data) {
    const auto t0 = std::chrono::steady_clock::now();
    const std::string what = "stage change after a split: ";
    Scenario sc{"stag0101", 2, {"p_agumon", "p_dorumon"}};
    std::unique_ptr<Engine> holder;
    Engine& engine = start(holder, data, sc);
    int steps = 0;
    while (!engine.load_end_frame() && steps++ < 3000) host_step(engine, sc.pads(engine.frame()));
    check(engine.load_end_frame() != 0, what + "stag0101 reached its load end");
    auto rules = engine.online();
    rules.player_cameras = 0b11;
    engine.set_online(rules);
    for (int i = 0; i < 120; ++i) host_step(engine, sc.pads(engine.frame()));
    for (steps = 0; steps < 1200 && !engine.membership_safe(); ++steps) host_step(engine, sc.pads(engine.frame()));
    engine.online_remove_player(1);
    for (int i = 0; i < 60; ++i) host_step(engine, sc.pads(engine.frame()));
    check(engine.online().present == 0b01 && engine.online().player_cameras != 0, what + "one member left, still with a camera of its own");
    const auto serial = engine.stage_snapshot() ? engine.stage_snapshot()->serial : 0;
    engine.request_stage("stag0102");
    std::vector<std::uint8_t> snapshot, state;
    std::vector<std::array<PadSample, 4>> visit;
    for (steps = 0; steps < 4000 && state.empty(); ++steps) {
        const auto pads = sc.pads(engine.frame());
        host_step(engine, pads);
        if (snapshot.empty()) {
            if (const auto* s = engine.stage_snapshot(); s && s->serial != serial) snapshot = engine.snapshot_bytes(SnapshotForm::raw);
            continue;
        }
        visit.push_back(pads);
        if (engine.load_end_frame() && engine.frame() >= engine.load_end_frame() + 60 && engine.state_safe())
            state = engine.save_tick_state(TickForm::canonical);
    }
    check(!snapshot.empty() && !state.empty() && engine.online().player_cameras == 0, what + "stag0102 loaded with the shared camera");
    engine.set_online(OnlineRules{});
    holder.reset();
    Engine restored(data);
    restored.set_card_root(std::filesystem::temp_directory_path() / "dw4_tick_state_tests_cards");
    restored.restore(decode_snapshot(snapshot));
    if (!restored.held()) restored.traverse_scene();
    restored.set_split_identity(-1);
    restored.set_replay(true);
    for (const auto& pads : visit) host_step(restored, pads);
    const auto mine = restored.save_tick_state(TickForm::canonical);
    soft(mine == state, what + "the guest's state equals the host's" + (mine == state ? std::string() : ": it differs in " + first_differing_section(state, mine)));
    restored.set_online(OnlineRules{});
    std::cout << "stage change after a split (stag0101 -> stag0102): " << visit.size() << " steps; " << ms_since(t0) / 1000.0 << " s\n";
}

// The enemy shuffle's family lists are made at a stage's first wave. In
// stag0001 that comes after the load end, so a guest who joins over a
// checkpoint later never made them itself: every further wave brought the
// generator's own family there and the drawn one on the host. Both engines
// start one more wave after T and must have the same enemies in it.
void shuffled_wave_after_join(const std::filesystem::path& data) {
    const auto t0 = std::chrono::steady_clock::now();
    const std::string what = "shuffled wave after a join: ";
    Scenario sc{"stag0001", 2, {"p_agumon", "p_dorumon"}};
    const auto start_waves = [](Engine& engine, bool all) {
        for (const char* name : {"GENE-a00", "GENE-a01", "GENE-a02", "GENE-a03", "GENE-a04", "GENE-a05"}) {
            Packet packet;
            packet.strings.emplace_back(name);
            engine.messenger().send(engine, "GENERATER", std::nullopt, -1, "RESTART", packet);
            if (!all) return;
        }
    };
    const auto enemies = [](Engine& engine) {
        std::string text;
        for (const auto& wave : engine.get<GeneraterManager>()->waves()) {
            text += " " + wave.name + "(" + wave.enemy + "):";
            for (std::size_t i = 0; i < wave.members.size(); ++i) text += " " + wave.models[i] + "#" + std::to_string(wave.members[i]);
        }
        return text;
    };
    const auto swapped = [](Engine& engine) { return engine.get<GeneraterManager>()->shuffled_generators().size(); };
    std::unique_ptr<Engine> holder;
    Engine& host = start(holder, data, sc);
    constexpr randomizer::Run full{4242, randomizer::kRulesPlaces, randomizer::kPresetFull};
    host.cheats().randomizer = full.world();
    check(host.set_creation_run(full), what + "the host owns a Full Digimon");
    std::vector<std::uint8_t> snapshot, state;
    std::vector<std::array<PadSample, 4>> load, pads;
    std::uint64_t at = 0;
    for (int i = 0; i < 3000 && !host.load_end_frame(); ++i) {
        const auto now = sc.pads(host.frame());
        host_step(host, now);
        if (!snapshot.empty()) load.push_back(now);
        else if (host.stage_snapshot()) snapshot = host.snapshot_bytes(SnapshotForm::raw);
    }
    check(!snapshot.empty() && host.load_end_frame() != 0, what + "stag0001 reached its load end");
    check(host.get<GeneraterManager>()->shuffle_pool().empty(), what + "no wave before the load end (else the replayed load makes the lists)");
    start_waves(host, false);
    for (int i = 0; i < 1200 && state.empty(); ++i) {
        host.step(sc.pads(host.frame()));
        // (As the session takes it: after the step, before its traversal.)
        if (i >= 30 && host.state_safe() && swapped(host) != 0) {
            state = host.save_tick_state();
            at = host.frame();
        }
        if (!host.held()) host.traverse_scene();
    }
    check(!state.empty(), what + "a state-safe tick with a shuffled wave out");
    // (One online engine at a time: the host goes on first.)
    start_waves(host, true);
    std::vector<std::uint64_t> prints;
    for (int i = 0; i < 300; ++i) {
        pads.push_back(sc.pads(host.frame()));
        host_step(host, pads.back());
        prints.push_back(host.net_fingerprint());
    }
    const auto host_enemies = enemies(host);
    const auto host_swapped = swapped(host);
    check(host_swapped >= 3, what + "the host's later waves are shuffled (" + std::to_string(host_swapped) + ")");
    host.set_online(OnlineRules{});
    holder.reset();

    Engine guest(data);
    guest.set_card_root(std::filesystem::temp_directory_path() / "dw4_tick_state_tests_cards");
    guest.restore(decode_snapshot(snapshot));
    if (!guest.held()) guest.traverse_scene();
    guest.set_split_identity(0);
    guest.set_replay(true);
    for (const auto& now : load) host_step(guest, now);
    guest.set_replay(false);
    guest.apply_tick_state(state);
    check(guest.frame() == at, what + "the guest is at T");
    check(guest.cheats().randomizer == full.world() && guest.creation_run() == randomizer::Run{},
          what + "a normal guest inherits only the host's world");
    soft(guest.save_tick_state() == state, what + "the guest saves T's bytes");
    if (!guest.held()) guest.traverse_scene();
    start_waves(guest, true);
    std::size_t equal = 0;
    for (std::size_t i = 0; i < pads.size(); ++i) {
        host_step(guest, pads[i]);
        if (equal == i && guest.net_fingerprint() == prints[i]) ++equal;
    }
    const auto guest_enemies = enemies(guest);
    soft(swapped(guest) == host_swapped, what + std::to_string(swapped(guest)) + " shuffled waves at the guest, " + std::to_string(host_swapped) + " at the host");
    soft(guest_enemies == host_enemies, what + "other enemies at the guest:" + guest_enemies + " | host:" + host_enemies);
    soft(equal == prints.size(), what + "the fingerprints differ from step " + std::to_string(equal + 1) + " on");
    // Refuse another valid world, a character's start weapon, unknown flags
    // and a non-empty timed run. None may change the live rules.
    constexpr std::array<std::uint8_t, 9> marker{0x92, 0x10, 0, 0, 2, 25, 0, 0, 0};
    const auto at_run = std::search(state.begin(), state.end(), marker.begin(), marker.end());
    check(at_run != state.end() && state.end() - at_run >= 15, what + "the world alone is in the tick state");
    for (const int index : {0, 5, 6, 8, 11}) {
        auto bad = state;
        bad[std::size_t(at_run - state.begin()) + std::size_t(index)] = 1;
        bool refused = false;
        try {
            guest.apply_tick_state(bad);
        } catch (const TickStateError& error) {
            refused = error.section() == "engine";
        }
        check(refused && guest.cheats().randomizer == full.world() && guest.creation_run() == randomizer::Run{}, what + "invalid world rejected");
    }
    // A valid state for the same randomizer cannot cross a difficulty boundary.
    guest.get<GameSystem>()->difficulty = 3;
    bool wrong_difficulty = false;
    try {
        guest.apply_tick_state(state);
    } catch (const TickStateError& error) {
        wrong_difficulty = error.section() == "system";
    }
    check(wrong_difficulty && guest.get<GameSystem>()->difficulty == 3, what + "checkpoint cannot downgrade Ultimate");
    guest.set_online(OnlineRules{});
    std::cout << "shuffled wave after a join (stag0001):" << host_enemies << "; " << equal << " of " << prints.size() << " steps equal; "
              << ms_since(t0) / 1000.0 << " s\n";
}

// `set`: one of the test's own scenarios, which must not lose their states unseen (program_lead).
void run(const std::filesystem::path& data, Scenario sc, bool set) {
    const auto t0 = std::chrono::steady_clock::now();
    for (auto& c : sc.stage) c = char(std::tolower(static_cast<unsigned char>(c))); // the engine's stage names
    const auto straight = run_straight(data, sc);
    check(straight.load_end != 0, sc.stage + ": the visit reached its load end");
    Trials t;
    std::vector<Kept> kept;
    if (sc.dump_to) std::cout << "  kept " << straight.states.size() << " straight states for diagnosis" << std::endl;
    run_trials(data, sc, straight, t, kept);
    for (const auto& state : kept) run_rebuild(data, sc, straight, state, t);
    if (set && sc.stage == "stag0101" && sc.event == BonusRates{}) {
        int lost = 0;
        for (const auto& state : kept)
            if (state.motion && !run_rebuild(data, sc, straight, state, t, false)) ++lost;
        soft(lost > 0, sc.stage + ": without the traversal of T a rebuild goes another way");
    }
    run_classic(data, sc, straight);
    std::cout << sc.stage << " x" << sc.players << (sc.event != BonusRates{} ? ", an event" : "") << ": load end " << straight.load_end << ", " << t.saved << " states (" << t.idempotent
              << " idempotent), " << t.trials << " trials (" << t.passed << " equal, " << t.skipped << " with a node made), " << t.rebuilds
              << " rebuilds; max " << t.bytes / 1024 << " KB, save " << (t.saved ? t.save_ms / t.saved : 0) << " ms, hash "
              << (t.saved ? t.hash_ms / t.saved : 0) << " ms, apply " << (t.saved ? t.apply_ms / t.saved : 0) << " ms; "
              << ms_since(t0) / 1000.0 << " s\n";
    for (const auto& [why, n] : t.unsafe) std::cout << "  unsafe ticks: " << why << " " << n << '\n';
    soft(t.saved > 0, sc.stage + ": states were taken");
    if (!set) return;
    soft(t.saved >= 40, sc.stage + ": most of the run is state-safe (" + std::to_string(t.saved) + " states)");
    soft(std::count_if(kept.begin(), kept.end(), [](const Kept& state) { return state.motion; }) == 2,
         sc.stage + ": two rebuilds from a step that started a motion");
    if (sc.menu_at) soft(t.unsafe.contains("window program"), sc.stage + ": the member's own window was open");
}

} // namespace

int main(int argc, char** argv) {
    try {
        hash_vectors();
        refusals();
        std::string data = argc > 1 ? argv[1] : "";
        if (data.empty())
            if (const char* env = std::getenv("DW4_TEST_DATA")) data = env;
        if (!data.empty() && std::filesystem::exists(data)) {
            std::vector<Scenario> set;
            const bool randomizer_only = argc == 3 && std::string_view(argv[2]) == "--randomizer";
            if (argc > 5) {
                Scenario sc;
                sc.stage = argv[2];
                sc.players = std::atoi(argv[3]);
                sc.steps = std::uint64_t(std::atoll(argv[4]));
                sc.every = std::uint64_t(std::atoll(argv[5]));
                sc.species = {"p_agumon", "p_dorumon", "p_vmon", "p_girumon"};
                if (argc > 6) sc.menu_at = std::uint64_t(std::atoll(argv[6]));
                if (argc > 8) {
                    sc.dump_from = std::uint64_t(std::atoll(argv[7]));
                    sc.dump_to = std::uint64_t(std::atoll(argv[8]));
                }
                if (argc > 9) sc.join_at = std::uint64_t(std::atoll(argv[9]));
                set.push_back(sc);
            } else if (!randomizer_only) {
                // (stage, players, species, steps, trial spacing, own window at, dump range, join at)
                set.push_back({"stag0101", 2, {"p_agumon", "p_dorumon"}, 3000, 61, 0, 0, 0, 1200});
                set.push_back({"dng101b1", 2, {"p_agumon", "p_vmon"}, 4000, 61, 700});
                // Under an online event: finds that draw more, Bits and X-Data at a rate, more EXP; the guest
                // plays lowered (the level sync) once that EXP takes him over the host's level.
                set.push_back({.stage = "stag0101", .species = {"p_agumon", "p_vmon"}, .steps = 3000, .every = 61,
                               .event = {.exp = 300, .bits = 200, .drop = 1000, .xdata = 250, .color = {4000, 3000, 2000}, .mods = 8000, .mods_min = 2, .party = 50,
                                         .flags = BonusRates::weapons | BonusRates::armor},
                               .order = {2, 2, 0, GuestLevel::gear_for_all}});
                // (The rebuild of 3405, 3033 of the engine: Dorumon's hit script runs 15 steps later, a chunk
                // Girumon's shares and compiled first, at the join; lane jready's review.)
                set.push_back({"stag0102", 3, {"p_agumon", "p_dorumon", "p_vmon"}, 4000, 61, 1600, 0, 0, 900, 3400});
                set.push_back({"stagBS02", 4, {"p_agumon", "p_dorumon", "p_vmon", "p_girumon"}, 3000, 61});
                // Round J's review (STATEHASH runs in every field stage, not only these): a dungeon's boss
                // floor, a boss stage and a quest's boss floor (its kill writes a context flag).
                set.push_back({"dng102b3", 2, {"p_agumon", "p_vmon"}, 3000, 61});
                set.push_back({"stagBS01", 2, {"p_dorumon", "p_girumon"}, 3000, 61});
                set.push_back({"dngq1b2e", 2, {"p_agumon", "p_dorumon"}, 3000, 61});
            }
            if (argc <= 5 && !randomizer_only) stage_change_restore(data);
            if (argc <= 5 && !randomizer_only) split_then_stage_change(data);
            if (argc <= 5) shuffled_wave_after_join(data);
            for (const auto& sc : set) run(data, sc, argc <= 5);
        } else {
            std::cout << "tick state scenarios skipped (no game data: DW4_TEST_DATA)\n";
        }
        std::cout << checks << " tick state checks, " << failures << " failures\n";
        return failures ? 1 : 0;
    } catch (const std::exception& error) {
        std::cerr << "Tick state test failure: " << error.what() << '\n';
        return 1;
    }
}
