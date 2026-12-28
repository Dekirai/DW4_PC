// Release 0.3.0, the level sync in lockstep (online.hpp, GuestLevel;
// online_level.cpp): the relay's order, the caps of the four slots, and what
// carries them from one engine to the next.
//
// Without game data: whom an order means, both positions of the switch for
// the item caps, a step that must not change a slot yet, going offline, the
// barrier and a fork.
//
// With the game data (argument 1, the CMake cache value DW4_TEST_DATA) every
// case below runs three times with the same pads and events: the host's
// engine; one restored from the host's load snapshot (a member that joins by
// the log); one that takes the host's tick state in the middle (a checkpoint
// join, a resync). The net fingerprint must be equal after every step, the
// canonical tick state every 30 steps. The scripts only play; what must come
// out is read from the host's track afterwards, and two rules are checked
// after every step of every engine: a slot nothing holds back follows the
// order in that step, and its HP keep their share.
//  - from_the_start: four players, margin 0 and margin 10
//  - joins: the order in the JOIN's tick, 20 ticks ahead, a JOIN a shared
//    scene holds back
//  - host_level_up: the guest fights, has a window open, lies defeated, is in
//    a scene of his own or in a shared one
//  - fork: the host goes, another player takes his slot, he comes back
//  - levels: the guest passes the cap, the host catches up, staff changes both
//  - way_home: the own values are back, with the same share
//  - host_out: a host alone in his copy is never lowered by his old order
//  - failed_join: the rules of the BARRIER_OK that ends it, then a second
//    member; once with an order, once with event rates
//  - hits: compare the ceiling with and without the host in this stage
// Argument 2 names one case, for development.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/level_sync.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/engine/online_membership.hpp"
#include "dw4/engine/tick_state.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::PadSample;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

constexpr std::uint8_t kGear = GuestLevel::gear_for_all, kNobody = GuestLevel::no_slot;
// The main case: a host of level 30 in slot 0, the margin of 10 percent, the
// item caps for every guest. And what it asks for a slot.
constexpr GuestLevel kMain{33, 30, 0, kGear};
constexpr LevelCap kMainCap{33, 30}, kFree{};

GameSystem::PlayerSlot plain_player(const char* digimon, int level) {
    GameSystem::PlayerSlot p;
    p.joined = true;
    p.digimon = digimon;
    p.stats.ready = true;
    p.stats.level = level;
    return p;
}

LevelCap cap_of(const GameSystem::PlayerSlot& p) { return {p.stats.level_cap, p.stats.grade_cap}; }

std::string text_of(LevelCap cap) { return std::to_string(cap.cap) + "/" + std::to_string(cap.grade); }

// ---------------------------------------------------------------------------
// Without data
// ---------------------------------------------------------------------------
void whom_an_order_means() {
    check(GuestLevel{}.valid() && GuestLevel{}.none() && kMain.valid(), "none and an order");
    check(OnlineRules{}.guest_level.none(), "the rules start without one");
    Engine engine{dw4::MountedResources{}};
    auto* sys = engine.get<GameSystem>();
    sys->players[0] = plain_player("p_agumon", 30);
    sys->players[1] = plain_player("p_dorumon", 300);
    sys->players[2] = plain_player("p_vmon", 20);
    sys->players[3] = plain_player("p_girumon", 33);
    engine.set_guest_level(kMain);
    check(engine.online().guest_level.none() && engine.wanted_level_cap(1) == kFree, "offline there is no order");
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0111;
    rules.guest_level = kMain;
    engine.set_online(rules);
    const auto wanted = [&](LevelCap s0, LevelCap s1, LevelCap s2, LevelCap s3, const std::string& what) {
        const LevelCap expected[] = {s0, s1, s2, s3};
        for (int s = 0; s < 4; ++s)
            check(engine.wanted_level_cap(s) == expected[s],
                  what + ": slot " + std::to_string(s) + " wants " + text_of(engine.wanted_level_cap(s)) + ", not " + text_of(expected[s]));
    };
    wanted(kFree, kMainCap, kMainCap, kFree, "the item caps for every guest");
    engine.set_guest_level({33, 30, 0, 0});
    wanted(kFree, kMainCap, kFree, kFree, "only above the cap");
    // At the cap is not above it.
    rules.present = 0b1111;
    rules.guest_level = {33, 30, 0, 0};
    engine.set_online(rules);
    wanted(kFree, kMainCap, kFree, kFree, "a guest at the cap");
    engine.set_guest_level({32, 30, 0, 0});
    wanted(kFree, {32, 30}, kFree, {32, 30}, "one level above it");
    // The host elsewhere: slot 0 is a guest like the others.
    engine.set_guest_level(kMain.exempting(kNobody));
    wanted(kMainCap, kMainCap, kMainCap, kMainCap, "no exempt slot");
    engine.set_guest_level(kMain.exempting(2));
    wanted(kMainCap, kMainCap, kFree, kMainCap, "the host in slot 2");
    check(engine.wanted_level_cap(-1) == kFree && engine.wanted_level_cap(4) == kFree, "no such slot");
    for (const auto& bad : {GuestLevel{33, 34, 0, 0}, GuestLevel{1000, 30, 0, 0}, GuestLevel{33, 30, 7, 0}, GuestLevel{33, 30, 0, 4}}) {
        engine.set_guest_level(kMain);
        engine.set_guest_level(bad);
        check(engine.online().guest_level.none(), "an invalid order is none");
        wanted(kFree, kFree, kFree, kFree, "none");
    }
    // An order is no change yet: without a stage nothing is staff-safe.
    engine.set_guest_level(kMain);
    std::array<PadSample, 4> pads{};
    for (int i = 0; i < 5; ++i) engine.step(pads);
    for (const auto& p : sys->players) check(cap_of(p) == kFree, "no stage: the slots wait");
    engine.set_online(OnlineRules{});
}

// Going offline ends it, also without tables: the stored maxima must do.
void going_offline() {
    Engine engine{dw4::MountedResources{}};
    auto* sys = engine.get<GameSystem>();
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0111;
    rules.guest_level = kMain;
    engine.set_online(rules);
    for (int s = 0; s < 3; ++s) {
        // (As GameSystem::set_level_cap leaves a lowered slot.)
        auto& p = sys->players[std::size_t(s)];
        p = plain_player("p_dorumon", 300);
        p.stats.level_cap = 33;
        p.stats.grade_cap = 30;
        p.max_hp = 2713;
        p.max_mp = 120;
        p.stats.real_max_hp = 54071;
        p.stats.real_max_mp = 900;
        p.wazalist = {11, 20};
        p.real_wazalist = {14, 23};
    }
    sys->players[0].hp = 2713, sys->players[0].mp = 120;
    sys->players[1].hp = 1004, sys->players[1].mp = 44;
    sys->players[2].hp = 0, sys->players[2].mp = 0;
    engine.set_online(OnlineRules{});
    for (int s = 0; s < 3; ++s) {
        const auto& p = sys->players[std::size_t(s)];
        check(cap_of(p) == kFree && p.max_hp == 54071 && p.max_mp == 900 && p.wazalist == p.real_wazalist, "offline: the own maxima and techniques");
    }
    check(sys->players[0].hp == 54071 && sys->players[0].mp == 900, "full stays full");
    check(sys->players[1].hp == 20010 && sys->players[1].mp == 330, "37 percent stay 37 percent");
    check(sys->players[2].hp == 0, "a defeated player stays defeated");
}

// A barrier brings the next visit's order; the slots keep the scale they are
// in until the stage's GENERATE. A fork keeps the order.
void barrier_and_fork() {
    std::array<PadSample, 4> pads{};
    const auto lowered = [](const char* digimon) {
        auto p = plain_player(digimon, 300);
        p.stats.level_cap = 33;
        p.stats.grade_cap = 30;
        p.stats.real_max_hp = 54071;
        return p;
    };
    const auto cross = [&](Engine& engine, const BarrierResult& barrier, const char* stage) {
        engine.request_stage(stage);
        engine.set_barrier(barrier);
        for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
        check(!engine.barrier_set(), "the barrier applied");
    };
    {
        Engine engine{dw4::MountedResources{}};
        auto* sys = engine.get<GameSystem>();
        sys->players[0] = plain_player("p_agumon", 30);
        sys->players[1] = lowered("p_dorumon");
        OnlineRules rules;
        rules.enabled = true;
        rules.present = 0b0011;
        rules.guest_level = kMain;
        engine.set_online(rules);
        // A new visit: the two change slots, a third comes from another one.
        BarrierResult next;
        next.decision = Decision::new_instance;
        next.slot_map = {1, 0, -1, -1};
        PlayerCarry carry;
        carry.slot = lowered("p_vmon");
        carry.slot.stats.level_cap = 11;
        carry.slot.stats.grade_cap = 10;
        next.co_arrivals.push_back({2, carry});
        next.rules.enabled = true;
        next.rules.guest_level = {34, 31, 1, kGear};
        cross(engine, next, "stagxx01");
        check(engine.online().guest_level == GuestLevel{34, 31, 1, kGear}, "the barrier's order runs");
        check(cap_of(sys->players[0]) == kMainCap && cap_of(sys->players[1]) == kFree && cap_of(sys->players[2]) == LevelCap{11, 10},
              "every player came with the scale his values are in");
        check(engine.wanted_level_cap(0) == LevelCap{34, 31} && engine.wanted_level_cap(1) == kFree && engine.wanted_level_cap(2) == LevelCap{34, 31},
              "and with the new one to take");
        // The fork: the host goes home, the order stays with the group.
        engine.set_split_identity(0);
        check(!engine.online_home(0b0010) && engine.online().present == 0b0101, "the host's fork");
        check(engine.online().guest_level == GuestLevel{34, 31, 1, kGear} && engine.wanted_level_cap(0) == LevelCap{34, 31} &&
                  engine.wanted_level_cap(1) == kFree,
              "the order stays, the empty slot wants nothing");
        // A barrier whose rules name none, then a damaged one.
        BarrierResult home;
        home.decision = Decision::dissolve;
        home.own_slot = 2;
        home.rules.enabled = true;
        cross(engine, home, "stagml11");
        check(engine.online().guest_level.none() && engine.online().present == 0b0001 && engine.wanted_level_cap(0) == kFree,
              "the way home names no order");
        check(cap_of(sys->players[0]) == LevelCap{11, 10}, "the scale until the hub's GENERATE is still the old one");
        engine.set_online(OnlineRules{});
        check(cap_of(sys->players[0]) == kFree, "offline: gone");
    }
}

// ---------------------------------------------------------------------------
// With the game data
// ---------------------------------------------------------------------------
std::filesystem::path card_root() { return std::filesystem::temp_directory_path() / "dw4_online_level_tests_cards"; }

// Ready characters by form (the four rookies) and level, each with a strong
// weapon, Core, Board, Mods and X-Data boosts: from one engine that made four
// players in stag0101.
constexpr const char* kForms[] = {"p_agumon", "p_dorumon", "p_vmon", "p_girumon"};
std::map<std::pair<int, int>, PlayerCarry> g_characters;

const PlayerCarry& character(int form, int level) {
    const auto it = g_characters.find({form, level});
    if (it == g_characters.end()) throw std::logic_error("no such test character");
    return it->second;
}

void make_characters(const std::filesystem::path& data) {
    Engine engine(data);
    engine.set_card_root(card_root());
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    for (int s = 0; s < 4; ++s) {
        sys->players[std::size_t(s)].joined = true;
        sys->players[std::size_t(s)].digimon = kForms[s];
    }
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b1111;
    engine.set_online(rules);
    engine.request_stage("stag0101");
    std::array<PadSample, 4> pads{};
    for (auto& pad : pads) pad.connected = true;
    const auto ready = [&] {
        for (int s = 0; s < 4; ++s)
            if (!engine.staff_safe(s, true)) return false;
        return true;
    };
    for (int i = 0; i < 3000 && !ready(); ++i) {
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
    }
    check(ready(), "four new players in stag0101");
    for (int form = 0; form < 4; ++form)
        for (const int level : {9, 10, 20, 30, 33, 34, 60, 300, 999}) {
            auto& p = sys->players[std::size_t(form)];
            const auto before = p;
            p.stats.level = level;
            p.stats.exp = GameSystem::level_start_exp(level);
            p.stats.skill.fill(GameSystem::skill_limit(level));
            p.upcnt.fill(level > 33 ? 500 : 0);
            if (level > 33 && !p.devices.empty()) {
                p.devices[0].value = 500;
                p.devices[0].rank = 5;
                const auto add = [&](ItemDevice device) {
                    device.flag = true;
                    p.devices.push_back(device);
                    return int(p.devices.size()) - 1;
                };
                p.main_slot[0] = add({1, 8, true, 0, 500});  // the last Core of its line
                p.sub_slot[0] = add({2, 2, true, 0, 500});   // the last Board of its line
                for (auto& pocket : p.power_pocket) pocket = add({3, 14, true, 0, 0}); // a Mod no shop sells
            }
            sys->store_species(form);
            sys->prepare_player(engine, form);
            p.hp = p.max_hp;
            p.mp = p.max_mp;
            check(p.stats.level == level && p.stats.level_cap == 0 && p.stats.real_max_hp == p.max_hp && p.max_hp > 1, "a test character");
            g_characters[{form, level}] = engine.carry_player(form);
            p = before;
        }
    engine.set_online(OnlineRules{});
}

// One slot after a step.
struct Track {
    bool here{};       // present, its model generated
    bool safe{};       // before the step: nothing held a change back
    LevelCap cap;
    int level{}, hp{}, max_hp{}, real_max_hp{}, model_hp = -1, model_max_hp = -1;
    int hud_level = -1, hud_hp = -1; // the numbers the HUD's RAMs hold (-1 none)
};

struct Run {
    std::uint64_t start{}, load_end{};
    std::vector<std::uint8_t> load_bytes;
    std::map<std::uint64_t, std::uint64_t> fingerprints, hashes;
    std::map<std::uint64_t, std::vector<std::uint8_t>> states; // canonical, a few, for the sections of a difference
    std::map<std::uint64_t, std::vector<std::uint8_t>> raw;    // Case::rebuilds
    std::map<std::uint64_t, std::array<Track, 4>> track;
    std::map<std::string, std::uint64_t> at;     // the frames of the events that waited for something (the host's)
    std::map<std::string, std::int64_t> seen;    // what a script saw, by name
    std::vector<std::string> caps;               // the log line of every change
    bool host{};
};

struct Case {
    std::string name;
    std::uint8_t present = 0b0011;
    std::array<int, 4> levels{};      // of the slots present at the start (form = slot)
    GuestLevel order = kMain;         // from the start
    std::uint64_t end = 1300;
    std::uint8_t walkers = 0;         // the slots that walk and attack; the others stand
    void (*play)(Engine&, std::uint64_t, std::array<PadSample, 4>&, Run&) = nullptr;
    void (*verify)(const Run&) = nullptr;
    std::vector<std::uint64_t> rebuilds; // a tick state from the first state-safe frame at or after these
    int identity = 0;
    int difficulty = 0;
};

// tick_state_tests' pads: a walk with attacks and jumps.
PadSample walk(std::uint64_t frame, int slot) {
    PadSample p;
    p.connected = true;
    const std::uint64_t phase = (frame / std::uint64_t(150 + 40 * slot) + std::uint64_t(slot)) % 8;
    static const int dirs[8][2] = {{0, 60}, {42, 42}, {60, 0}, {42, -42}, {0, -60}, {-42, -42}, {-60, 0}, {-42, 42}};
    if ((frame / 90) % 5 != 4) {
        p.left.x = float(dirs[phase][0]) / 74.0f;
        p.left.y = float(dirs[phase][1]) / 74.0f;
    }
    if ((frame + std::uint64_t(slot) * 11) % 37 < 2) p.buttons |= dw4::pad_button::a;
    if ((frame + std::uint64_t(slot) * 13) % 401 < 2) p.buttons |= dw4::pad_button::b;
    return p;
}

// stag0101's entrance scene is a shared one. After the original's slow load it
// ended at step 1018 to 1061, by the number of players; online every stage loads
// fast. The scripts and what is asked of them count from here.
constexpr std::uint64_t kEntrance = 240;

bool pressed(std::uint64_t frame, std::uint64_t at) { return frame >= at && frame < at + 3; }

// An event that waits for the engine: the host takes the first frame from
// `earliest` on that allows it, the other engines its frame (the relay's tick).
bool event(Run& r, const char* name, std::uint64_t frame, std::uint64_t earliest, bool allowed) {
    const auto it = r.at.find(name);
    if (!r.host) return it != r.at.end() && it->second == frame;
    if (it != r.at.end() || frame < earliest || !allowed) return false;
    r.at[name] = frame;
    return true;
}

int hud_number(Engine& engine, const char* name, int slot) {
    const Messenger::PortOnly port_only(engine.messenger());
    Packet packet;
    engine.messenger().send(engine, "NUMBERCTRL", std::string_view(name), slot, "GETVALUE", packet);
    return packet.ints.empty() ? -1 : packet.ints[0];
}

void step_once(Engine& engine, const Case& c, Run& r) {
    std::array<PadSample, 4> pads{};
    const auto frame = engine.frame();
    for (int s = 0; s < 4; ++s) {
        if (!(engine.online().present & (1u << s))) continue;
        pads[std::size_t(s)] = (c.walkers & (1u << s)) ? walk(frame, s) : PadSample{};
        pads[std::size_t(s)].connected = true;
    }
    if (c.play && frame >= kEntrance) c.play(engine, frame - kEntrance, pads, r);
    auto* sys = engine.get<GameSystem>();
    const auto before = sys->players;
    const auto present = engine.online().present;
    const auto stage = engine.stage_name();
    const bool staff_waits = !engine.online().staff.pending.empty();
    std::array<LevelCap, 4> wanted;
    std::array<bool, 4> safe{};
    for (int s = 0; s < 4; ++s) {
        wanted[std::size_t(s)] = engine.wanted_level_cap(s);
        safe[std::size_t(s)] = engine.staff_safe(s, true);
    }
    engine.step(pads);
    const auto now = engine.frame();
    // (Between the step and its traversal, as the session takes it: SEAMLESS.md 6.13.2.)
    if (r.host && engine.load_end_frame() && now > engine.load_end_frame() && r.raw.size() < c.rebuilds.size() && now >= c.rebuilds[r.raw.size()] &&
        engine.state_safe())
        r.raw[now] = engine.save_tick_state();
    if (!engine.held()) engine.traverse_scene();
    (void)engine.take_staff_results();
    r.fingerprints[now] = engine.net_fingerprint();
    const bool same_visit = stage == engine.stage_name() && !engine.pending_stage() && engine.load_end_frame() != 0 && engine.load_end_frame() < now;
    auto& track = r.track[now];
    const auto* models = engine.get<ModelCtrlManager>();
    for (int s = 0; s < 4; ++s) {
        const auto i = std::size_t(s);
        const auto& p = sys->players[i];
        const auto* ram = models->player(s);
        auto& t = track[i];
        t.here = (engine.online().present & (1u << s)) && ram && ram->generated;
        t.safe = safe[i];
        t.cap = cap_of(p);
        t.level = p.stats.level;
        t.hp = p.hp;
        t.max_hp = p.max_hp;
        t.real_max_hp = p.stats.real_max_hp;
        if (t.here) {
            t.model_hp = ram->hp;
            t.model_max_hp = ram->max_hp;
            t.hud_level = hud_number(engine, "lvnm", s);
            t.hud_hp = hud_number(engine, "hpnm", s);
        }
        const auto was = cap_of(before[i]);
        const std::string where = c.name + ": slot " + std::to_string(s) + " at " + std::to_string(now) + ": " + text_of(was) + " -> " + text_of(t.cap);
        if (!(t.cap == was)) {
            const auto& log = engine.log_lines();
            const std::string mark = "level cap slot=" + std::to_string(s) + " ";
            const auto line = std::find_if(log.rbegin(), log.rend(), [&](const std::string& text) { return text.starts_with(mark); });
            const bool written = line != log.rend() && line->starts_with(mark + text_of(t.cap) + " ");
            // (A barrier gives the slot to another player with his own scale: no change of a scale.)
            if (written || stage == engine.stage_name())
                r.caps.push_back("[" + std::to_string(now) + "] " + (written ? *line : where + " without a log line"));
        }
        if (!same_visit || !(present & (1u << s)) || !(engine.online().present & (1u << s))) continue;
        // The first rule: nothing holds it back, so the slot follows in this
        // step (a level that changed in the step counts from the next one).
        const auto wants_now = engine.wanted_level_cap(s);
        if (safe[i]) check(t.cap == wanted[i] || t.cap == wants_now, where + ", but " + text_of(wanted[i]) + " was asked for");
        else check(t.cap == was || t.cap == wanted[i] || t.cap == wants_now, where + " while the change had to wait");
        // The second: the share of the HP. (Before the step's fights, so a
        // blow in the same step can only take from it.)
        if (safe[i] && !(t.cap == was) && !staff_waits && before[i].stats.level == p.stats.level) {
            const int share = rescaled(before[i].hp, before[i].max_hp, p.max_hp, 1);
            check(p.hp > 0 ? p.hp <= share : true, where + ": more HP than the share");
            if (!(c.walkers & (1u << s))) {
                check(p.hp == share, where + ": the share of the HP, " + std::to_string(p.hp) + " instead of " + std::to_string(share));
                check(p.stats.exp == before[i].stats.exp && p.stats.skill == before[i].stats.skill && p.upcnt == before[i].upcnt &&
                          std::equal(p.devices.begin(), p.devices.end(), before[i].devices.begin(), before[i].devices.end(),
                                     [](const ItemDevice& a, const ItemDevice& b) { return a.pack() == b.pack(); }),
                      where + ": level, EXP, skills, boosts and items stay his own");
            }
        }
    }
    if (now % 30 == 0 && engine.state_safe()) {
        r.hashes[now] = engine.tick_state_hash();
        if (now % 90 == 0) r.states[now] = engine.save_tick_state(TickForm::canonical);
    }
    if (!r.load_end) r.load_end = engine.load_end_frame();
}

Run host_run(const std::filesystem::path& data, const Case& c) {
    Run r;
    r.host = true;
    Engine engine(data);
    engine.set_card_root(card_root());
    // (A session's common sound banks before the stage's, as a restored engine has them: online_tests' cross_online.)
    if (auto* sound = engine.get<SoundManager>()) (void)sound->missing_cues(engine, {});
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    sys->difficulty = c.difficulty;
    for (int s = 0; s < 4; ++s) {
        sys->players[std::size_t(s)].joined = false;
        if (c.present & (1u << s)) sys->players[std::size_t(s)] = character(s, c.levels[std::size_t(s)]).slot;
    }
    OnlineRules rules;
    rules.enabled = true;
    rules.present = c.present;
    rules.guest_level = c.order;
    engine.set_online(rules);
    engine.set_split_identity(c.identity);
    engine.request_stage("stag0101");
    while (engine.frame() < c.end) {
        step_once(engine, c, r);
        if (!r.start && engine.stage_name() == "stag0101" && engine.stage_snapshot()) {
            r.start = engine.frame();
            r.load_bytes = engine.snapshot_bytes(SnapshotForm::raw);
        }
    }
    engine.set_online(OnlineRules{});
    check(r.start != 0 && !r.load_bytes.empty() && r.load_end > r.start, c.name + ": the host's load snapshot and load end");
    check(r.raw.size() == c.rebuilds.size(), c.name + ": a tick state for every rebuild");
    return r;
}

// A member that starts from the load snapshot and gets every event of the log.
// `upload`: the snapshot it hands to the next one.
Run restored_run(const std::filesystem::path& data, const Case& c, const Run& host, std::vector<std::uint8_t>* upload = nullptr) {
    Run r;
    r.at = host.at;
    Engine engine(data);
    engine.set_card_root(card_root());
    engine.restore(decode_snapshot(host.load_bytes));
    if (!engine.held()) engine.traverse_scene();
    engine.set_split_identity(c.identity);
    r.start = engine.frame();
    if (upload) *upload = engine.snapshot_bytes(SnapshotForm::raw);
    while (engine.frame() < c.end) step_once(engine, c, r);
    engine.set_online(OnlineRules{});
    return r;
}

// A member that joins by a checkpoint, or one that is repaired: the load, then
// the tick state of frame `at`, then the rest of the log.
Run rebuilt_run(const std::filesystem::path& data, const Case& c, const Run& host, std::uint64_t at, const std::vector<std::uint8_t>& bytes) {
    Run r;
    r.at = host.at;
    Engine engine(data);
    engine.set_card_root(card_root());
    engine.restore(decode_snapshot(host.load_bytes));
    if (!engine.held()) engine.traverse_scene();
    engine.set_split_identity(c.identity);
    engine.set_replay(true);
    while (engine.frame() < host.load_end) step_once(engine, c, r);
    engine.set_replay(false);
    try {
        engine.apply_tick_state(bytes);
    } catch (const TickStateError& e) {
        throw std::runtime_error(c.name + ": the tick state of " + std::to_string(at) + " in " + e.section() + ": " + e.what());
    }
    check(engine.frame() == at && engine.save_tick_state() == bytes, c.name + ": the rebuilt engine is at " + std::to_string(at));
    if (!engine.held()) engine.traverse_scene();
    r.start = at;
    const auto slots = engine.get<GameSystem>()->players;
    const auto& then = host.track.at(at);
    for (std::size_t s = 0; s < 4; ++s)
        check(cap_of(slots[s]) == then[s].cap && slots[s].stats.real_max_hp == then[s].real_max_hp, c.name + ": the tick state holds every slot's scale");
    while (engine.frame() < c.end) step_once(engine, c, r);
    engine.set_online(OnlineRules{});
    return r;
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

void same_runs(const std::string& what, const Run& a, const Run& b, std::size_t min_steps, std::size_t min_hashes) {
    std::size_t compared = 0, hashes = 0;
    std::string differs;
    for (const auto& [frame, fingerprint] : b.fingerprints) {
        const auto it = a.fingerprints.find(frame);
        if (it == a.fingerprints.end() || frame < b.start) continue;
        ++compared;
        if (it->second != fingerprint && differs.empty()) differs = "the net fingerprint at " + std::to_string(frame);
    }
    for (const auto& [frame, hash] : b.hashes) {
        const auto it = a.hashes.find(frame);
        if (it == a.hashes.end() || frame < b.start) continue;
        ++hashes;
        if (it->second == hash || !differs.empty()) continue;
        differs = "the tick state at " + std::to_string(frame);
        const auto sa = a.states.find(frame), sb = b.states.find(frame);
        if (sa != a.states.end() && sb != b.states.end())
            for (const auto& name : differing_sections(sa->second, sb->second)) differs += ' ' + name;
    }
    std::cout << "    " << what << ": " << compared << " steps, " << hashes << " tick states\n";
    check(differs.empty(), what + " differs: " + differs);
    check(compared >= min_steps && hashes >= min_hashes, what + ": too little compared");
}

// What a player sees: two steps after the last change of his level, his cap or
// his HP the HUD shows the level and the HP he plays with, and the model has them.
void hud_shows(const std::string& name, const Run& r) {
    std::size_t seen = 0;
    for (const auto& [frame, now] : r.track) {
        const auto one = r.track.find(frame - 1), two = r.track.find(frame - 2);
        if (one == r.track.end() || two == r.track.end()) continue;
        for (std::size_t s = 0; s < 4; ++s) {
            const auto &a = now[s], &b = one->second[s], &c = two->second[s];
            if (!a.here || !b.here || !c.here || !a.safe || !b.safe || !c.safe) continue;
            if (!(a.cap == b.cap) || !(b.cap == c.cap) || a.level != b.level || b.level != c.level || a.hp != b.hp || b.hp != c.hp) continue;
            const std::string where = name + ": slot " + std::to_string(s) + " at " + std::to_string(frame);
            check(a.model_hp == a.hp && a.model_max_hp == a.max_hp, where + ": the model's HP");
            if (a.hud_level < 0 || a.hud_hp < 0) continue;
            ++seen;
            const int shown = a.cap.cap > 0 ? std::min(a.level, a.cap.cap) : a.level;
            check(a.hud_level == shown, where + ": the HUD shows level " + std::to_string(a.hud_level) + ", he plays at " + std::to_string(shown));
            // (The number has a maximum of its own.)
            check(a.hud_hp == a.hp || a.hp > 9999, where + ": the HUD shows " + std::to_string(a.hud_hp) + " HP of " + std::to_string(a.hp));
        }
    }
    check(seen > 100, name + ": the HUD's numbers were there");
}

const Track& at(const Run& r, std::uint64_t frame, int slot) {
    const auto it = r.track.find(frame + kEntrance);
    if (it == r.track.end()) throw std::runtime_error("no track at " + std::to_string(frame));
    return it->second[std::size_t(slot)];
}

std::uint64_t event_at(const Run& r, const char* name) {
    const auto it = r.at.find(name);
    check(it != r.at.end(), std::string("the event ") + name + " happened");
    return it->second;
}

std::int64_t seen(const Run& r, const char* name) {
    const auto it = r.seen.find(name);
    return it == r.seen.end() ? -999 : it->second;
}

void has_cap(const Run& r, std::uint64_t frame, int slot, LevelCap cap, const std::string& what) {
    const auto& t = at(r, frame, slot);
    check(t.here && t.cap == cap, what + ": slot " + std::to_string(slot) + " at " + std::to_string(frame) + " has " + text_of(t.cap) + ", not " + text_of(cap));
}

// The slot's cap in every step in which it has a model, from `from` on.
void always_cap(const Run& r, std::uint64_t from, int slot, LevelCap cap, const std::string& what) {
    std::size_t steps = 0;
    for (const auto& [frame, tracks] : r.track) {
        if (frame < from + kEntrance || !tracks[std::size_t(slot)].here) continue;
        ++steps;
        has_cap(r, frame - kEntrance, slot, cap, what);
    }
    check(steps > 100, what + ": slot " + std::to_string(slot) + " was there");
}

// A walking slot may be in a talk of his own when an order comes: from the
// first step on that nothing holds back he has the cap.
void follows(const Run& r, std::uint64_t from, std::uint64_t to, int slot, LevelCap cap, const std::string& what) {
    std::size_t steps = 0;
    for (std::uint64_t f = from; f <= to; ++f)
        if (steps != 0 || at(r, f, slot).safe) {
            ++steps;
            has_cap(r, f, slot, cap, what);
        }
    check(steps != 0, what + ": slot " + std::to_string(slot) + " was free once");
}

// --- from_the_start --------------------------------------------------------
void verify_margin_0(const Run& r) {
    always_cap(r, 0, 0, kFree, "margin 0, the host of level 10");
    always_cap(r, 0, 1, kFree, "a guest of level 9");
    always_cap(r, 0, 2, {10, 10}, "a guest of level 60, from his first step");
    always_cap(r, 0, 3, {10, 10}, "a guest of level 999, from his first step");
    check(at(r, 1000, 3).max_hp < at(r, 1000, 3).real_max_hp, "a small bar");
}
void verify_margin_10(const Run& r) {
    always_cap(r, 0, 0, kFree, "margin 10, the host of level 30");
    for (int s = 1; s < 4; ++s) always_cap(r, 0, s, kMainCap, "the item caps for every guest");
    check(at(r, 1000, 1).max_hp == at(r, 1000, 1).real_max_hp, "a guest of level 20 without boosts keeps his HP");
    check(at(r, 1000, 2).level == 34 && at(r, 1000, 2).max_hp < at(r, 1000, 2).real_max_hp, "one level above the cap: lowered");
}

// --- joins -----------------------------------------------------------------
void play_joins(Engine& engine, std::uint64_t frame, std::array<PadSample, 4>&, Run& r) {
    if (frame == 900) {
        // In one tick: the order first, then the JOIN (the relay's order of a record).
        engine.set_guest_level(kMain);
        engine.online_join_player(1, character(1, 300), 0);
        r.seen["join_cap"] = engine.get<GameSystem>()->players[1].stats.level_cap;
    }
    if (event(r, "leave", frame, 1000, engine.membership_safe())) engine.online_remove_player(1);
    if (frame == 1090) engine.set_guest_level(GuestLevel{});
    if (frame == 1100) engine.set_guest_level(kMain);
    if (frame == 1120) {
        engine.online_join_player(1, character(1, 300), 0);
        r.seen["join_20_cap"] = engine.get<GameSystem>()->players[1].stats.level_cap;
    }
    // A shared scene (its stand-in) for 60 steps: the order comes, the JOIN
    // and the change of who is here already wait.
    if (frame == 1200) engine.online_test_hook(0, 2, 60);
    if (frame == 1210) engine.set_guest_level({34, 31, 0, kGear});
    if (event(r, "held_join", frame, 1211, engine.joinable())) engine.online_join_player(2, character(2, 300), 0);
}
void verify_joins(const Run& r) {
    check(seen(r, "join_cap") == 33 && seen(r, "join_20_cap") == 33, "the JOIN itself lowers, before the first step");
    has_cap(r, 901, 1, kMainCap, "the order in the JOIN's tick");
    check(at(r, 901, 1).hp == at(r, 901, 1).max_hp && at(r, 901, 1).max_hp < at(r, 901, 1).real_max_hp, "full HP on a small bar");
    has_cap(r, 1121, 1, kMainCap, "the order 20 ticks ahead of the JOIN");
    const auto held = event_at(r, "held_join");
    check(held > 1240, "the shared scene held the JOIN back (" + std::to_string(held) + ")");
    for (std::uint64_t f = 1211; f < held; ++f) has_cap(r, f, 1, kMainCap, "a shared scene");
    has_cap(r, held + 1, 1, {34, 31}, "after the scene");
    has_cap(r, held + 1, 2, {34, 31}, "the held JOIN");
    always_cap(r, 0, 0, kFree, "the host");
}

// --- resist ----------------------------------------------------------------
// A Resist spell ends with the stage, as in the original: a player who comes
// under a cap leaves its four values behind, and so does the host, who has none.
constexpr int kResistSpell = 1800; // (the top rank's: a level 300 player's own cast)
PlayerCarry with_resist(int form, int level) {
    auto carry = character(form, level);
    std::fill_n(carry.slot.updata.begin() + 7, 4, kResistSpell);
    return carry;
}
void play_resist(Engine& engine, std::uint64_t frame, std::array<PadSample, 4>&, Run& r) {
    auto* sys = engine.get<GameSystem>();
    const auto note = [&](const std::string& name, int slot) {
        const auto& p = sys->players[std::size_t(slot)];
        r.seen[name + "_cap"] = p.stats.level_cap;
        for (std::size_t i = 0; i < 4; ++i) {
            r.seen[name + "_buff" + std::to_string(i)] = p.updata[7 + i];
            r.seen[name + std::to_string(i)] = p.stats.resist[i];
        }
    };
    // The same player twice, without the spell's rest and with it.
    if (frame == 900) engine.online_join_player(1, character(1, 300), 0);
    if (frame == 910) note("plain", 1);
    if (event(r, "leave", frame, 1000, engine.membership_safe())) engine.online_remove_player(1);
    if (frame == 1100) {
        engine.online_join_player(1, with_resist(1, 300), 0);
        note("arrived", 1);
    }
    // Under his cap he casts it at the rank he plays with, and it counts.
    if (frame == 1110) {
        std::fill_n(sys->players[1].updata.begin() + 7, 4, 600);
        sys->recalc_player(engine, 1);
        note("cast", 1);
    }
    // The host, as he comes into a floor of a guest: exempt in the slot he gets.
    if (event(r, "place", frame, 1150, engine.membership_safe())) engine.online_remove_player(2);
    if (frame == 1250) {
        engine.set_guest_level(kMain.exempting(2));
        engine.online_join_player(2, with_resist(0, 30), 0);
        note("host", 2);
    }
}
void verify_resist(const Run& r) {
    check(seen(r, "plain_cap") == 33 && seen(r, "arrived_cap") == 33 && seen(r, "host_cap") == 0, "two guests under the cap, a host without one");
    for (int i = 0; i < 4; ++i) {
        const auto n = std::to_string(i);
        const auto value = [&](const std::string& name) { return seen(r, (name + n).c_str()); };
        check(value("plain") > 0 && value("arrived") == value("plain") && value("arrived_buff") == 0,
              "a Resist cast at home gives nothing under the cap: resistance " + n + " is " + std::to_string(value("arrived")) + ", without it " +
                  std::to_string(value("plain")));
        check(value("cast_buff") == 600 && value("cast") > value("plain"), "one cast there counts: resistance " + n);
        check(value("host_buff") == 0 && value("host") < kResistSpell, "nor is it left without a cap: resistance " + n);
    }
}

// --- host_level_up ---------------------------------------------------------
void play_host_level_up(Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads, Run& r) {
    namespace b = dw4::pad_button;
    auto* sys = engine.get<GameSystem>();
    auto* models = engine.get<ModelCtrlManager>();
    if (frame == 920)
        for (const int s : {1, 2}) sys->change_hp(engine, s, -(sys->players[std::size_t(s)].hp * 63 / 100));
    if (pressed(frame, 930)) pads[2].buttons |= b::start;
    if (frame == 960) engine.online_test_hook(3, 1, 0);
    if (frame == 1000) {
        r.seen["window"] = engine.own_window_open(2) && !engine.own_window_open(1);
        r.seen["defeated"] = sys->players[3].hp == 0;
        sys->cheat_levels(engine, 0, 1);
        engine.set_guest_level({34, 31, 0, kGear});
    }
    for (const std::uint64_t press : {1100, 1160, 1220, 1280})
        if (pressed(frame, press)) pads[2].buttons |= b::b;
    // Slot 3 stands up again as a raise technique does it.
    const auto* capsule = models->find("g_000bcaps", 3);
    const auto* fallen = models->player(3);
    if (event(r, "raise", frame, 1200, capsule && capsule->generated && capsule->capsule_age >= 10 && !(fallen && fallen->generated))) {
        Packet raise;
        raise.ints = {100, 9999999};
        if (const auto* beside = models->player(1); beside && beside->node) raise.matrices.push_back(beside->node->matrix);
        engine.messenger().send(engine, "PLAYER2", std::nullopt, 3, "RAISE", raise);
        r.seen["raised_cap"] = sys->players[3].stats.level_cap;
    }
    // A scene of slot 2's own: it waits for an answer nobody gives.
    if (frame == 1400) {
        const Engine::SceneScope scope(engine, 2);
        DemoRecord wait;
        wait.type = 1;
        wait.category = "MODELCTRL";
        wait.name = "level_sync_test";
        wait.command = "ISCOMEND";
        engine.demo().add(wait);
        engine.demo().run();
    }
    if (frame == 1410) {
        r.seen["scene"] = engine.own_scene_running(2) && !engine.own_scene_running(1);
        engine.set_guest_level({35, 32, 0, kGear});
    }
    if (frame == 1470) engine.demo().drop_scope(2);
    if (frame == 1500) engine.online_test_hook(0, 2, 40);
    if (frame == 1510) engine.set_guest_level({36, 33, 0, kGear});
}
void verify_host_level_up(const Run& r) {
    always_cap(r, 0, 0, kFree, "the host");
    check(at(r, 1002, 0).level == 31, "the host is level 31");
    // Slot 1 fights: his blows and his walk hold nothing back.
    has_cap(r, 1000, 1, kMainCap, "before");
    follows(r, 1001, 1410, 1, {34, 31}, "the fighting guest");
    // Slot 2's window.
    check(seen(r, "window") == 1, "slot 2 has his window open");
    for (std::uint64_t f = 1001; f <= 1100; ++f) has_cap(r, f, 2, kMainCap, "an open window");
    has_cap(r, 1399, 2, {34, 31}, "after it closed");
    // Slot 3 lies defeated.
    check(seen(r, "defeated") == 1, "slot 3 is defeated");
    const auto raised = event_at(r, "raise");
    for (std::uint64_t f = 1001; f <= raised; ++f)
        check(at(r, f, 3).cap == kMainCap && at(r, f, 3).hp == 0, "a defeated player waits at 0 HP (" + std::to_string(f) + ")");
    check(seen(r, "raised_cap") == 34, "standing up brings the new cap at once");
    has_cap(r, raised + 1, 3, {34, 31}, "after standing up");
    check(at(r, raised + 1, 3).hp == at(r, raised + 1, 3).max_hp, "with full HP, as given");
    // Slot 2's own scene, then a shared one.
    check(seen(r, "scene") == 1, "slot 2 is in a scene of his own");
    follows(r, 1411, 1510, 3, {35, 32}, "the others do not wait for it");
    for (std::uint64_t f = 1411; f <= 1470; ++f) has_cap(r, f, 2, {34, 31}, "an own scene");
    has_cap(r, 1471, 2, {35, 32}, "after it");
    for (std::uint64_t f = 1511; f <= 1535; ++f)
        for (const int s : {2, 3}) has_cap(r, f, s, {35, 32}, "a shared scene");
    for (int s = 1; s < 4; ++s) follows(r, 1536, 2000, s, {36, 33}, "after the shared scene");
}

// --- fork ------------------------------------------------------------------
void play_fork(Engine& engine, std::uint64_t frame, std::array<PadSample, 4>&, Run& r) {
    if (frame == 1000) (void)engine.online_split(0b0110, ForkKind::in_stage); // (this copy stays with slots 1 and 2)
    if (frame == 1002) r.seen["present"] = engine.online().present;
    // A stranger takes the host's slot: nobody is exempt any more, ahead of the JOIN.
    if (frame == 1060) {
        engine.set_guest_level(kMain.exempting(kNobody));
        engine.online_join_player(0, character(3, 300), 0);
        r.seen["stranger_cap"] = engine.get<GameSystem>()->players[0].stats.level_cap;
    }
    // The host comes back into another slot.
    if (frame == 1200) {
        engine.set_guest_level(kMain.exempting(3));
        engine.online_join_player(3, character(0, 30), 0);
        r.seen["host_cap"] = engine.get<GameSystem>()->players[3].stats.level_cap;
    }
}
void verify_fork(const Run& r) {
    check(seen(r, "present") == 0b0110, "the host went to another stage");
    always_cap(r, 0, 1, kMainCap, "the group");
    always_cap(r, 0, 2, kMainCap, "the group");
    has_cap(r, 1000, 0, kFree, "the host in slot 0");
    check(!at(r, 1040, 0).here && seen(r, "stranger_cap") == 33, "slot 0's next player is lowered with his JOIN");
    for (std::uint64_t f = 1061; f <= 1300; ++f) has_cap(r, f, 0, kMainCap, "slot 0's next player");
    check(seen(r, "host_cap") == 0, "the host's JOIN lowers nobody");
    always_cap(r, 1201, 3, kFree, "the host in slot 3");
}

// --- levels ----------------------------------------------------------------
void play_levels(Engine& engine, std::uint64_t frame, std::array<PadSample, 4>&, Run&) {
    if (frame == 900) engine.get<GameSystem>()->cheat_levels(engine, 1, 1); // the guest: 33 -> 34, as an enemy's EXP does it
    if (frame == 950) engine.set_guest_level({34, 31, 0, 0});               // the host is level 31
    if (frame == 1000) engine.set_guest_level({11, 10, 0, 0});              // staff: the host down to 10
    if (frame == 1050) engine.set_guest_level({330, 300, 0, 0});            // and up to 300
    if (frame == 1100) engine.online_staff({1, 1, std::uint8_t(StaffOpKind::set_level), 500, -1, 1, 0, 0}); // the guest, now
    if (frame == 1150) engine.set_guest_level({999, 999, 0, kGear});        // above everybody, the item caps stay
    if (frame == 1200) engine.set_guest_level(GuestLevel{});                // the option off
}
void verify_levels(const Run& r) {
    always_cap(r, 0, 0, kFree, "the host");
    has_cap(r, 900, 1, kFree, "a guest at the cap");
    check(at(r, 901, 1).level == 34, "he gained a level");
    has_cap(r, 901, 1, kMainCap, "and passed the cap");
    check(at(r, 904, 1).hud_level == 33 && at(r, 904, 1).hud_hp == at(r, 904, 1).hp, "the HUD shows the lowered numbers at the end, not the level-up's");
    has_cap(r, 951, 1, kFree, "the host caught up");
    check(at(r, 954, 1).hud_level == 34, "the HUD shows his own level again");
    has_cap(r, 1001, 1, {11, 10}, "staff lowered the host");
    has_cap(r, 1051, 1, kFree, "staff raised the host");
    has_cap(r, 1101, 1, {330, 300}, "staff raised the guest: in the same step");
    check(at(r, 1101, 1).level == 500 && at(r, 1104, 1).hud_level == 330, "level 500, played at 330");
    has_cap(r, 1151, 1, {999, 999}, "a cap above everybody");
    check(at(r, 1154, 1).hud_level == 500, "is no lower level");
    has_cap(r, 1201, 1, kFree, "without an order");
    check(at(r, 1201, 1).max_hp == at(r, 1201, 1).real_max_hp && at(r, 1201, 1).hp == at(r, 1201, 1).max_hp, "all of it back, full as before");
}

// --- way_home --------------------------------------------------------------
void play_way_home(Engine& engine, std::uint64_t frame, std::array<PadSample, 4>&, Run& r) {
    auto* sys = engine.get<GameSystem>();
    if (frame == 950) sys->change_hp(engine, 1, -(sys->players[1].hp * 63 / 100));
    if (frame == 1000) {
        const auto own = sys->real_player(1);
        r.seen["own_hp"] = own.hp;
        r.seen["own_max_hp"] = own.max_hp;
        engine.request_stage("stagml11");
        BarrierResult home;
        home.decision = Decision::dissolve;
        home.own_slot = 1;
        home.rules.enabled = true;
        engine.set_barrier(home);
    }
}
void verify_way_home(const Run& r) {
    has_cap(r, 1000, 1, kMainCap, "before the way home");
    check(at(r, 1000, 1).hp * 2 < at(r, 1000, 1).max_hp, "with 37 percent of his HP");
    check(seen(r, "own_max_hp") == at(r, 1000, 1).real_max_hp && seen(r, "own_max_hp") > at(r, 1000, 1).max_hp, "his own maximum");
    std::uint64_t arrived = 0;
    for (const auto& [frame, tracks] : r.track)
        if (frame > 1001 + kEntrance && tracks[0].here && tracks[0].level == 300) {
            arrived = frame - kEntrance;
            break;
        }
    check(arrived != 0, "the guest is home, in slot 0");
    always_cap(r, arrived, 0, kFree, "at home");
    check(at(r, arrived, 0).max_hp == seen(r, "own_max_hp"), "his own maximum is back with the first picture");
    const std::string line = "level cap slot=0 0/0 hp=" + std::to_string(seen(r, "own_hp")) + "/" + std::to_string(seen(r, "own_max_hp"));
    check(std::any_of(r.caps.begin(), r.caps.end(), [&](const std::string& text) { return text.ends_with(line); }), "with the same share: " + line);
}

// --- host_out --------------------------------------------------------------
void play_host_out(Engine& engine, std::uint64_t frame, std::array<PadSample, 4>&, Run& r) {
    if (frame == 1000) (void)engine.online_split(0b0001, ForkKind::in_stage); // (this copy stays with the host)
    if (frame == 1002) r.seen["present"] = engine.online().present;
    if (frame == 1050) engine.get<GameSystem>()->cheat_levels(engine, 0, 20);
}
void verify_host_out(const Run& r) {
    check(seen(r, "present") == 0b0001, "the host is alone");
    check(at(r, 1055, 0).level == 50, "and gained 20 levels, far above his old order");
    always_cap(r, 0, 0, kFree, "the host alone");
}

// --- failed_join -----------------------------------------------------------
void verify_failed_join(const Run& r) {
    always_cap(r, 0, 0, kMainCap, "the rules of the BARRIER_OK that ended the join");
}

// The member's own fallback load ran without an order; the BARRIER_OK that
// ends the failed join names one (nobody exempt), or other event rates. The
// session puts it into the snapshot (GameEngineLink::restore), the engine
// starts from there and uploads its own; a second member starts from that.
void failed_join(const std::filesystem::path& data) {
    Case c;
    c.name = "failed_join";
    c.present = 0b0001;
    c.levels = {300, 0, 0, 0};
    c.order = {};
    c.end = 1100 + kEntrance;
    c.walkers = 0b0001;
    const Run own = host_run(data, c);
    always_cap(own, 0, 0, kFree, "failed_join: the own load");
    for (const bool order : {true, false}) {
        auto edited = decode_snapshot(own.load_bytes);
        if (order) edited.online.guest_level = kMain.exempting(kNobody);
        else edited.online.bonus.exp = 200;
        Run first;
        first.start = own.start;
        first.load_bytes = encode_snapshot(edited);
        std::vector<std::uint8_t> upload;
        const Run a = restored_run(data, c, first, &upload);
        check(decode_snapshot(upload).online == edited.online, "failed_join: the uploaded snapshot holds the rules");
        if (order) verify_failed_join(a);
        else always_cap(a, 0, 0, kFree, "failed_join: event rates alone");
        Run second = first;
        second.load_bytes = upload;
        same_runs(order ? "failed join, an order: the second member" : "failed join, event rates: the second member", a, restored_run(data, c, second), 300, 5);
        for (const auto& line : a.caps) std::cout << "    " << line << '\n';
    }
}

// --- hits ------------------------------------------------------------------
ModelCtrlManager::ModelRam* standing_enemy(Engine& engine) {
    for (const auto& ram : engine.get<ModelCtrlManager>()->rams())
        if (ram->category == "ENEMY" && ram->generated && ram->control_enabled && ram->node && ram->hit && ram->muteki == 0 && ram->hp > 0) return ram.get();
    return nullptr;
}

// The first attack technique of the slot's form, as a bullet of its kind (it always hits).
int attack_technique(Engine& engine, int slot) {
    const auto* db = engine.get<DatabaseManager>();
    const int species = engine.get<GameSystem>()->players[std::size_t(slot)].stats.species;
    for (int n = 1; n <= 6; ++n) {
        const int row = db->number("shinka", species, "TECH" + std::to_string(n)).value_or(0);
        if (db->number("pcTech", row, "HP").value_or(0) < 0 && row < 1000) return 40000 + row;
    }
    return 40000;
}

// An enemy gets 3 HP, then the slot's technique reaches it.
void strike(Engine& engine, int slot, ModelCtrlManager::ModelRam& enemy) {
    enemy.hp = enemy.max_hp = 3;
    const auto& m = enemy.node->matrix;
    Packet packet;
    packet.ints = {attack_technique(engine, slot), slot};
    packet.strings.emplace_back(engine.get<GameSystem>()->players[std::size_t(slot)].digimon);
    packet.vectors = {Vec3f{m(3, 0) - 500, m(3, 1) - 500, m(3, 2) - 500}, Vec3f{m(3, 0) + 500, m(3, 1) + 500, m(3, 2) + 500}};
    const Messenger::PortOnly port_only(engine.messenger());
    engine.messenger().send(engine, "HITPLAYERBULLET", std::string_view(enemy.info_name), enemy.index, "CHKBULLET", packet);
}

constexpr std::uint64_t kGuestStrike = 1040, kHostStrike = 1140;
void play_hits(Engine& engine, std::uint64_t frame, std::array<PadSample, 4>&, Run& r) {
    // stag0101's wave with everything on Very Hard (tick_state_tests' event_play).
    const auto wave = [&](std::string_view command) {
        Packet packet;
        packet.strings.emplace_back("GENE-14");
        engine.messenger().send(engine, "GENERATER", std::nullopt, -1, command, packet);
    };
    for (const auto at : {kGuestStrike, kHostStrike}) {
        const bool guest = at == kGuestStrike;
        const std::string name = guest ? "guest" : "host";
        if (frame + 40 == at) wave("RESTART");
        if (frame + 30 == at) wave("STOP");
        if (frame == at)
            if (auto* enemy = standing_enemy(engine)) {
                r.seen[name + "_lowered"] = engine.get<GameSystem>()->players[guest ? 1 : 0].stats.lowered();
                strike(engine, guest ? 1 : 0, *enemy);
                r.seen[name + "_index"] = enemy->index;
                r.seen[name + "_left"] = enemy->hp;
                for (std::size_t i = 0; i < engine.get<ModelCtrlManager>()->rams().size(); ++i)
                    if (engine.get<ModelCtrlManager>()->rams()[i].get() == enemy) r.seen[name + "_ram"] = std::int64_t(i);
            }
        // (The hit script may post its ADDHP.)
        if (frame > at && frame <= at + 5 && r.seen.contains(name + "_ram"))
            r.seen[name + "_left"] = std::min<std::int64_t>(r.seen[name + "_left"], engine.get<ModelCtrlManager>()->rams()[std::size_t(r.seen[name + "_ram"])]->hp);
        if (frame == at + 6) // the wave goes before it defeats anybody
            for (const auto& ram : engine.get<ModelCtrlManager>()->rams())
                if (ram->category == "ENEMY" && ram->generated) {
                    ram->hp = 0;
                    ram->generated = false;
                }
    }
}
void verify_hits(const Run& r) {
    std::cout << "    3 HP: after the guest's hit " << seen(r, "guest_left") << ", after the host's " << seen(r, "host_left") << '\n';
    check(seen(r, "guest_lowered") == 1 && seen(r, "host_lowered") == 0, "the guest plays lowered, the host does not");
    check(seen(r, "guest_left") == 2, "without the host the guest remains limited to 60 percent, rounded down");
    check(seen(r, "host_left") < 2, "the host's hit has no such limit");
}

// ---------------------------------------------------------------------------
void run_case(const std::filesystem::path& data, const Case& c) {
    std::cout << "  " << c.name << '\n';
    const Run host = host_run(data, c);
    for (const auto& line : host.caps) std::cout << "    " << line << '\n';
    check(std::none_of(host.caps.begin(), host.caps.end(), [](const std::string& line) { return line.ends_with("without a log line"); }),
          c.name + ": every change has its log line");
    c.verify(host);
    hud_shows(c.name, host);
    const auto steps = std::size_t(c.end - host.start);
    same_runs("a member by the log", host, restored_run(data, c, host), steps - 5, 8);
    for (const auto& [frame, bytes] : host.raw)
        same_runs("a member by the checkpoint of " + std::to_string(frame), host, rebuilt_run(data, c, host, frame, bytes), std::size_t(c.end - frame) - 5, 3);
}

std::vector<Case> cases() {
    std::vector<Case> out;
    out.push_back({.name = "from_the_start, margin 0", .present = 0b1111, .levels = {10, 9, 60, 999}, .order = {10, 10, 0, 0}, .end = 1300,
                   .walkers = 0b1111, .verify = verify_margin_0, .rebuilds = {950}});
    out.push_back({.name = "from_the_start, margin 10", .present = 0b1111, .levels = {30, 20, 34, 300}, .end = 1300, .walkers = 0b1111,
                   .verify = verify_margin_10, .rebuilds = {950}});
    out.push_back({.name = "joins", .present = 0b0001, .levels = {30, 0, 0, 0}, .order = {}, .end = 1900, .walkers = 0b0001, .play = play_joins,
                   .verify = verify_joins, .rebuilds = {950, 1300}});
    out.push_back({.name = "resist", .present = 0b0101, .levels = {30, 0, 20, 0}, .end = 1500, .play = play_resist, .verify = verify_resist,
                   .rebuilds = {1130}});
    out.push_back({.name = "host_level_up", .present = 0b1111, .levels = {30, 300, 300, 300}, .end = 2100, .walkers = 0b0010,
                   .play = play_host_level_up, .verify = verify_host_level_up, .rebuilds = {1030, 1430}});
    // (No checkpoint: tick_state_tests has no forked instance to compare with.)
    out.push_back({.name = "fork", .present = 0b0111, .levels = {30, 300, 300, 0}, .end = 1800, .play = play_fork, .verify = verify_fork, .identity = 1});
    out.push_back({.name = "levels", .levels = {30, 33, 0, 0}, .order = {33, 30, 0, 0}, .end = 1700, .play = play_levels, .verify = verify_levels,
                   .rebuilds = {1020}});
    out.push_back({.name = "way_home", .levels = {30, 300, 0, 0}, .end = 2000, .play = play_way_home, .verify = verify_way_home, .identity = 1});
    out.push_back({.name = "host_out", .levels = {30, 300, 0, 0}, .end = 1650, .play = play_host_out, .verify = verify_host_out});
    out.push_back({.name = "hits without host", .levels = {30, 300, 0, 0}, .order = kMain.exempting(kNobody), .end = 1300,
                   .play = play_hits, .verify = verify_hits, .rebuilds = {950}, .difficulty = 2});
    out.push_back({.name = "hits", .levels = {30, 300, 0, 0}, .end = 1300, .play = play_hits,
                   .verify = [](const Run& r) {
                       check(seen(r, "guest_lowered") == 1 && seen(r, "host_lowered") == 0, "the guest is still lowered");
                       check(seen(r, "guest_left") == 0 && seen(r, "host_left") == 0,
                             "a normal enemy the host can finish in one hit is no longer protected from the guest");
                   }, .rebuilds = {950}});
    for (auto& c : out) {
        c.end += kEntrance;
        for (auto& at : c.rebuilds) at += kEntrance;
    }
    return out;
}
} // namespace

int main(int argc, char** argv) {
    try {
        whom_an_order_means();
        going_offline();
        barrier_and_fork();
        std::string data = argc > 1 ? argv[1] : "";
        if (data.empty())
            if (const char* env = std::getenv("DW4_TEST_DATA")) data = env;
        const std::string only = argc > 2 ? argv[2] : "";
        if (!data.empty() && std::filesystem::exists(data)) {
            std::cout << "level sync cases with the game data in " << data << '\n';
            make_characters(data);
            for (const auto& c : cases())
                if (only.empty() || c.name.starts_with(only)) run_case(data, c);
            if (only.empty() || only == "failed_join") {
                std::cout << "  failed_join\n";
                failed_join(data);
            }
        } else {
            std::cout << "level sync cases skipped (no game data: DW4_TEST_DATA)\n";
        }
        std::cout << checks << " online level checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "online_level_tests FAILED after " << checks << " checks: " << e.what() << '\n';
        return 1;
    }
}
