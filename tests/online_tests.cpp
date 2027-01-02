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
#include "dw4/engine/state_archive.hpp"
#include "online/engine_adapter.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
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

namespace dw4::engine {
void serialize(StateArchive& a, StaffState& v); // save_state.cpp (0.2.6, the GM tools' staff state)
}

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
// Event rates (BonusRates)
// ---------------------------------------------------------------------------
constexpr std::uint8_t kWeapons = BonusRates::weapons, kArmor = BonusRates::armor, kBound = BonusRates::level_bound;
constexpr std::uint8_t kEveryFlag = kWeapons | kArmor | kBound;
constexpr BonusRates kFestival{.exp = 200, .bits = 150, .drop = 300, .xdata = 200, .color = {2000, 600, 100, 10}, .mods = 2000,
                               .mods_min = 2, .party = 50, .boss = 3, .flags = kEveryFlag};

// kFestival with one field changed, for each field of the message.
std::vector<std::pair<const char*, BonusRates>> each_field_changed() {
    std::vector<std::pair<const char*, BonusRates>> out;
    const auto with = [&](const char* name, auto change) {
        auto rates = kFestival;
        change(rates);
        check(rates.valid() && rates != kFestival, std::string("a valid change: ") + name);
        out.emplace_back(name, rates);
    };
    with("exp", [](auto& r) { r.exp = 201; });
    with("bits", [](auto& r) { r.bits = 151; });
    with("drop", [](auto& r) { r.drop = 301; });
    with("xdata", [](auto& r) { r.xdata = 201; });
    with("blue", [](auto& r) { r.color[0]++; });
    with("green", [](auto& r) { r.color[1]++; });
    with("yellow", [](auto& r) { r.color[2]++; });
    with("orange", [](auto& r) { r.color[3]++; });
    with("purple", [](auto& r) { r.color[4]++; });
    with("mods", [](auto& r) { r.mods++; });
    with("mods_min", [](auto& r) { r.mods_min++; });
    with("party", [](auto& r) { r.party++; });
    with("boss", [](auto& r) { r.boss++; });
    with("weapons", [](auto& r) { r.flags = kArmor | kBound; });
    with("armor", [](auto& r) { r.flags = kWeapons | kBound; });
    with("level_bound", [](auto& r) { r.flags = kWeapons | kArmor; });
    return out;
}

// Out of range, or a second form of rates that already have one.
const std::vector<BonusRates> kInvalidRates{
    {.exp = 99}, {.exp = 1001}, {.bits = 99}, {.bits = 1001}, {.drop = 0}, {.drop = 1001}, {.xdata = 99}, {.xdata = 1001},
    {.color = {10001}, .flags = kWeapons}, {.color = {2000, 2000, 2000, 2000, 2001}, .flags = kEveryFlag},
    {.color = {65535, 65535, 65535, 65535, 65535}, .flags = kWeapons},
    {.color = {1}}, {.color = {1}, .flags = kBound}, {.flags = kWeapons}, {.flags = kArmor}, {.flags = kBound}, {.boss = 1, .flags = kWeapons},
    {.color = {1}, .flags = 9}, {.color = {1}, .flags = 255},
    {.mods = 1}, {.mods = 1, .mods_min = 6}, {.mods = 10001, .mods_min = 1}, {.mods_min = 1}, {.party = 101}, {.boss = 6},
};

void bonus_rates() {
    static_assert(BonusRates{}.valid() && kFestival.valid() && kFestival.colors() == 2710);
    for (const auto& rates : kInvalidRates) check(!rates.valid(), "rates that no relay may send");
    for (const auto& rates : {BonusRates{.exp = 1000, .bits = 1000, .drop = 1000, .xdata = 1000, .color = {2000, 2000, 2000, 2000, 2000},
                                         .mods = 10000, .mods_min = 5, .party = 100, .boss = 5, .flags = kEveryFlag},
                              BonusRates{.color = {0, 0, 0, 0, 10000}, .flags = kArmor}, BonusRates{.boss = 1, .flags = kBound}, BonusRates{.boss = 1},
                              BonusRates{.mods = 1, .mods_min = 1}, BonusRates{.party = 1}})
        check(rates.valid(), "rates at their limits");
}

// ---------------------------------------------------------------------------
// The level sync's order (GuestLevel)
// ---------------------------------------------------------------------------
// A host of level 30 in slot 0, margin 10 percent, the item caps for every guest.
constexpr GuestLevel kOrder{33, 30, 0, GuestLevel::gear_for_all};
// Version 49 adds the play byte and, for each slot, two recovery
// remainders, the deposit, two flags and 17 sets of 15 references.
// 50: 9 bytes for the run replace 10, plus the 4-byte timed run length.
constexpr std::size_t kRunBytes = 3;
constexpr std::size_t kRuleBytes = 1 + 4 * (2 + 4 + 2 + 17 * 15 * (4 + 1));
constexpr std::size_t kOrderBytes = 6;                 // in a snapshot, behind the event rates
constexpr std::size_t kCapBytes = 4 * 4 + 4;           // per player slot: four numbers and the (empty) own technique list

// kOrder with one field changed.
constexpr std::pair<const char*, GuestLevel> kOtherOrders[] = {
    {"cap", {34, 30, 0, 1}}, {"grade", {33, 31, 0, 1}}, {"host", {33, 30, 1, 1}}, {"empty host slot", {33, 30, GuestLevel::no_slot, 1}}, {"flag", {33, 30, 0, 0}}};

// Out of range, or a second form of "none".
constexpr GuestLevel kInvalidOrders[] = {{0, 30, GuestLevel::no_slot, 0}, {0, 0, 0, 0}, {0, 0, GuestLevel::no_slot, 1}, {33, 0, 0, 0}, {33, 34, 0, 0},
                                         {1000, 30, 0, 0}, {65535, 1, 0, 0}, {33, 30, 4, 0}, {33, 30, 0xFE, 0}, {33, 30, 0, 2}, {33, 30, 0, 255}};

void level_orders() {
    static_assert(GuestLevel{}.valid() && GuestLevel{}.none() && kOrder.valid() && !kOrder.none());
    for (const auto& [name, order] : kOtherOrders) check(order.valid() && order != kOrder, std::string("a valid order: ") + name);
    for (const auto& order : kInvalidOrders) check(!order.valid(), "an order that no relay may send");
    for (const auto& order : {GuestLevel{1, 1, 3, 0}, GuestLevel{999, 999, GuestLevel::no_slot, 1}, GuestLevel{999, 1, 0, 1}})
        check(order.valid(), "an order at its limits");
    check(kOrder.exempting(2) == GuestLevel{33, 30, 2, 1} && kOrder.exempting(GuestLevel::no_slot).host == GuestLevel::no_slot && GuestLevel{}.exempting(2).none(),
          "another exempt slot; none stays none");
}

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
    p.stats.real_max_hp = p.max_hp; // (as every player without a cap has them, and as an older state is read)
    p.stats.real_max_mp = p.max_mp;
    p.stats.level = level;
    p.stats.ready = true;
    p.bits = 4321;
    p.base_flags[960] = 1;
    return p;
}

void snapshot_bytes() {
    check(snapshot_version() == 52 && tick_state_version() == 52002, "snapshot 52, tick layout 2");
    StageSnapshot s;
    s.stage = "dng101b1";
    s.frame = 4711;
    s.flags = {{1, 1}, {409, 1}};
    s.counters = {{2, 902}};
    auto sys = std::make_shared<GameSystem>();
    sys->direct_start = true;
    sys->text_call = 67;
    sys->players[1] = sample_player("p_dorumon", 12);
    sys->players[1].devices.push_back({0, 3, true, 2, 15, true});
    sys->players[1].bank_devices.push_back({3, 5, false, 0, 0, true});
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
    sys->players[1].boxes_opened = 0x123456; // (version 45: the loot boxes opened, in the player slot)
    const auto bytes = encode_snapshot(s);
    const auto back = decode_snapshot(bytes);
    check(back.random_wait_min == 120.0f, "the random WAITCHECK minimum survives the bytes");
    check(!back.classic_keeper, "a 45 state of a live load: the keeper's new menu");
    const auto* system = static_cast<const GameSystem*>(back.system.get());
    check(system && system->direct_start, "direct_start survives the bytes");
    check(system->text_call == 67, "text_call survives the bytes");
    check(system->players[1].devices.front().favorite && system->players[1].devices.front().flag &&
              system->players[1].bank_devices.front().favorite && !system->players[1].bank_devices.front().flag,
          "favorite: independent of equipped status in a snapshot");
    check(system->players[1].digimon == "p_dorumon" && system->players[1].stats.level == 12, "the player slots survive");
    check(system->players[1].boxes_opened == 0x123456 && system->players[0].boxes_opened == 0, "the boxes opened survive the bytes");
    {
        auto keeper = s;
        keeper.classic_keeper = true;
        check(decode_snapshot(encode_snapshot(keeper)).classic_keeper, "classic_keeper survives the bytes");
    }
    // The X-Data shop's old prices (classic_xdata): one byte of 48, looked up
    // here, so fields that 48 still gets behind it do not matter.
    auto old_shop = s;
    old_shop.classic_xdata = true;
    const auto old_prices = encode_snapshot(old_shop);
    {
        check(!back.classic_xdata, "a 48 state of a live load: the X-Data shop's new prices");
        check(old_prices.size() == bytes.size(), "classic_xdata does not change a 48 state's size");
        const auto [now, then] = std::mismatch(bytes.begin(), bytes.end(), old_prices.begin(), old_prices.end());
        check(now != bytes.end() && *now == 0 && *then == 1 && std::equal(now + 1, bytes.end(), then + 1, old_prices.end()),
              "classic_xdata is one byte of a 48 state, 0 or 1");
        check(encode_snapshot(old_shop, SnapshotForm::canonical) == old_prices, "classic_xdata is in the canonical form too");
        const auto kept = decode_snapshot(old_prices);
        check(kept.classic_xdata && !kept.classic_keeper, "classic_xdata survives the bytes, apart from the keeper's list");
    }
    check(back.online == s.online, "the online rules survive the bytes");
    check(back.personal[2] == personal && !back.personal[0], "the personal values survive the bytes");
    check(encode_snapshot(back) == bytes, "decode + encode gives the same bytes");
    const std::uint8_t abc[] = {'a', 'b', 'c'};
    check(online_hash(abc) == 0xe71fa2190541574bull, "online_hash is FNV-1a 64");
    check(online_hash(bytes) == online_hash(encode_snapshot(back)), "equal bytes, equal hash");
    // Without sound streams the canonical form is the raw form.
    check(encode_snapshot(s, SnapshotForm::canonical) == bytes, "no streams: canonical == raw");
    const auto v46 = encode_snapshot_as(s, 46);
    {
        const auto old = decode_snapshot(v46);
        const auto& loaded = static_cast<const GameSystem*>(old.system.get())->players[1];
        check(loaded.devices.front().flag && !loaded.devices.front().favorite && !loaded.bank_devices.front().favorite,
              "favorite: 0.2.8 snapshots keep equipment and start without favorites");
    }
    {
        auto boosted = s;
        boosted.online.bonus = kFestival;
        const auto now = encode_snapshot(boosted);
        check(now.size() == bytes.size() && decode_snapshot(now).online == boosted.online, "the current event survives a stage snapshot");
        for (const auto& [name, rates] : each_field_changed()) {
            boosted.online.bonus = rates;
            const auto other = encode_snapshot(boosted);
            check(other != now && decode_snapshot(other).online.bonus == rates, std::string("a snapshot keeps the event's ") + name);
        }
        check(encode_snapshot_as(boosted, 46) == v46 && decode_snapshot(v46).online.bonus == BonusRates{},
              "snapshot 46 lacks the event and keeps the original rates");
        // A 47 state had three rates and the blue chance: 16 bytes less, and
        // one more without classic_xdata. Its blue is today's for weapons,
        // bound to the level.
        const auto v47 = encode_snapshot_as(s, 47);
        // (48 also has the level sync: the order and every slot's cap. 49 also has the trip and equipment data.)
        check(v46.size() + 8 == v47.size() && v47.size() + 16 + 1 + kOrderBytes + 4 * kCapBytes + kRuleBytes + kRunBytes == bytes.size() &&
                  decode_snapshot(v47).online.bonus == BonusRates{},
              "a 47 state without an event");
        // A 47 state (0.2.9, 0.2.10) replays its purchases at the X-Data
        // shop's old prices; its Appraisal Keeper keeps the menu it had.
        const auto from47 = decode_snapshot(v47);
        check(from47.classic_xdata && !from47.classic_keeper, "a 47 state has the shop's old prices and the keeper's new menu");
        check(encode_snapshot(from47) == old_prices, "saved again, a 47 state's old prices stay");
        auto keeper = s;
        keeper.classic_keeper = true;
        const auto keeper47 = decode_snapshot(encode_snapshot_as(keeper, 47));
        check(keeper47.classic_xdata && keeper47.classic_keeper, "a 47 state keeps the keeper's old list it was saved with");
        const auto rates47 = [&](std::initializer_list<std::uint8_t> tail) {
            auto old = v47;
            std::copy(tail.begin(), tail.end(), old.end() - 8);
            return old;
        };
        const BonusRates blue{.exp = 200, .bits = 125, .drop = 350, .color = {2345}, .flags = kWeapons | kBound};
        const auto old = rates47({200, 0, 125, 0, 0x5e, 1, 0x29, 9});
        check(decode_snapshot(old).online.bonus == blue, "a 47 state's blue chance: weapons, bound to the level");
        boosted.online.bonus = blue;
        check(encode_snapshot_as(boosted, 47) == old, "and back into a 47 state");
        check(decode_snapshot(rates47({200, 0, 125, 0, 0x5e, 1, 0, 0})).online.bonus == BonusRates{.exp = 200, .bits = 125, .drop = 350},
              "a 47 event without blue has no flag");
        const auto refused = [](const std::vector<std::uint8_t>& state) {
            try {
                (void)decode_snapshot(state);
            } catch (const std::exception&) {
                return true;
            }
            return false;
        };
        check(refused(rates47({99, 0, 100, 0, 100, 0, 0, 0})) && refused(rates47({100, 0, 100, 0, 100, 0, 0x11, 0x27})),
              "out-of-range rates in a 47 state are refused");
        for (const auto& rates : kInvalidRates) {
            auto bad = bytes;
            auto at = bad.end() - 24 - kOrderBytes;
            const auto u16 = [&](int v) {
                *at++ = std::uint8_t(v);
                *at++ = std::uint8_t(v >> 8);
            };
            for (const int v : {rates.exp, rates.bits, rates.drop, rates.xdata}) u16(v);
            for (const int v : rates.color) u16(v);
            u16(rates.mods);
            for (const auto v : {rates.mods_min, rates.party, rates.boss, rates.flags}) *at++ = v;
            check(refused(bad), "out-of-range rates in a snapshot are refused");
        }
    }
    const auto v45 = encode_snapshot_as(s, 45);
    {
        auto admin = s;
        admin.online.equip_any = 0b0100;
        check(decode_snapshot(encode_snapshot(admin)).online == admin.online, "only slot 2 has the equipment grant");
        check(v45.size() + 1 == v46.size() && encode_snapshot_as(admin, 45) == v45 && decode_snapshot(v45).online.equip_any == 0,
              "snapshot 45 lacks the equipment mask and grants no one an exemption");
    }
    // A version 44 state (release 0.2.5) still loads: its bytes are a 45 state's without the fields 45 adds (release 0.2.6:
    // every player slot's boxes opened, the GM tools' staff state, here empty, online_staff_tests checks a full one, and
    // classic_keeper at the end), under the number 44. encode_snapshot_as writes that layout; its size is checked
    // field by field against the 45 bytes.
    std::vector<std::uint8_t> staff_tail;
    {
        StateArchive tail(staff_tail);
        StaffState none;
        serialize(tail, none);
    }
    const auto v44 = encode_snapshot_as(s, 44);
    check(v44[0] == 44 && v45.size() - v44.size() == 4 * sizeof(std::uint32_t) + staff_tail.size() + 1,
          "44 lacks four slot numbers, the staff state and classic_keeper");
    const auto from44 = decode_snapshot(v44);
    check(from44.random_wait_min == 120.0f && from44.stage == "dng101b1" && from44.personal[2] == personal && from44.online == s.online,
          "a version 44 snapshot loads");
    const auto* system44 = static_cast<const GameSystem*>(from44.system.get());
    check(system44 && system44->players[1].digimon == "p_dorumon" && system44->players[1].boxes_opened == 0,
          "a version 44 snapshot's slots load with no boxes opened");
    check(from44.classic_keeper, "a version 44 snapshot keeps the keeper's old list (D14)");
    {
        auto expect = s;
        auto expect_system = std::make_shared<GameSystem>(*sys);
        expect_system->players[1].boxes_opened = 0;
        expect_system->players[1].devices[0].favorite = false;
        expect_system->players[1].bank_devices[0].favorite = false;
        // (No level cap in an old state: the slot's values are the own ones.)
        for (auto& p : expect_system->players) {
            p.stats.real_max_hp = p.max_hp;
            p.stats.real_max_mp = p.max_mp;
            p.real_wazalist = p.wazalist;
        }
        expect.system = expect_system;
        expect.classic_keeper = true;
        expect.classic_xdata = true;
        check(encode_snapshot(from44) == encode_snapshot(expect), "a version 44 snapshot re-encodes with no boxes, the old list and the old prices");
        check(decode_snapshot(encode_snapshot(from44)).classic_keeper, "saved again, a 44 state's old list stays");
    }
    for (std::uint32_t version = 43; version < 48; ++version)
        check(decode_snapshot(encode_snapshot_as(s, version)).classic_xdata,
              "a version " + std::to_string(version) + " snapshot has the X-Data shop's old prices");
    // A version 48 state loads with original rules, empty sets and no pending deposit.
    {
        auto ruled = s;
        ruled.cheats.play_rules = play_rule::kAll;
        const auto v48 = encode_snapshot_as(ruled, 48);
        const auto from48 = decode_snapshot(v48);
        const auto* system48 = static_cast<const GameSystem*>(from48.system.get());
        check(v48.size() + kRuleBytes + kRunBytes == bytes.size() && from48.cheats.play_rules == 0 && !from48.classic_xdata &&
                  system48 && std::all_of(system48->players.begin(), system48->players.end(), [](const auto& p) {
                      return p.hp_rest == 0 && p.mp_rest == 0 && p.stowed_bits == 0 && !p.stow_if_redirected && !p.form_sets_on &&
                             p.form_sets == gear::FormSets{};
                  }),
              "a version 48 snapshot has no new play rules or form data");
        check(encode_snapshot(ruled).size() == bytes.size() && decode_snapshot(encode_snapshot(ruled)).cheats.play_rules == play_rule::kAll,
              "one byte of a 49 state");
        auto relabelled48 = v48;
        relabelled48[0] = 49;
        bool refused48 = false;
        try {
            (void)decode_snapshot(relabelled48);
        } catch (const std::exception&) {
            refused48 = true;
        }
        check(refused48, "a 48 state under the number 49 is refused");
    }
    // A version 43 state (before round I1b's integration: no minimum at the end) still loads, with the minimum 0.
    auto v43 = v44;
    v43[0] = 43;
    v43.resize(v43.size() - sizeof(float));
    check(v43 == encode_snapshot_as(s, 43), "43 is 44 without the minimum");
    const auto from43 = decode_snapshot(v43);
    check(from43.random_wait_min == 0.0f && from43.stage == "dng101b1" && from43.personal[2] == personal && from43.online == s.online,
          "a version 43 snapshot loads, its minimum 0");
    // A 44 state under the number 43 (four bytes left over) is refused, never half read; so is a 45 state under the number 44.
    auto relabelled = v44;
    relabelled[0] = 43;
    auto relabelled44 = v45;
    relabelled44[0] = 44;
    bool refused44 = false;
    try {
        (void)decode_snapshot(relabelled44);
    } catch (const std::exception&) {
        refused44 = true;
    }
    check(refused44, "a 45 state under the number 44 (the 45 bytes misread or left over) is refused");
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
    // A 47 state under the number 48 is refused, never half read.
    auto relabelled47 = encode_snapshot_as(s, 47);
    relabelled47[0] = 48;
    bool refused47 = false;
    try {
        (void)decode_snapshot(relabelled47);
    } catch (const std::exception&) {
        refused47 = true;
    }
    check(refused47, "a 47 state under the number 48 is refused");
    // A newer one is refused too, never half read.
    auto newer = bytes;
    newer[0] = std::uint8_t(snapshot_version() + 1);
    bool refused_newer = false;
    try {
        (void)decode_snapshot(newer);
    } catch (const std::exception&) {
        refused_newer = true;
    }
    check(refused_newer, "a newer snapshot is refused");
}

// A slot the level sync lowers to 33 / 30, as GameSystem::set_level_cap leaves it.
GameSystem::PlayerSlot lowered_player() {
    auto p = sample_player("p_dorumon", 300);
    p.stats.level_cap = 33;
    p.stats.grade_cap = 30;
    p.stats.real_max_hp = 54071;
    p.stats.real_max_mp = 900;
    p.wazalist = {11, 20};
    p.real_wazalist = {14, 23};
    return p;
}

bool same_scale(const GameSystem::PlayerSlot& a, const GameSystem::PlayerSlot& b) {
    return a.stats.level_cap == b.stats.level_cap && a.stats.grade_cap == b.stats.grade_cap && a.stats.real_max_hp == b.stats.real_max_hp &&
           a.stats.real_max_mp == b.stats.real_max_mp && a.hp == b.hp && a.max_hp == b.max_hp && a.wazalist == b.wazalist &&
           a.real_wazalist == b.real_wazalist && a.stats.level == b.stats.level;
}

// The order and the slots' scale in a snapshot, a carry and a barrier.
void level_sync_bytes() {
    StageSnapshot s;
    s.stage = "stag0101";
    auto sys = std::make_shared<GameSystem>();
    sys->players[0] = sample_player("p_agumon", 30);
    sys->players[1] = lowered_player();
    s.system = sys;
    s.online.enabled = true;
    s.online.present = 0b0011;
    s.online.guest_level = kOrder;
    const auto slot_of = [](const StageSnapshot& snapshot, int slot) -> const GameSystem::PlayerSlot& {
        return static_cast<const GameSystem*>(snapshot.system.get())->players[std::size_t(slot)];
    };
    const auto refused = [](auto&& read) {
        try {
            (void)read();
        } catch (const std::exception&) {
            return true;
        }
        return false;
    };
    const auto bytes = encode_snapshot(s);
    const auto back = decode_snapshot(bytes);
    check(back.online == s.online && back.online.guest_level == kOrder, "the order survives a stage snapshot");
    check(same_scale(slot_of(back, 1), sys->players[1]) && slot_of(back, 1).stats.lowered() && slot_of(back, 0).stats.level_cap == 0,
          "a slot's cap, own maxima and own techniques survive it");
    check(encode_snapshot(back) == bytes, "decode + encode gives the same bytes with a cap");
    for (const auto& [name, order] : kOtherOrders) {
        auto other = s;
        other.online.guest_level = order;
        const auto now = encode_snapshot(other);
        check(now != bytes && decode_snapshot(now).online.guest_level == order, std::string("a snapshot keeps the order's ") + name);
    }
    for (const auto& order : kInvalidOrders) {
        auto bad = bytes;
        auto at = bad.end() - kOrderBytes;
        for (const int v : {int(order.cap), int(order.grade)}) {
            *at++ = std::uint8_t(v);
            *at++ = std::uint8_t(v >> 8);
        }
        *at++ = order.host;
        *at++ = order.flags;
        check(refused([&] { return decode_snapshot(bad); }), "an invalid order in a snapshot is refused");
    }
    // An older state has neither: no order, no cap, the slot's values are the own ones.
    for (const std::uint32_t version : {47u, 46u, 45u, 44u, 43u}) {
        const auto old = decode_snapshot(encode_snapshot_as(s, version));
        const auto& slot = slot_of(old, 1);
        check(old.online.guest_level.none() && slot.stats.level_cap == 0 && slot.stats.grade_cap == 0 && !slot.stats.lowered() &&
                  slot.stats.real_max_hp == slot.max_hp && slot.stats.real_max_mp == slot.max_mp && slot.real_wazalist == slot.wazalist,
              "a version " + std::to_string(version) + " state has no level sync");
    }
    // The carry of a JOIN and of a co-arrival.
    PlayerCarry carry;
    carry.slot = lowered_player();
    const auto carried = encode_carry(carry);
    check(same_scale(decode_carry(carried).slot, carry.slot) && encode_carry(decode_carry(carried)) == carried, "a carry holds the slot's scale");
    for (const auto& [cap, grade] : {std::pair{-1, 0}, std::pair{1000, 30}, std::pair{33, 1000}, std::pair{33, -1}}) {
        auto bad = carry;
        bad.slot.stats.level_cap = cap;
        bad.slot.stats.grade_cap = grade;
        check(refused([&] { return decode_carry(encode_carry(bad)); }), "a carry with a cap outside the levels is refused");
    }
    // The barrier's rules.
    BarrierResult barrier;
    barrier.decision = Decision::new_instance;
    barrier.slot_map = {0, 1, -1, -1};
    barrier.co_arrivals.push_back({2, carry});
    barrier.rules.enabled = true;
    barrier.rules.guest_level = kOrder;
    const auto b = encode_barrier(barrier);
    const auto bb = decode_barrier(b);
    check(bb.rules == barrier.rules && bb.rules.guest_level == kOrder && same_scale(bb.co_arrivals[0].second.slot, carry.slot) && encode_barrier(bb) == b,
          "a barrier holds the order and a co-arrival's scale");
}

void carries_and_barriers() {
    PlayerCarry carry;
    carry.slot = sample_player("p_vmon", 20);
    carry.slot.devices.push_back({0, 4, false, 2, 10, true});
    carry.chip.stage = "stag0102";
    carry.chip.bits = 99;
    carry.personal.gate_stage_name = "stag0203";
    carry.personal.gate_stage_no = 1;
    carry.personal.flags = {{24, 1}};
    carry.record = {1, 2, 3};
    carry.slot.boxes_opened = 0xABCDEF; // (0.2.6: the loot boxes opened travel with the slot)
    const auto bytes = encode_carry(carry);
    const auto back = decode_carry(bytes);
    check(back.slot.boxes_opened == 0xABCDEF, "the carry's boxes opened");
    check(back.slot.digimon == "p_vmon" && back.slot.stats.level == 20 && back.slot.name == carry.slot.name, "the carry's slot");
    check(back.slot.devices.size() == 1 && back.slot.devices[0].favorite, "favorite: the mark follows a stage transfer");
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
    barrier.own_dungeon = DungeonState{101, {{119, 1}}, "dng101b2", 1};
    barrier.rules.enabled = true;
    barrier.rules.scoped_scenes = true;
    barrier.rules.equip_any = 0b0100;
    barrier.rules.bonus = kFestival;
    const auto b = encode_barrier(barrier);
    const auto bb = decode_barrier(b);
    check(bb.decision == Decision::new_instance && bb.slot_map == barrier.slot_map && bb.own_slot == 1, "the barrier's decision and slots");
    check(bb.co_arrivals.size() == 1 && bb.co_arrivals[0].first == 2 && bb.co_arrivals[0].second.slot.digimon == "p_vmon", "co-arrivals");
    check(bb.story && bb.story->flags[5] == 1 && bb.story->revision == 7 && bb.dropped.flags == barrier.dropped.flags, "story fields");
    check(bb.rules == barrier.rules && bb.own_dungeon == barrier.own_dungeon, "rules, the own dungeon");
    check(encode_barrier(bb) == b, "barrier bytes are stable");
    barrier.bridge = (1u << 25) | (1u << 13);
    const auto marked = encode_barrier(barrier);
    check(marked.size() == b.size() + 4 && decode_barrier(marked).bridge == barrier.bridge && !bb.bridge,
          "only a bridge transition extends the pending barrier");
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
    std::set<int> context_flags, personal_flags;
    int context_others = 0;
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
        if (cls == "context" && kind != "flag") ++context_others;
        if (cls == "personal" && kind == "flag") personal_flags.insert(index);
        if (cls == "personal" && kind == "gatestage") gatestage_personal = true;
    }
    const auto& t = session_value_tables();
    auto as_set = [](const std::vector<std::int32_t>& v) { return std::set<int>(v.begin(), v.end()); };
    check(as_set(t.context_flags) == context_flags, "context flags match the census file");
    check(context_others == 0, "no counter and no folder entry is a context value");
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
    const auto hash = engine.net_fingerprint();
    engine.set_bonus_rates(kFestival);
    check(engine.online().bonus == BonusRates{} && engine.net_fingerprint() == hash, "no event in an offline engine");
    engine.set_guest_level(kOrder);
    check(engine.online().guest_level.none() && engine.net_fingerprint() == hash && engine.wanted_level_cap(1) == LevelCap{},
          "no level sync in an offline engine");
    check(engine.pad_reader_slot(0, 2) == 0 && engine.pad_reader_slot(3, -1) == 3, "offline the pad reader is the index");
    check(engine.leader() == 0, "offline the leader is slot 0");
    check(!engine.pending_stage(), "no pending stage");
    check(engine.snapshot_bytes(SnapshotForm::raw).empty(), "no snapshot before the first load");
}

void rules_cheats_and_resets() {
    Engine engine{dw4::MountedResources{}};
    engine.cheats().god = true;
    engine.cheats().exp_rate = 300;
    engine.cheats().randomizer = dw4::engine::randomizer::legacy_run(77, false, 1, 0);
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 1;
    check(!engine.cheats().fast_loading, "the original load timing offline");
    engine.set_online(rules);
    check(!engine.cheats().god && engine.cheats().exp_rate == 100, "online: no cheats, no rebalancing");
    check(engine.cheats().fast_loading, "online: always fast loading, whatever was set before");
    check(engine.cheats().randomizer.seed == 77 && engine.cheats().randomizer.enemies() == 1, "online: the room's randomizer stays");
    check(!engine.console_reset().enabled(), "online: no console reset");
    const auto hash = engine.net_fingerprint();
    engine.set_bonus_rates(BonusRates{});
    check(engine.net_fingerprint() == hash, "neutral rates leave the peer check as it was");
    engine.set_bonus_rates(kFestival);
    std::set<std::uint64_t> hashes{hash, engine.net_fingerprint()};
    check(hashes.size() == 2, "a live event participates in the peer check");
    // Nothing else shows a difference in time: an own hash for every field.
    for (const auto& [name, rates] : each_field_changed()) {
        engine.set_bonus_rates(rates);
        check(engine.online().bonus == rates && hashes.insert(engine.net_fingerprint()).second, std::string("the peer check sees the event's ") + name);
    }
    for (const auto& rates : kInvalidRates) {
        engine.set_bonus_rates(rates);
        check(!rates.valid() && engine.online().bonus == BonusRates{} && engine.net_fingerprint() == hash,
              "invalid event rates restore the original peer state");
    }
    // The level sync's order the same way, and the slots' own scale with it.
    engine.set_guest_level(GuestLevel{});
    check(engine.net_fingerprint() == hash, "no order leaves the peer check as it was");
    engine.set_guest_level(kOrder);
    check(engine.online().guest_level == kOrder && hashes.insert(engine.net_fingerprint()).second, "an order participates in the peer check");
    for (const auto& [name, order] : kOtherOrders) {
        engine.set_guest_level(order);
        check(engine.online().guest_level == order && hashes.insert(engine.net_fingerprint()).second, std::string("the peer check sees the order's ") + name);
    }
    for (const auto& order : kInvalidOrders) {
        engine.set_guest_level(order);
        check(engine.online().guest_level.none() && engine.net_fingerprint() == hash, "an invalid order is none");
    }
    {
        auto& slot = engine.get<GameSystem>()->players[1];
        const auto before = slot;
        slot = lowered_player();
        const auto lowered = engine.net_fingerprint();
        check(hashes.insert(lowered).second, "a capped slot participates without an order (until its next step)");
        for (int* value : {&slot.stats.level_cap, &slot.stats.grade_cap, &slot.max_hp, &slot.max_mp, &slot.stats.real_max_hp, &slot.stats.real_max_mp,
                           &slot.stats.tsuyosa, &slot.stats.mamori}) {
            ++*value;
            check(hashes.insert(engine.net_fingerprint()).second, "the peer check sees every number of a slot's scale");
            --*value;
        }
        check(engine.net_fingerprint() == lowered, "and nothing else changed it");
        slot = before;
        check(engine.net_fingerprint() == hash, "without the cap as before");
    }
    engine.set_equip_any(0, true);
    engine.set_equip_any(1, true);
    check(engine.online().equip_any == 1, "an empty slot cannot inherit a grant");
    engine.set_reset_enabled(true);
    std::array<PadSample, 4> pads{};
    engine.step(pads);
    check(!engine.console_reset().enabled(), "an online step switches the console reset off again");
    // The F1 menu's Cheats tab after set_online (SEAMLESS.md 9.1.10): the
    // next online step turns them off again, the randomizer stays.
    engine.cheats().god = engine.cheats().infinite_mp = engine.cheats().one_hit = true;
    engine.cheats().damage_dealt = 500;
    engine.cheats().fast_loading = false; // (F1's Loading row and the presets wrote it before 0.3.0)
    engine.step(pads);
    check(engine.cheats().fast_loading, "an online step switches fast loading on again, before a load latches it");
    check(!engine.cheats().god && !engine.cheats().infinite_mp && !engine.cheats().one_hit && engine.cheats().damage_dealt == 100,
          "an online step switches the cheats and the rebalancing off again");
    check(engine.cheats().randomizer.seed == 77 && engine.cheats().randomizer.enemies() == 1, "an online step keeps the room's randomizer");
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
    // Two friends of whom neither was on a quest read "is on
    // another quest". Without a board quest the context is the same for
    // everybody, whatever a dungeon, a lobby errand, a lever, a first game
    // over still to come or a finished quest left behind.
    Engine engine{dw4::MountedResources{}};
    const auto base = engine.session_context_hash();
    auto* sys = engine.get<GameSystem>();
    engine.counters()[2] = 101; // the Humid Cave's first floor; only loading the save clears it
    check(engine.session_context_hash() == base, "the dungeon last visited (COUNTER 2) keeps nobody apart");
    for (const int flag : {508, 63, 64, 71, 72}) {
        engine.flags()[flag] = 1;
        check(engine.session_context_hash() == base, "flag " + std::to_string(flag) + " keeps nobody apart");
    }
    for (const int flag : {384, 385, 386, 387, 388, 389, 409, 424, 571}) engine.flags()[flag] = 1;
    sys->flag_folder[11] = 1;
    engine.counters()[2] = 908;
    check(engine.session_context_hash() == base, "nor does anything a quest that no longer runs left behind");
    engine.flags()[150] = 1; // a dungeon flag: instance class
    engine.flags()[24] = 1;  // a lobby flag: personal
    check(engine.session_context_hash() == base, "instance and personal values are not in the context");
    check(base == 0, "no quest: 0");
    // On a quest: the quest's number and its own step, nothing else.
    std::set<std::uint64_t> seen{base};
    for (int quest = 1; quest <= 6; ++quest) {
        for (int k = 376; k <= 389; ++k) engine.flags()[k] = 0;
        engine.flags()[375 + quest] = 1;
        const auto on = engine.session_context_hash();
        check(on == std::uint64_t(2 * quest) && seen.insert(on).second, "quest " + std::to_string(quest) + " is a context of its own");
        for (const int flag : {409, 424, 571, 508, 63}) engine.flags()[flag] ^= 1;
        engine.counters()[2] = 900 + quest;
        sys->flag_folder[11] ^= 1;
        engine.flags()[quest == 6 ? 384 : 384 + quest] = 1; // (another quest's step)
        check(engine.session_context_hash() == on, "two on quest " + std::to_string(quest) + " meet");
        engine.flags()[383 + quest] = 1;
        check(seen.insert(engine.session_context_hash()).second, "quest " + std::to_string(quest) + ": who has done its step plays apart");
    }
}

// 3.7, the three personal values a field uses as well (63, 64, 508): a member
// with an errand and one without enter a stage together, play on, one is left
// alone, and both come home with what is theirs.
void rules_field_personal() {
    Engine engine{dw4::MountedResources{}};
    auto* sys = engine.get<GameSystem>();
    sys->players[0] = sample_player("p_agumon", 5);
    sys->gate_stage_name = "stag0101";
    engine.flags()[508] = 0;
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0001;
    engine.set_online(rules);
    PlayerCarry guest;
    guest.slot = sample_player("p_dorumon", 9);
    guest.slot.joined = true;
    guest.personal.gate_stage_name = "stag0302";
    guest.personal.gate_stage_no = 2;
    guest.personal.flags = {{24, 1}, {63, 1}, {508, 1}};
    guest = decode_carry(encode_carry(guest));
    std::array<PadSample, 4> pads{};
    const auto go = [&](const char* stage, const BarrierResult& barrier) {
        engine.request_stage(stage);
        engine.set_barrier(barrier);
        for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
        check(!engine.barrier_set(), std::string("the barrier into ") + stage + " applied");
    };
    const auto is = [&](int flag) { return engine.flags().count(flag) ? int(engine.flags()[flag]) : 0; };
    BarrierResult together;
    together.decision = Decision::new_instance;
    together.slot_map = {0, -1, -1, -1};
    together.co_arrivals.push_back({1, guest});
    together.own_slot = 1;
    together.rules.enabled = true;
    go("stag0202", together);
    check(engine.session_context_hash() == 0, "no quest");
    check(is(63) == 1 && is(64) == 0 && is(508) == 1, "the errand and the explanation are on for both who enter together");
    check(!engine.personal_session(0).flags.count(63) || engine.personal_session(0).flags.at(63) == 0, "slot 0 still has no errand of its own");
    check(is(24) == 0, "a lobby flag stays with its member");
    // The errand ends in the field (gene05's FLGset): for everybody who is there.
    engine.flags()[63] = 0;
    engine.online_personal_flag_set(63, 0);
    engine.online_personal_flag_set(150, 1); // (not one of the three)
    check(engine.personal_session(1).flags.at(63) == 0 && !engine.personal_session(1).flags.count(150), "the member's own errand is done too");
    // Slot 0 leaves, slot 1 goes on alone and is slot 0 there: its own values, not those of the group it joined.
    engine.online_remove_player(0);
    BarrierResult alone;
    alone.decision = Decision::new_instance;
    alone.slot_map = {-1, 0, -1, -1};
    alone.own_slot = 0;
    alone.rules.enabled = true;
    go("stag0201", alone);
    check(engine.online().present == 1 && sys->players[0].digimon == "p_dorumon", "one member goes on");
    check(sys->gate_stage_name == std::optional<std::string>("stag0302") && sys->gate_stage_no == 2 && is(24) == 1 && is(508) == 1 && is(63) == 0,
          "alone again: the own gate stage, lobby flags and explanation");
    engine.set_online(OnlineRules{});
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
    check(!link.join_player(3, std::vector<std::uint8_t>{1, 2, 3}, 0, kJoinSpawnEntrance) && !sys->players[3].joined, "a damaged JOIN carry is dropped");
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

// Protocol 58: a guest's return home. The gate stage it brings along stays
// only when its own story has opened that area: the lobby's return mat would
// lead there otherwise.
void return_mat_of_a_guest() {
    namespace o = dw4::game::online;
    namespace w = o::wire;
    check(o::gate_area("stag0202") == 2 && o::gate_area("stag0301") == 3 && o::gate_area("dng401b1") == 4 && o::gate_area("STAG0101") == 1 &&
              o::gate_area("Player") == 0 && o::gate_area("GateOff") == 0 && o::gate_area("stagML11") == 0 && o::gate_area("stag") == 0 &&
              o::gate_area("") == 0,
          "return mat: the areas");
    struct Case {
        const char* gate;
        int phase;    // of the own story
        bool replace; // the way home from an instance
        bool kept;
    };
    for (const Case& c : {Case{"stag0202", 2, true, false}, Case{"stag0202", 3, true, false}, Case{"stag0202", 4, true, true},
                          Case{"dng301b1", 4, true, false}, Case{"stag0301", 5, true, true}, Case{"stag0402", 5, true, false},
                          Case{"stag0402", 6, true, true}, Case{"stag0101", 1, true, true}, Case{"Player", 2, true, true},
                          Case{"GateOff", 2, true, true}, Case{"stag0202", 2, false, true}}) {
        const std::string what = std::string("return mat: ") + c.gate + " with phase " + std::to_string(c.phase);
        Engine engine{dw4::MountedResources{}};
        auto* sys = engine.get<GameSystem>();
        sys->players[0] = sample_player("p_agumon", 30);
        sys->gate_stage_name = "stag0303"; // the host's
        sys->gate_stage_no = 1;
        o::EngineHooks hooks;
        hooks.engine = [&]() -> Engine& { return engine; };
        o::GameEngineLink link(hooks, {});
        link.start_online(0, 0b0001);
        PlayerCarry carry;
        carry.slot = sample_player("p_dorumon", 7);
        carry.personal.gate_stage_name = c.gate;
        carry.personal.gate_stage_no = 2;
        w::BarrierOk arrive;
        arrive.decision = w::Decision::new_instance;
        arrive.slot_map = {0, -1, -1, -1};
        arrive.co_arrivals.push_back({1, 5, encode_carry(carry)});
        arrive.mode = w::Mode::sealed;
        engine.request_stage("stagxx01");
        link.set_barrier(arrive);
        std::array<PadSample, 4> pads{};
        for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
        link.set_split_identity(1); // (this machine: the guest in slot 1)
        RoomStory own;
        const auto flags = story::phase_flags();
        own.flags[std::size_t(flags[std::size_t(c.phase - 1)])] = 1;
        w::BarrierOk home;
        home.decision = w::Decision::dissolve;
        home.slot_map = {-1, 0, -1, -1};
        home.mode = w::Mode::hub;
        home.story_revision = 3;
        home.story = story::encode_story(own);
        home.story_mode = c.replace ? w::StoryMode::replace : w::StoryMode::merge;
        engine.request_stage("stagml11");
        link.set_barrier(home);
        for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
        check(!engine.barrier_set() && sys->players[0].digimon == "p_dorumon", what + ": at home");
        if (c.kept) check(sys->gate_stage_name == std::optional<std::string>(c.gate) && sys->gate_stage_no == 2, what + ": kept");
        else check(!sys->gate_stage_name && !engine.personal_session(0).gate_stage_name, what + ": forgotten");
        engine.set_online(OnlineRules{});
    }
}

// 3.7: the dungeon a member was in last (COUNTER 2 and the dungeon flags
// 100-299) belongs to a world, as the story does. A guest neither takes the
// host's home (a cleared cave stayed cleared there: no boss, no key item) nor
// brings its own along, and finds its own as it left it.
void dungeon_of_the_own_world() {
    namespace o = dw4::game::online;
    namespace w = o::wire;
    using Flags = std::map<int, int>;
    struct World {
        int number;
        Flags flags;
    };
    std::array<PadSample, 4> pads{};
    struct Member {
        Engine engine{dw4::MountedResources{}};
        o::EngineHooks hooks;
        std::unique_ptr<o::GameEngineLink> link;
        GameSystem* sys = engine.get<GameSystem>();
        Member() {
            sys->players[0] = sample_player("p_agumon", 30);
            hooks.engine = [this]() -> Engine& { return engine; };
            link = std::make_unique<o::GameEngineLink>(hooks, o::RoomSettings{});
            link->start_online(0, 0b0001);
        }
        ~Member() { engine.set_online(OnlineRules{}); }
        void set(const World& world) { // (what a stage's scripts or a JOIN's snapshot leave in the engine)
            for (int f = 100; f < 300; ++f) engine.flags().erase(f);
            for (const auto& [flag, value] : world.flags) engine.flags()[flag] = std::uint8_t(value);
            engine.counters()[2] = world.number;
        }
        bool holds(const World& world) {
            for (int f = 100; f < 300; ++f) {
                const auto found = engine.flags().find(f);
                const auto expected = world.flags.find(f);
                if ((found == engine.flags().end() ? 0 : int(found->second)) != (expected == world.flags.end() ? 0 : expected->second)) return false;
            }
            return engine.counters()[2] == world.number;
        }
    };
    RoomStory story;
    story.flags[std::size_t(story::phase_flags()[6])] = 1;
    story.revision = 3;
    const auto go = [&](Member& m, const char* stage, w::Decision decision, w::StoryMode mode, std::uint32_t wid) {
        w::BarrierOk ok;
        ok.decision = decision;
        ok.slot_map = {0, -1, -1, -1};
        ok.mode = decision == w::Decision::dissolve ? w::Mode::hub : w::Mode::solo;
        ok.story_mode = mode;
        ok.story = story::encode_story(story);
        ok.story_revision = story.revision;
        ok.wid = wid;
        m.engine.request_stage(stage);
        m.link->set_barrier(ok);
        for (int i = 0; i < 40 && m.engine.barrier_set(); ++i) m.engine.step(pads);
        check(!m.engine.barrier_set(), std::string("dungeon: the barrier into ") + stage + " applied");
    };
    const auto visit = [&](Member& m, const char* stage, std::uint32_t wid) { go(m, stage, w::Decision::new_instance, w::StoryMode::replace, wid); };
    const auto home = [&](Member& m) { go(m, "stagml11", w::Decision::dissolve, w::StoryMode::replace, 0); };
    const World beaten{101, {{102, 1}, {119, 1}}}; // the Humid Cave without its boss
    const World none{0, {}};
    const World started{205, {{101, 1}, {110, 1}, {280, 1}}}; // on the way through another dungeon
    {
        Member m;
        visit(m, "stag0101", 7);
        m.set(beaten); // (joined the host there)
        home(m);
        check(m.holds(none), "dungeon: the host's cleared cave stays with the host");
        go(m, "stag0101", w::Decision::new_instance, w::StoryMode::merge, 8);
        m.set(beaten);
        go(m, "stagml11", w::Decision::dissolve, w::StoryMode::merge, 0);
        check(m.holds(beaten), "dungeon: the own cave stays cleared for its host");
    }
    {
        Member m;
        m.set(started);
        visit(m, "stag0201", 7);
        check(m.holds(none), "dungeon: the own dungeon does not come along into the host's world");
        visit(m, "stag0101", 9); // (another host's, without a stop at home)
        m.set(beaten);
        home(m);
        check(m.holds(started), "dungeon: the own one is there again as it was left");
        m.set(none);
        home(m);
        check(m.holds(none), "dungeon: given back once");
    }
    {
        // The gate disc used in the host's dungeon: the lobby's return mat
        // leads to that later floor, which clears no flags itself.
        for (const bool own : {false, true}) {
            Member m;
            m.set(own ? World{102, {{130, 1}}} : started);
            m.sys->gate_stage_name = "GateOff";
            m.sys->gate_stage_no = -1;
            visit(m, "stag0102", 7);
            m.set({102, {{101, 1}, {150, 1}}});
            m.sys->gate_stage_name = "dng102b3";
            m.sys->gate_stage_no = 1;
            home(m);
            check(m.sys->gate_stage_name == std::optional<std::string>("dng102b3"), "dungeon: the gate disc's floor");
            check(m.holds(own ? World{102, {{130, 1}}} : World{102, {}}),
                  own ? "dungeon: the own run of that dungeon" : "dungeon: a new run of that dungeon, not the flags of another one");
        }
        Member m;
        m.sys->gate_stage_name = "dng102b2"; // the own gate disc, before the visit
        m.set(started);
        visit(m, "stag0101", 7);
        m.set(beaten);
        home(m);
        check(m.holds(started), "dungeon: an own gate disc from before changes nothing");
        visit(m, "dng102b2", 7);
        check(m.holds({102, {}}), "dungeon: a guest who enters a later floor first starts that dungeon");
    }
    {
        // Following into another world must not lose a pending
        // Undead Yard run, even across a second replacement snapshot.
        Member m;
        for (const int flag : {377, 409}) m.engine.flags()[flag] = 1;
        m.set(started);
        visit(m, "stag0201", 7);
        for (const int flag : {377, 409}) m.engine.flags().erase(flag);
        m.set(beaten);
        visit(m, "stag0101", 9);
        home(m);
        check(m.engine.session_context_hash() == 4 && m.engine.flag_on(409) && m.holds(started),
              "yard: the guest's pending quest survives an unrelated visit");
    }
    {
        // A member already back at the Digi-Elf can help without
        // replacing its unclaimed result, even in the same dungeon.
        Member m;
        home(m);
        for (const int flag : {377, 385, 409}) m.engine.flags()[flag] = 1;
        m.engine.counters()[3] = 278;
        m.set({902, {{105, 1}}});
        visit(m, "dngq2b2e", 7);
        m.set({902, {{108, 1}}});
        m.engine.counters()[3] = 179;
        m.engine.counters()[4] = 100;
        home(m);
        check(m.engine.session_context_hash() == 5 && m.engine.counter(3) == 278 && m.engine.counter(4) == 0 &&
                  m.holds({902, {{105, 1}}}),
              "yard: helping cannot replace an outstanding result or its dungeon");
    }
    {
        // A board quest comes home with its member, and its dungeon with it:
        // the game over of quests 2 and 6 asks COUNTER 2 whether it ends the quest.
        Member m;
        for (const int flag : {377, 385, 409}) m.engine.flags()[flag] = 1;
        const World quest{902, {{105, 1}}};
        m.set(quest);
        visit(m, "stag0401", 7);
        check(m.holds(quest), "dungeon: the running quest's own comes along");
        home(m);
        check(m.holds(quest) && m.engine.session_context_hash() == 5, "dungeon: and home again");
        for (const int flag : {377, 385, 409}) m.engine.flags()[flag] = 0;
        visit(m, "stag0101", 7);
        m.set(beaten);
        home(m);
        check(m.holds(quest), "dungeon: a finished quest's is one like any other");
    }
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
// data): the redirects of a parked DISSOLVE and a staff JOIN, with the generate point;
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
        // The local way home of a member that stands at a gate whose instance is gone: the pending stage and point become the lobby's,
        // before the BARRIER, and the load goes there.
        Engine engine{dw4::MountedResources{}};
        o::EngineHooks hooks;
        hooks.engine = [&]() -> Engine& { return engine; };
        o::GameEngineLink link(hooks, {});
        check(!link.pending_home(), "no way home outside the online world");
        link.start_online(0, 1);
        check(!link.pending_home() && !link.pending_stage(), "none without a pending stage");
        engine.request_stage("stag0102");
        engine.get<PlayerPointManager>()->set_point_no(1);
        check(link.pending_home() && link.pending_stage() == "stagml11" && link.pending_point() == 3, "the pending stage is the lobby's, point 3");
        w::BarrierOk home;
        home.decision = w::Decision::dissolve;
        home.slot_map = {0, -1, -1, -1};
        home.stage = "stagml11";
        home.point = 3;
        link.set_barrier(home);
        for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
        check(!engine.barrier_set() && engine.stage_snapshot() && engine.stage_snapshot()->stage == "stagml11" && engine.stage_snapshot()->point_no == 3,
              "the load goes home");
        engine.set_online(OnlineRules{});
    }
    {
        // A staff JOIN parks the HOME request while the destination is loading.
        Engine engine{dw4::MountedResources{}};
        o::EngineHooks hooks;
        hooks.engine = [&]() -> Engine& { return engine; };
        o::GameEngineLink link(hooks, {});
        link.start_online(0, 1);
        engine.request_stage("stagml11");
        w::BarrierOk solo;
        solo.decision = w::Decision::new_instance;
        solo.wid = 9;
        solo.slot_map = {0, -1, -1, -1};
        solo.stage = solo.redirect_stage = "dng101b1";
        solo.point = solo.redirect_point = 2;
        link.set_barrier(solo);
        check(engine.pending_stage() && *engine.pending_stage() == "stagml11", "a normal NEW never redirects a HOME");
        link.set_barrier(solo, true);
        check(engine.pending_stage() && *engine.pending_stage() == "dng101b1" && engine.get<PlayerPointManager>()->point_no() == 2,
              "a redirected JOIN loads the destination instance's stage and generate point");
        for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
        check(!engine.barrier_set() && engine.stage_snapshot() && engine.stage_snapshot()->stage == "dng101b1" &&
                  engine.stage_snapshot()->point_no == 2,
              "the fallback solo stage matches the redirected JOIN");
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
        o::GameEngineLink link(hooks, own);
        link.start_online(0, 0b0001);
        check(engine.cheats().fast_loading, "fast loading from the session's start (Play), without any setting");
        RoomStory host;
        host.flags[4] = 1;
        host.flags[19] = 1;
        host.folder[2] = 1;
        host.counters[7] = 5;
        host.revision = 9;
        o::RoomSettings hs;
        hs.difficulty = 3;
        hs.camera_mode = 1;
        hs.light_mode = 0;
        hs.run = {4242, 2, 281};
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
        check(ok.settings.fast == 1, "the settings block says fast loading");
        ok.settings.fast = 0; // (a relay that would pass an old preference on)
        engine.request_stage("stag0201");
        link.set_barrier(ok);
        check(sys->difficulty == 3 && sys->camera_mode == 1 && sys->light_mode == 0 && engine.cheats().randomizer.seed == 4242,
              "a Normal guest takes the host's Ultimate randomizer at BARRIER_OK, before the module reload");
        check(engine.cheats().fast_loading, "a guest's load is a fast one, whatever the settings block says");
        // The host's own engine runs with its own settings, whatever it chose
        // for the item drops; the guest's with those of the BARRIER_OK, also
        // those of a relay that would still pass the choice on.
        auto chosen = hs;
        chosen.rand_drops = true;
        Cheats hosts;
        o::apply_room_cheats(chosen, hosts);
        const auto equal = [&](const Cheats& c) {
            return c.randomizer == hosts.randomizer;
        };
        check(hosts.randomizer.places() && !hosts.randomizer.starts() && hosts.randomizer.seed == 4242 && equal(engine.cheats()), "a guest's engine runs the host's randomizer, with the host's loot");
        ok.settings = o::to_wire(chosen);
        link.set_barrier(ok);
        check(equal(engine.cheats()), "the same with the choice still in the BARRIER_OK");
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
        check(sys->difficulty == 0 && sys->camera_mode == 0 && sys->light_mode == 1 && engine.cheats().randomizer.seed == 0,
              "the own modes and cheats back at the DISSOLVE (before the module reload)");
        check(engine.cheats().fast_loading, "the way home loads fast too");
        check(engine.redirect_pending_stage("stagml11", 3), "a not-in-step guest's barrier into stagML02 is redirected home");
        for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step(pads);
        check(engine.flags().at(2) == 1 && engine.flags().at(4) == 0 && sys->flag_folder.at(2) == 0 && engine.counters().at(7) == 0 &&
                  engine.stage_snapshot()->stage == "stagml11",
              "home on the own story, in the lobby");
        engine.set_online(OnlineRules{});
    }
    {
        // M1: a restore keeps the snapshot's cheats; the member's own settings
        // no longer go over them. Fast loading is the online rule's: on after a
        // restore, also from a snapshot that says otherwise.
        std::vector<std::uint8_t> bytes;
        {
            Engine host{dw4::MountedResources{}};
            OnlineRules rules;
            rules.enabled = true;
            rules.present = 1;
            host.set_online(rules);
            host.cheats().randomizer = {777, 2, 9};
            host.get<GameSystem>()->difficulty = 3;
            host.cheats().fast_loading = false;
            host.request_stage("stagxx01");
            for (int i = 0; i < 40 && !host.stage_snapshot(); ++i) host.step(pads);
            check(host.stage_snapshot() && host.stage_snapshot()->cheats.fast_loading && host.fast_loading(), "an online load latches fast loading");
            auto snapshot = *host.stage_snapshot();
            snapshot.cheats.fast_loading = false;
            bytes = encode_snapshot(snapshot, SnapshotForm::raw);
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
        own.run = {778, 2, 265};
        o::GameEngineLink wrong(hooks, own);
        check(!wrong.restore(bytes) && !holder, "a different world is refused before replacing the engine");
        own.run = {777, 2, 265};
        o::GameEngineLink link(hooks, {});
        w::BarrierOk selected;
        selected.wid = 7;
        selected.decision = w::Decision::join;
        selected.settings = o::to_wire(own);
        selected.settings.difficulty = 2;
        link.expect_world(selected);
        check(!link.restore(bytes) && !holder, "Ultimate state refused in Very Hard with the same randomizer");
        selected.settings.difficulty = 3;
        link.expect_world(selected);
        holder.emplace(dw4::MountedResources{});
        check(!bytes.empty() && link.restore(bytes) && holder->get<GameSystem>()->difficulty == 3,
              "the guest can restore the selected Ultimate world from Normal");
        check(holder->cheats().randomizer.seed == 777 && holder->cheats().randomizer.enemies() == 2 && holder->cheats().randomizer.places(),
              "a restore keeps the snapshot's cheats (M1)");
        check(holder->cheats().fast_loading, "a restore into an online world loads fast");
        link.start_online(1, 0b0011);
        check(holder->cheats().randomizer.seed == 777 && holder->cheats().fast_loading, "also after the session's start_online");
        holder->set_online(OnlineRules{});
        w::BarrierOk detached;
        detached.decision = w::Decision::new_instance;
        detached.story_mode = w::StoryMode::merge;
        link.expect_world(detached);
        const o::VisitRules fallback;
        check(link.restore(bytes, &fallback) && holder->get<GameSystem>()->difficulty == 3 && holder->cheats().randomizer.seed == 777,
              "a failed join keeps the guest's local load of the former host world until DISSOLVE");
        detached.decision = w::Decision::dissolve;
        link.expect_world(detached);
        check(!link.restore(bytes), "after DISSOLVE the former host's randomizer is no longer accepted");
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

// The link's restore (docs/ROLLBACK_D1.md): the snapshot crosses as bytes, which
// the new engine reads itself. Damaged ones are refused while the running engine
// still stands and stays as it was; good ones give a new engine with the same
// load. The host commits once for whatever moved the engine (take_engine_moved).
std::vector<std::pair<std::string, std::vector<std::uint8_t>>> damaged_snapshots(const std::vector<std::uint8_t>& bytes) {
    auto head = bytes, longer = bytes;
    head[0] ^= 0xFF;
    longer.push_back(0);
    return {{"no bytes", {}},
            {"half of the bytes", {bytes.begin(), bytes.begin() + std::ptrdiff_t(bytes.size() / 2)}},
            {"another head", std::move(head)},
            {"a byte too many", std::move(longer)}};
}

void restore_through_the_link() {
    namespace o = dw4::game::online;
    std::optional<Engine> holder;
    int made = 0;
    o::EngineHooks hooks;
    hooks.engine = [&]() -> Engine& { return *holder; };
    hooks.fresh_engine = [&] {
        holder.reset();
        holder.emplace(dw4::MountedResources{});
        ++made;
    };
    hooks.fresh_engine();
    holder->get<GameSystem>()->players[0] = sample_player("p_agumon", 7);
    o::GameEngineLink link(hooks, {});
    link.start_online(0, 0b0001);
    holder->flags()[24] = 1;
    holder->request_stage("stagxx01");
    std::array<PadSample, 4> pads{};
    check(!link.take_engine_moved(), "link restore: nothing moved the engine yet");
    for (int i = 0; i < 40 && !holder->stage_snapshot(); ++i) link.replay_step(pads);
    check(link.take_engine_moved() && !link.take_engine_moved(), "link restore: replayed steps ask for one commit");
    const auto bytes = link.snapshot_bytes(false);
    const auto canonical = link.snapshot_bytes(true);
    check(!bytes.empty(), "link restore: the running stage has a snapshot");
    check(holder->flags().count(24) != 0, "link restore: the flag set before the load");
    // (Something no snapshot holds: a new engine would not have it.)
    holder->flags()[25] = 1;
    const auto frame = holder->frame();
    const auto fingerprint = link.net_fingerprint();
    for (const auto& [what, damaged] : damaged_snapshots(bytes)) {
        check(!link.restore(damaged), "link restore: refused with " + what);
        check(made == 1 && !link.take_engine_moved(), "link restore: the running engine still stands (" + what + ")");
        check(holder->frame() == frame && holder->flags().count(25) && link.net_fingerprint() == fingerprint && link.snapshot_bytes(false) == bytes,
              "link restore: the running engine is untouched (" + what + ")");
    }
    check(link.restore(bytes) && made == 2, "link restore: a new engine takes the snapshot");
    check(link.take_engine_moved(), "link restore: a restore asks for a commit");
    check(!holder->flags().count(25) && holder->flags().count(24) && holder->get<GameSystem>()->players[0].digimon == "p_agumon",
          "link restore: the snapshot's state, nothing of the old engine");
    check(link.snapshot_bytes(true) == canonical, "link restore: the new engine's own load equals the old one's");
    holder->set_online(OnlineRules{});
}

// A failed join (6.6): the client's own load ran with the JOIN's answer, and
// the BARRIER_OK that ends the join names the rules of its own stage group.
// GameEngineLink::restore puts them into the snapshot, so the running engine,
// the snapshot it uploads and an engine that starts from the upload agree, and
// the upload is the one of a load whose BARRIER_OK had named them at once.
void restore_with_rules() {
    namespace w = dw4::game::online::wire;
    namespace o = dw4::game::online;
    const std::array<PadSample, 4> pads{};
    std::optional<Engine> holder;
    o::EngineHooks hooks;
    hooks.engine = [&]() -> Engine& { return *holder; };
    hooks.fresh_engine = [&] {
        holder.reset();
        holder.emplace(dw4::MountedResources{});
    };
    o::GameEngineLink link(hooks, {});
    // The own load of a member in slot 0, as set_barrier's solo NEW makes it.
    const auto load = [&](const o::VisitRules& rules) {
        hooks.fresh_engine();
        holder->get<GameSystem>()->players[0] = sample_player("p_agumon", 5);
        link.start_online(0, 1);
        holder->request_stage("stagxx01");
        w::BarrierOk ok;
        ok.decision = w::Decision::new_instance;
        ok.slot_map = {0, -1, -1, -1};
        ok.mode = w::Mode::solo;
        ok.wid = 7;
        ok.equip_any = rules.equip_any;
        ok.kuzuhamon = rules.kuzuhamon;
        ok.bonus = rules.bonus;
        ok.guest_level = rules.guest_level;
        link.set_barrier(ok);
        for (int i = 0; i < 40 && holder->barrier_set(); ++i) holder->step(pads);
        check(!holder->barrier_set() && holder->stage_snapshot(), "failed join: the own load ran");
        return link.snapshot_bytes(false);
    };
    const auto has = [&](const std::vector<std::uint8_t>& bytes, const o::VisitRules& rules) {
        const auto online = decode_snapshot(bytes).online;
        return online.bonus == rules.bonus && online.equip_any == rules.equip_any && online.guest_level == rules.guest_level;
    };
    const auto runs = [&](const o::VisitRules& rules) {
        return holder->online().bonus == rules.bonus && holder->online().equip_any == rules.equip_any && holder->online().guest_level == rules.guest_level;
    };
    const o::VisitRules none, event{0, kFestival}, granted{1, {}}, both{1, kFestival};
    // The level sync: the own fallback load has nobody exempt, the group's host is in slot 1.
    const o::VisitRules alone{0, {}, kOrder.exempting(GuestLevel::no_slot)}, guest{0, {}, kOrder.exempting(1)}, all{1, kFestival, kOrder.exempting(1)};
    for (const auto& [before, after] : {std::pair{none, event}, std::pair{none, granted}, std::pair{none, both}, std::pair{both, none}, std::pair{none, guest},
                                        std::pair{alone, guest}, std::pair{alone, none}, std::pair{none, all}, std::pair{all, none}}) {
        const auto direct = load(after);
        const auto fallback = load(before);
        check(has(fallback, before) && has(direct, after), "failed join: a load holds the rules of its BARRIER_OK");
        check(link.restore(fallback) && runs(before) && link.snapshot_bytes(false) == fallback, "a restore without rules keeps the snapshot's own");
        check(link.restore(fallback, &after), "failed join: the fallback restores");
        link.start_online(0, 1);
        const auto upload = link.snapshot_bytes(false);
        check(runs(after), "failed join: the engine runs with the rules of the BARRIER_OK");
        check(has(upload, after), "failed join: the uploaded snapshot holds them");
        check(upload == direct, "failed join: the upload equals the snapshot of a load that had them at once");
        std::vector<std::uint64_t> first;
        for (int i = 0; i < 30; ++i) {
            holder->step(pads);
            first.push_back(holder->net_fingerprint());
        }
        // The next member: a fresh engine from the upload, the same steps.
        check(link.restore(upload) && runs(after), "failed join: a joiner restores the upload");
        bool equal = true;
        for (const auto fingerprint : first) {
            holder->step(pads);
            equal = equal && holder->net_fingerprint() == fingerprint;
        }
        check(equal, "failed join: the joiner's fingerprints equal the first member's");
    }
    // Checked by the engine as at every other way in.
    const auto fallback = load(none);
    const o::VisitRules absent{0b0110, {}};
    check(link.restore(fallback, &absent) && runs(none) && has(link.snapshot_bytes(false), none), "no grant for an absent slot");
    for (const auto& rates : kInvalidRates) {
        const o::VisitRules invalid{1, rates};
        check(link.restore(fallback, &invalid) && runs(granted) && has(link.snapshot_bytes(false), granted), "invalid event rates count as none");
    }
    for (const auto& order : kInvalidOrders) {
        const o::VisitRules invalid{1, {}, order};
        check(link.restore(fallback, &invalid) && runs(granted) && has(link.snapshot_bytes(false), granted), "an invalid level sync order counts as none");
    }
    check(!link.restore(std::span(fallback).first(fallback.size() / 2), &event), "damaged bytes stay damaged with rules");
    const o::VisitRules form_grant{0, {}, {}, 1};
    const auto authorized = load(form_grant);
    check(holder->extra_forms_enabled(0) && !holder->extra_forms_enabled(1),
          "the relay's form grant applies to the host without an asset pack");
    holder->flags()[7] = 123;
    check(!link.restore(authorized) && !link.restore(authorized, nullptr, 2) && holder->flags()[7] == 123,
          "a donor cannot grant itself or another seat and the running engine remains intact");
    auto offline = decode_snapshot(authorized);
    offline.online = {};
    check(!link.restore(encode_snapshot(offline), nullptr, 1) && holder->flags()[7] == 123,
          "an offline form snapshot is rejected before replacing the running engine");
    check(link.restore(authorized, nullptr, 1) && holder->extra_forms_enabled(0) && link.snapshot_bytes(false) == authorized,
          "a relay-approved visit restores its own grant and reproduces the upload");
    check(link.restore(fallback, &form_grant) && link.snapshot_bytes(false) == authorized,
          "a fresh grant on a local fallback is included before the replacement snapshot is taken");
    holder->set_online(OnlineRules{});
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
        bool followed{};            // it has a source in the stage (far sounds, SoundManager::followed_sounds)
        bool in{}, out{};           // this machine wanted it at some step / did not at some step
        std::vector<SoundOrigin> origins;
        bool caused_by(int slot) const {
            for (const auto& o : origins)
                if (o.members & (1u << slot)) return true;
            return false;
        }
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
        for (auto& f : sound->followed_sounds()) {
            auto& s = sounds[f.serial];
            s.followed = true;
            (f.wanted ? s.in : s.out) = true;
            s.origins = std::move(f.origins);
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
    // took for another member, fails), played if it is the listener's own,
    // left out if another member's; the instance's are played, those with a
    // source in the stage only while the listener causes them or sees the
    // source (far sounds).
    std::string verdicts(int& own_heard, int& other_dropped, int& instance_heard) const {
        std::string wrong;
        own_heard = other_dropped = instance_heard = 0;
        for (const auto& [serial, s] : sounds) {
            if (!s.heard && !s.dropped) continue;
            bool allowed_in = s.owner < 0 || s.owner == listener, allowed_out = !allowed_in;
            if (s.owner < 0 && s.followed) {
                allowed_in = s.in;
                allowed_out = s.out;
                if (listener >= 0 && s.caused_by(listener)) allowed_out = false;
            }
            const bool right = s.held && s.output_owner == s.owner && (!s.heard || allowed_in) && (!s.dropped || allowed_out);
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
                                                   const MembersAct& act, bool apart = false) {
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
    if (apart) {
        rules.leash_off = true;
        rules.player_cameras = rules.present;
    }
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

// Far sounds (SEAMLESS.md 5.3, docs/ROUND_FAR_SOUNDS_NOTES.md): the members of
// an instance are anywhere in the stage, and a machine plays a sound effect
// with a source in the stage only while the source is in its picture.
//
// The picture's test: a camera at the origin that looks along -z.
void far_sound_picture() {
    FrameCamera camera; // (identity view)
    const float f = 1.0f / std::tan(0.4747f), aspect = 4.0f / 3.0f, near_plane = 10.0f, far_plane = 2000.0f; // 54.4 degrees
    camera.projection = Mat4{};
    camera.projection(0, 0) = f / aspect;
    camera.projection(1, 1) = f;
    camera.projection(2, 2) = (far_plane + near_plane) / (near_plane - far_plane);
    camera.projection(2, 3) = -1.0f;
    camera.projection(3, 2) = 2.0f * far_plane * near_plane / (near_plane - far_plane);
    camera.projection(3, 3) = 0.0f;
    const float edge = 100.0f * aspect / f; // the picture's right edge 100 ahead
    const auto in = [&](float x, float y, float z, float radius = 0.0f, float margin = 0.0f, float widen = 1.0f) {
        return SoundManager::in_picture(camera, widen, {x, y, z}, radius, margin);
    };
    check(in(0, 0, -100) && in(edge * 0.99f, 0, -100) && !in(edge * 1.01f, 0, -100), "far sounds: a point in the picture, at and past its edge");
    check(in(edge * 1.04f, 0, -100, 0, 0.05f) && !in(edge * 1.06f, 0, -100, 0, 0.05f), "far sounds: the margin past the edge");
    check(in(edge + 9, 0, -100, 10) && in(0, 100 / f + 9, -100, 10), "far sounds: a source as large as it is");
    check(in(edge * 1.3f, 0, -100, 0, 0, 0.75f) && !in(edge * 1.4f, 0, -100, 0, 0, 0.75f), "far sounds: the widescreen picture shows more at the sides");
    check(!in(0, 0, 100) && !in(0, 0, 20, 10) && in(0, 0, -5, 10), "far sounds: nothing behind the eye");
    check(!in(0, 0, -2100) && in(0, 0, -1990), "far sounds: nothing past the far plane");
}

void far_sounds(const std::filesystem::path& data) {
    far_sound_picture();
    struct Level { std::uint64_t frame{}; bool wanted{}; float level{}; };
    struct Run {
        Listening ear;
        std::map<std::uint64_t, std::uint64_t> fingerprints;
        std::map<std::string, std::uint64_t> played; // the test's own sounds
        std::vector<Level> walk;                     // of the sound that leaves and comes back
        bool beside_out{};                           // member 1 stood near 0 but out of 0's picture
        float beside{};                              // how far from 0
    };
    const char* const at_start = "V<482,50,160>/V<0,180,0>";   // (stag0101: 1 waits at the recorder, 862 away from 0)
    const char* const at_recorder = "V<-380,57,-209>/V<0,180,0>";
    const char* const at_friend = "V<470,50,175>/V<0,180,0>";
    const char* const at_lever = "V<132,50,296>/V<0,180,0>";
    const char* const at_lever_away = "V<132,50,296>/V<0,0,0>";
    // A sound nobody caused (an enemy's own attack, a torch, a lift's loop) at a model of the stage.
    const auto nobodys = [](const char* model) {
        SoundOrigin origin;
        origin.model = model;
        origin.index = 0;
        return origin;
    };
    const auto digimon = [](Engine& engine, int slot) {
        const auto* ram = engine.get<ModelCtrlManager>()->player(slot);
        const auto& m = ram->node->matrix;
        return Vec3f{m(3, 0), m(3, 1) + 6.0f, m(3, 2)};
    };
    std::array<Run, 2> runs;
    for (int view = 0; view < 2; ++view) {
        auto& run = runs[std::size_t(view)];
        run.fingerprints = run_members(data, "stag0101", 2, 2120, nullptr, [&](Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads) {
            if (!frame) {
                engine.set_view_slot(view);
                return;
            }
            run.ear.step(engine);
            auto* sound = engine.get<SoundManager>();
            const auto press = [&](int slot, std::uint64_t from, std::uint64_t to, std::uint16_t button, std::uint64_t every = 60) {
                if (frame >= from && frame < to && (frame - from) % every < 3) pads[std::size_t(slot)].buttons |= button;
            };
            const auto play = [&](const char* name, SoundOrigin origin) {
                const Engine::OriginScope from(engine, std::move(origin));
                const Messenger::PortOnly port(engine.messenger());
                std::set<std::uint64_t> before;
                for (const auto& held : sound->held_sounds()) before.insert(held.serial);
                Packet packet;
                packet.strings.emplace_back(name);
                engine.messenger().send(engine, "SOUND", std::nullopt, -1, "PLAY", packet);
                for (const auto& held : sound->held_sounds())
                    if (!before.contains(held.serial) && held.name == name) run.played[std::string(name) + "@" + std::to_string(frame)] = held.serial;
            };
            if (frame == 700) {
                place_member(engine, 0, at_start);
                place_member(engine, 1, at_recorder);
            }
            // Far apart: 0 strikes, 1 talks to the recorder, both strike at
            // once, 1 opens its quick panel; sounds of no place and shared ones.
            press(0, 980, 1160, dw4::pad_button::a);
            press(1, 1000, 1225, dw4::pad_button::a);
            if (frame == 1300) place_member(engine, 1, at_lever_away);
            press(0, 1360, 1363, dw4::pad_button::a);
            press(1, 1360, 1363, dw4::pad_button::a);
            press(1, 1420, 1423, dw4::pad_button::l);
            press(1, 1460, 1463, dw4::pad_button::l);
            if (frame == 1500) play("OBJ_BUTTON_OFF", {});
            // Together, a few steps from each other.
            if (frame == 1540) place_member(engine, 1, at_friend);
            press(0, 1620, 1623, dw4::pad_button::a);
            press(1, 1660, 1663, dw4::pad_button::a);
            // A sound of member 1 that runs on while it leaves 0's picture and comes back.
            if (frame == 1720) play("z01_lift01", Engine::member_origin(1));
            if (frame == 1732) place_member(engine, 1, at_recorder);
            if (frame == 1760) place_member(engine, 1, at_friend);
            if (frame >= 1721 && frame < 1790)
                for (const auto& f : sound->followed_sounds())
                    if (f.serial == run.played["z01_lift01@1720"]) run.walk.push_back({frame, f.wanted, f.level});
            // Apart again: 1 pulls the lever, which starts the lift across the stage.
            if (frame == 1820) place_member(engine, 1, at_lever);
            press(1, 1900, 1903, dw4::pad_button::a);
            // Sounds nobody caused: the lever is nearer 0, the lift nearer 1.
            if (frame == 1990) {
                place_member(engine, 0, at_start);
                place_member(engine, 1, at_recorder);
            }
            if (frame == 2010) play("PC_JUMP", nobodys("g_lever01z01"));
            if (frame == 2030) play("PC_JUMP", nobodys("g_lift01z01"));
            // Near 0 but out of its picture (behind the camera or past an
            // edge): 1 strikes there. Every slot's camera is the same on both
            // machines, so both place member 1 alike.
            if (frame == 2050) {
                FrameCamera camera;
                engine.get<CameraManager>()->frame_camera(engine, camera, 0);
                const Vec3f at = digimon(engine, 0);
                // (The camera stands about 95 units from its Digimon; its
                // picture there is about 60 to each side.)
                bool placed = false;
                for (const float away : {70.0f, 85.0f})
                    for (int turn = 0; turn < 16 && !placed; ++turn) {
                        const float angle = float(turn) * 0.3926991f;
                        const Vec3f spot{at.x + away * std::sin(angle), at.y, at.z + away * std::cos(angle)};
                        if (SoundManager::in_picture(camera, engine.picture_widen(), spot, 12.0f, 0.3f)) continue;
                        place_member(engine, 1, ("V<" + std::to_string(int(spot.x)) + "," + std::to_string(int(at.y - 6.0f)) + "," +
                                                 std::to_string(int(spot.z)) + ">/V<0,180,0>").c_str());
                        placed = true;
                    }
            }
            if (frame == 2080) {
                FrameCamera camera;
                engine.get<CameraManager>()->frame_camera(engine, camera, 0);
                const Vec3f a = digimon(engine, 0), b = digimon(engine, 1);
                run.beside = std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
                run.beside_out = !SoundManager::in_picture(camera, engine.picture_widen(), b, 12.0f, 0.15f);
                play("PC_JUMP", Engine::member_origin(1));
            }
        }, true);
    }
    for (int view = 0; view < 2; ++view) {
        const auto& run = runs[std::size_t(view)];
        const std::string who = "far sounds, " + std::to_string(view) + "'s machine: ";
        std::cout << "  " << who;
        run.ear.print(800, 2150);
        std::cout << '\n';
        int own = 0, other = 0, instance = 0;
        const auto wrong = run.ear.verdicts(own, other, instance);
        check(wrong.empty(), who + "every sound went by its source:" + wrong);
        // `heard`: both machines or only member `cause`'s.
        const auto expect = [&](std::string_view name, std::uint64_t from, std::uint64_t to, int least, bool everyone, int cause, const std::string& what) {
            int found = 0;
            for (const auto& [serial, s] : run.ear.sounds) {
                if (!s.held || s.name != name || s.frame < from || s.frame >= to) continue;
                ++found;
                const bool should = everyone || cause == view;
                check(should ? s.heard && !s.dropped : s.dropped && !s.heard, who + what + (should ? " is heard" : " is not heard") + " (" + s.name + "@" + std::to_string(s.frame) + ")");
            }
            check(found >= least, who + what + " happened (" + std::to_string(found) + ")");
        };
        expect("PC_SUBURI07", 980, 1180, 3, false, 0, "a strike of member 0, far from 1");
        expect("WINDOW_OPEN2", 1000, 1300, 1, false, 1, "the map recorder that opens for member 1");
        expect("WINDOW_OPEN", 1000, 1300, 1, false, 1, "its talk window");
        expect("CURSOR_DECIDE", 1000, 1300, 1, false, 1, "the talk's cursor");
        expect("WINDOW_CLOSE2", 1000, 1300, 1, false, 1, "the map recorder that closes");
        expect("PC_SUBURI07", 1360, 1400, 1, true, -1, "a strike of both at once");
        expect("WINDOW_OPEN", 1420, 1490, 1, false, 1, "member 1's quick panel");
        expect("OBJ_BUTTON_OFF", 1500, 1510, 1, true, -1, "a sound that names no source");
        expect("PC_SUBURI07", 1620, 1655, 1, true, -1, "a strike of member 0 next to 1");
        expect("PC_SUBURI07", 1660, 1710, 1, true, -1, "a strike of member 1 next to 0");
        expect("OBJ_BUTTON_ON", 1900, 1950, 1, false, 1, "the lever member 1 pulls");
        expect("z01_lift01", 1900, 1980, 1, false, 1, "the lift the lever starts");
        // `heard_on`: the machine that plays it (-1 both).
        const auto expect_played = [&](const std::string& key, int heard_on, const std::string& what) {
            const auto found = run.played.find(key);
            const auto it = found == run.played.end() ? run.ear.sounds.end() : run.ear.sounds.find(found->second);
            check(it != run.ear.sounds.end() && it->second.followed, who + what + " is followed (" + key + ")");
            if (it == run.ear.sounds.end()) return;
            const auto& s = it->second;
            const bool should = heard_on < 0 || heard_on == view;
            // (What the output did while the sound ran; the entry is kept a while after, when the members move on.)
            check(should ? s.heard && !s.dropped : s.dropped && !s.heard,
                  who + what + (should ? " is heard" : " is not heard") + " (" + key + ": " + (s.heard ? "played " : "") + (s.dropped ? "left out " : "") +
                      (s.in ? "in " : "") + (s.out ? "out" : "") + ")");
        };
        expect_played("PC_JUMP@2010", 0, "a sound nobody caused nearer 0, far off its picture");
        expect_played("PC_JUMP@2030", 1, "a sound nobody caused nearer 1");
        std::cout << "  " << who << "member 1 beside 0: " << run.beside << " away, " << (run.beside_out ? "out of" : "in") << " 0's picture\n";
        check(run.beside_out && run.beside < 100.0f, who + "member 1 stands near 0 but out of its picture");
        expect_played("PC_JUMP@2080", -1, "a sound of member 1 near 0 out of 0's picture");
        // Out of the picture and back: short fades, no cut, no gap.
        bool left = false, returned = false;
        float before = 1.0f, lowest = 1.0f, most = 0.0f;
        for (const auto& w : run.walk) {
            lowest = std::min(lowest, w.level);
            most = std::max(most, std::fabs(w.level - before));
            if (w.level < before) left = true;
            if (left && w.level > before) returned = true;
            before = w.level;
        }
        std::cout << "  " << who << "a sound whose source leaves and comes back: lowest level " << lowest << ", largest change in a step " << most << ", at last " << before << '\n';
        check(run.walk.size() > 60, who + "the sound of the walk is followed");
        if (view == 0) check(left && returned && lowest == 0.0f && before == 1.0f && most > 0.0f && most < 0.4f, who + "a running sound fades out with its source and back in");
        else check(!left && lowest == 1.0f, who + "member 1 hears its own sound wherever it goes");
        // Music and ambience play on.
        int ambience = 0;
        for (const auto& [serial, s] : run.ear.sounds)
            if (s.heard && !s.dropped && !s.followed && (s.name.starts_with("AM_") || s.name.starts_with("ST_"))) ++ambience;
        check(ambience >= 2, who + "music and ambience of the stage are everyone's");
    }
    // The game itself is the same on both machines: the same fingerprints, the same sounds held.
    check(runs[0].fingerprints == runs[1].fingerprints, "far sounds: the fingerprints do not know the listener");
    const auto held = [](const Listening& ear) {
        std::string text;
        for (const auto& [serial, s] : ear.sounds)
            if (s.held) text += std::to_string(serial) + s.name + "@" + std::to_string(s.frame) + " ";
        return text;
    };
    check(held(runs[0].ear) == held(runs[1].ear), "far sounds: the sound manager holds the same on both machines");

    // A shared countdown is everyone's, whoever started it (stag0302's orbs).
    bool counted = false, count_followed = false;
    run_members(data, "stag0302", 2, 620, nullptr, [&](Engine& engine, std::uint64_t frame, std::array<PadSample, 4>&) {
        if (frame < 600) return;
        auto* sound = engine.get<SoundManager>();
        if (frame == 600) {
            const Engine::OriginScope from(engine, Engine::member_origin(1));
            const Messenger::PortOnly port(engine.messenger());
            for (const char* name : {"z3COUNT1", "PC_JUMP"}) {
                Packet packet;
                packet.strings.emplace_back(name);
                engine.messenger().send(engine, "SOUND", std::nullopt, -1, "PLAY", packet);
            }
        }
        std::set<std::uint64_t> followed;
        for (const auto& f : sound->followed_sounds()) followed.insert(f.serial);
        for (const auto& held : sound->held_sounds()) {
            if (held.name == "z3COUNT1") (followed.contains(held.serial) ? count_followed : counted) = true;
            if (held.name == "PC_JUMP" && frame == 600) check(followed.contains(held.serial), "far sounds: a member's jump is followed");
        }
    }, true);
    check(counted && !count_followed, "far sounds: a shared countdown is not followed, every member hears it");

    // A member alone in his instance hears what the original plays: enemies,
    // objects and effects of the stage, his own strikes, wherever they are.
    Listening alone;
    std::uint64_t far_lift = 0;
    bool lift_out = false;
    run_members(data, "stag0101", 1, 1500, nullptr, [&](Engine& engine, std::uint64_t frame, std::array<PadSample, 4>& pads) {
        if (!frame) {
            engine.set_view_slot(0);
            return;
        }
        alone.step(engine);
        if (frame == 700) place_member(engine, 0, at_lever_away);
        if (frame > 760 && frame < 1400 && frame % 40 < 3) pads[0].buttons |= dw4::pad_button::a;
        if (frame > 760 && frame < 1400) pads[0].left.y = frame % 400 < 200 ? 1.0f : -1.0f;
        if (frame == 1000) {
            auto* sound = engine.get<SoundManager>();
            FrameCamera camera;
            engine.get<CameraManager>()->frame_camera(engine, camera, 0);
            if (const auto* lift = engine.get<ModelCtrlManager>()->find("g_lift01z01", 0); lift && lift->node) {
                const auto& m = lift->node->matrix;
                lift_out = !SoundManager::in_picture(camera, engine.picture_widen(), {m(3, 0), m(3, 1), m(3, 2)}, 30.0f, 0.15f);
            }
            const Engine::OriginScope from(engine, nobodys("g_lift01z01"));
            const Messenger::PortOnly port(engine.messenger());
            Packet packet;
            packet.strings.emplace_back("PC_JUMP");
            std::set<std::uint64_t> before;
            for (const auto& held : sound->held_sounds()) before.insert(held.serial);
            engine.messenger().send(engine, "SOUND", std::nullopt, -1, "PLAY", packet);
            for (const auto& held : sound->held_sounds())
                if (!before.contains(held.serial) && held.name == "PC_JUMP") far_lift = held.serial;
        }
    }, true);
    int alone_followed = 0;
    std::string alone_out;
    for (const auto& [serial, s] : alone.sounds) {
        if (!s.followed) continue;
        ++alone_followed;
        if (s.out || s.dropped) alone_out += " " + s.name + "@" + std::to_string(s.frame);
    }
    std::cout << "  far sounds, a member alone: " << alone_followed << " sounds followed\n";
    check(alone_followed >= 20 && alone_out.empty(), "far sounds: a member alone hears every sound of his instance:" + alone_out);
    check(lift_out && far_lift && alone.sounds[far_lift].followed && alone.sounds[far_lift].heard && !alone.sounds[far_lift].dropped,
          "far sounds: a member alone hears a sound nobody caused far out of his picture");

    // Offline nothing is followed, whatever names an origin.
    Engine engine(data);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_online_tests_cards");
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    sys->players[0].joined = sys->players[1].joined = true;
    engine.request_stage("stag0101");
    std::size_t followed = 0;
    for (int i = 0; i < 700; ++i) {
        std::array<PadSample, 4> pads{};
        pads[0].connected = pads[1].connected = true;
        if (i > 600 && i % 40 < 3) pads[0].buttons = dw4::pad_button::a;
        const Engine::OriginScope from(engine, Engine::member_origin(1));
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
        followed += engine.get<SoundManager>()->followed_sounds().size();
    }
    check(followed == 0 && engine.sound_origin().members == 0, "far sounds: offline no sound is followed");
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

// 0.2.6 JT1-1 (the travel's risk gate, 026_JOIN_PUBLIC_NAMEPLATE_design.md
// 1.7): a travelling joiner's own engine loads the stage it walked into (its
// fallback, a solo NEW) and then restores the host's group in another stage
// of the area. That restore must give the engine one gets by loading the
// host's stage directly: on the engine that loaded the other stage (the
// design's case) and on a fresh engine (the client's path: the link's
// restore starts a new engine). Then a JOIN applies on both and they stay
// equal (net fingerprints every step, tick state hashes every 30 steps).
struct CrossHost {
    std::vector<std::uint8_t> bytes;                // the host's snapshot at `at`
    std::vector<std::array<PadSample, 4>> log;      // the visit's steps before `at`
    std::uint64_t at{}, joined{};
    std::map<std::uint64_t, std::uint64_t> fingerprints, hashes;
    std::map<std::uint64_t, std::vector<std::uint8_t>> states; // the canonical tick states behind `hashes`
    // JT1-2 at the JOIN's step: the stage's spacing, the host's readiness and
    // the spot next to it (compared bit for bit on the joiner's engine).
    float spacing{};
    bool ready{};
    std::optional<Mat4> place;
    Vec3f anchor;
};

Vec3f model_at(const Engine& engine, int slot) {
    const auto* models = engine.get<ModelCtrlManager>();
    const auto* ram = models ? models->player(slot) : nullptr;
    return ram && ram->node ? Vec3f{ram->node->matrix(3, 0), ram->node->matrix(3, 1), ram->node->matrix(3, 2)} : Vec3f{};
}

bool same_place(const std::optional<Mat4>& a, const std::optional<Mat4>& b) {
    return a.has_value() == b.has_value() && (!a || std::memcmp(a->m.data(), b->m.data(), sizeof a->m) == 0);
}

void cross_online(Engine& engine, const char* digimon) {
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_online_tests_cards");
    // A session's common sound banks stand before the stage's, as a restored
    // engine has them (tick_state_tests' start: a direct start would load
    // them after the stage's, and the beSound tick state would differ).
    if (auto* sound = engine.get<SoundManager>()) (void)sound->missing_cues(engine, {});
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    sys->players[0].joined = true;
    if (digimon) sys->players[0].digimon = digimon;
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0001;
    engine.set_online(rules);
    engine.set_split_identity(0);
}

CrossHost cross_host(const std::filesystem::path& data, const std::string& stage, std::uint64_t at, std::uint64_t steps,
                     const PlayerCarry& carry) {
    CrossHost h;
    Engine engine(data);
    cross_online(engine, nullptr);
    engine.request_stage(stage);
    std::uint64_t serial = 0;
    std::vector<std::array<PadSample, 4>> log;
    for (std::uint64_t i = 0; i < steps; ++i) {
        const std::uint64_t frame = engine.frame();
        if (!h.at && frame >= at && engine.stage_name() == stage && engine.stage_snapshot()) {
            h.bytes = engine.snapshot_bytes(SnapshotForm::raw);
            h.log = log;
            h.at = frame;
        }
        if (h.at && !h.joined && engine.joinable()) {
            h.spacing = engine.join_spacing();
            h.ready = engine.join_spawn_ready(0);
            h.place = engine.place_next_to(1, 0);
            h.anchor = model_at(engine, 0);
            engine.online_join_player(1, carry, 0);
            h.joined = frame;
        }
        const auto pads = pads_at(frame);
        host_step(engine, pads, nullptr);
        h.fingerprints[engine.frame()] = engine.net_fingerprint();
        if (h.at && engine.frame() % 30 == 0 && engine.state_safe()) {
            h.states[engine.frame()] = engine.save_tick_state(TickForm::canonical);
            h.hashes[engine.frame()] = engine.tick_state_hash();
        }
        if (const auto* snapshot = engine.stage_snapshot(); snapshot && snapshot->serial != serial) {
            serial = snapshot->serial;
            log.clear();
        } else {
            log.push_back(pads);
        }
    }
    engine.set_online(OnlineRules{});
    return h;
}

// Every tick state section whose bytes differ (or the layout's difference).
std::set<std::string> differing_sections(std::span<const std::uint8_t> a, std::span<const std::uint8_t> b) {
    const auto sa = tick_sections(a), sb = tick_sections(b);
    if (sa.size() != sb.size()) return {"section count"};
    std::set<std::string> out;
    for (std::size_t i = 0; i < sa.size(); ++i) {
        if (sa[i].tag != sb[i].tag) return {"section order"};
        if (sa[i].bytes.size() != sb[i].bytes.size() || !std::equal(sa[i].bytes.begin(), sa[i].bytes.end(), sb[i].bytes.begin()))
            out.insert(sa[i].name);
    }
    return out;
}

// `own_stage` empty: a fresh engine restores.
struct CrossResult {
    bool caught_up{}, placed_alike{};
    std::size_t steps{}, equal{}, hashes{}, equal_hashes{};
    std::string where;             // the first tick state section that differed
    std::set<std::string> differs; // every one that differed at any hash
    bool all_equal() const { return caught_up && placed_alike && steps > 600 && equal == steps && hashes >= 5 && equal_hashes == hashes; }
};

CrossResult cross_joiner(const std::filesystem::path& data, const std::string& own_stage, const std::string& host_stage, const CrossHost& h,
                  const PlayerCarry& carry) {
    const std::string what = "cross-stage restore " + (own_stage.empty() ? std::string("(fresh engine)") : own_stage) + " -> " + host_stage;
    Engine engine(data);
    if (!own_stage.empty()) {
        cross_online(engine, "p_dorumon");
        engine.request_stage(own_stage);
        for (int i = 0; i < 700; ++i) host_step(engine, pads_at(engine.frame()), nullptr);
        check(engine.stage_name() == own_stage && engine.stage_snapshot() && engine.stage_snapshot()->stage == own_stage,
              what + ": the joiner's own stage is loaded");
        std::cout << "  " << own_stage << ": spacing " << engine.join_spacing() << '\n';
    } else {
        engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_online_tests_cards");
    }
    engine.restore(decode_snapshot(h.bytes));
    if (!engine.held()) engine.traverse_scene();
    engine.set_split_identity(-1);
    engine.set_replay(true);
    for (const auto& pads : h.log) host_step(engine, pads, nullptr);
    engine.set_replay(false);
    engine.set_split_identity(0);
    check(engine.frame() == h.at && engine.stage_name() == host_stage, what + ": the catch-up ends at the host's frame in its stage");
    CrossResult r;
    const auto fp = h.fingerprints.find(engine.frame());
    r.caught_up = fp != h.fingerprints.end() && fp->second == engine.net_fingerprint();
    auto& [caught_up, placed_alike, steps, equal, hashes, equal_hashes, where, differs] = r;
    std::uint64_t first_bad = 0;
    for (std::uint64_t frame = engine.frame(); frame < h.fingerprints.rbegin()->first;) {
        if (frame == h.joined) {
            placed_alike = engine.join_spacing() == h.spacing && engine.join_spawn_ready(0) == h.ready &&
                           same_place(engine.place_next_to(1, 0), h.place);
            engine.online_join_player(1, carry, 0);
        }
        host_step(engine, pads_at(frame), nullptr);
        frame = engine.frame();
        ++steps;
        if (const auto it = h.fingerprints.find(frame); it != h.fingerprints.end() && it->second == engine.net_fingerprint()) ++equal;
        else if (!first_bad) first_bad = frame;
        if (const auto it = h.hashes.find(frame); it != h.hashes.end()) {
            ++hashes;
            if (engine.state_safe() && it->second == engine.tick_state_hash()) {
                ++equal_hashes;
            } else {
                if (engine.state_safe()) {
                    const auto mine = engine.save_tick_state(TickForm::canonical);
                    if (where.empty()) where = first_differing_section(h.states.at(frame), mine);
                    differs.merge(differing_sections(h.states.at(frame), mine));
                } else {
                    if (where.empty()) where = "unsafe: " + engine.state_unsafe_reason();
                    differs.insert("unsafe: " + engine.state_unsafe_reason());
                }
                if (!first_bad) first_bad = frame;
            }
        }
    }
    engine.set_online(OnlineRules{});
    std::cout << "  " << what << ": " << h.bytes.size() << " snapshot bytes + " << h.log.size() << " steps, caught up "
              << (caught_up ? "equal" : "DIFFERENT") << ", then "
              << equal << "/" << steps << " steps and " << equal_hashes << "/" << hashes << " tick state hashes equal (JOIN at "
              << h.joined << ")" << (first_bad ? ", first difference at frame " + std::to_string(first_bad) : std::string())
              << (where.empty() ? std::string() : " (tick state: first " + where + ")");
    if (!differs.empty()) {
        std::cout << ", sections that differed at any hash:";
        for (const auto& name : differs) std::cout << ' ' << name;
    }
    std::cout << '\n';
    return r;
}

void cross_stage_restore(const std::filesystem::path& data) {
    const auto carry = carry_of("p_dorumon", 3, "w_common01");
    auto show = [](const std::string& stage, const CrossHost& c) {
        std::cout << "  " << stage << ": spacing " << c.spacing << ", host ready " << c.ready << ", host at (" << c.anchor.x << ", "
                  << c.anchor.y << ", " << c.anchor.z << ")";
        if (c.place) {
            const float dx = (*c.place)(3, 0) - c.anchor.x, dz = (*c.place)(3, 2) - c.anchor.z;
            std::cout << ", next to it at (" << (*c.place)(3, 0) << ", " << (*c.place)(3, 1) << ", " << (*c.place)(3, 2) << "), "
                      << std::sqrt(double(dx) * dx + double(dz) * dz) << " away";
        }
        std::cout << '\n';
        check(c.place.has_value(), stage + ": a spot next to the host");
    };
    const auto h = cross_host(data, "dng101b2", 900, 1800, carry);
    check(!h.bytes.empty() && h.joined, "the host in dng101b2 had a snapshot and took the JOIN");
    show("dng101b2", h);
    // The client's path (GameEngineLink::restore starts a new engine): equal
    // in everything. The design's case, a restore over the other stage on the
    // same engine: equal net fingerprints, but the tick state keeps the other
    // stage's sound banks (beSound, the only section that differs at any
    // hash), so a STATEHASH would differ; the client never restores in place,
    // and the travel needs no fallback redirect.
    auto in_place = [](const CrossResult& r) {
        return r.caught_up && r.placed_alike && r.steps > 600 && r.equal == r.steps && r.hashes >= 5 &&
               (r.equal_hashes == r.hashes || r.differs == std::set<std::string>{"beSound"});
    };
    const auto fresh_b2 = cross_joiner(data, "", "dng101b2", h, carry);
    const auto over_b1 = cross_joiner(data, "dng101b1", "dng101b2", h, carry);
    // A field as the joiner's own stage, a dungeon floor as the host's.
    const auto f = cross_host(data, "dng101b1", 900, 1700, carry);
    check(!f.bytes.empty() && f.joined, "the host in dng101b1 had a snapshot and took the JOIN");
    show("dng101b1", f);
    const auto fresh_b1 = cross_joiner(data, "", "dng101b1", f, carry);
    const auto over_field = cross_joiner(data, "stag0102", "dng101b1", f, carry);
    check(h.joined >= h.at && f.joined >= f.at, "the JOINs apply after the snapshots");
    check(fresh_b2.all_equal() && fresh_b1.all_equal(), "a fresh engine that restores the host's stage equals the host through the JOIN");
    check(in_place(over_b1) && in_place(over_field), "a restore over another stage: net fingerprints equal, the tick state differs in beSound only (every hash, every section)");
}

// The link's restore with the game's data: the engine a session goes on with
// after a join or a resync, brought to the tick with the link's own replay,
// has the net fingerprint the running one had there.
void link_restore_with_data(const std::filesystem::path& data) {
    namespace o = dw4::game::online;
    std::optional<Engine> holder;
    o::EngineHooks hooks;
    hooks.engine = [&]() -> Engine& { return *holder; };
    hooks.fresh_engine = [&] {
        holder.reset();
        holder.emplace(data);
        holder->set_card_root(std::filesystem::temp_directory_path() / "dw4_online_tests_cards");
    };
    hooks.fresh_engine();
    cross_online(*holder, nullptr);
    o::GameEngineLink link(hooks, {});
    link.start_online(0, 0b0001);
    holder->request_stage("dng101b1");
    std::uint64_t serial = 0;
    std::vector<std::array<PadSample, 4>> log;
    for (int i = 0; i < 1400; ++i) {
        const auto pads = pads_at(holder->frame());
        link.replay_step(pads);
        if (const auto* snapshot = holder->stage_snapshot(); snapshot && snapshot->serial != serial) {
            serial = snapshot->serial;
            log.clear();
        } else {
            log.push_back(pads);
        }
    }
    check(holder->stage_name() == "dng101b1" && holder->stage_active() && !holder->loading() && !log.empty(), "link restore: the dungeon runs");
    const auto bytes = link.snapshot_bytes(false);
    const auto frame = holder->frame();
    const auto fingerprint = link.net_fingerprint();
    for (const auto& [what, damaged] : damaged_snapshots(bytes))
        check(!link.restore(damaged) && holder->frame() == frame && link.net_fingerprint() == fingerprint,
              "link restore: the running dungeon is untouched (" + what + ")");
    check(link.restore(bytes), "link restore: the dungeon's snapshot restores");
    for (const auto& pads : log) link.replay_step(pads);
    check(holder->frame() == frame && link.net_fingerprint() == fingerprint,
          "link restore: the same net fingerprint after " + std::to_string(log.size()) + " replayed steps");
    holder->set_online(OnlineRules{});
}

// ---- JT1-3 / JT1-4 (0.2.6 travel, join design 1.6 and 1.9): a JOIN with a
// spawn next to a member, applied by Session::apply_events' rule (joinable()
// and Engine::join_spawn_waits), on the host's engine and on a fresh engine
// that restored the host's snapshot: both alike in everything.
struct Travel {
    std::string name;
    std::uint8_t present = 0b0001;     // the members at the stage start (slot 0 the host)
    int slot = 1, spawn = 0;           // the JOIN
    std::uint64_t stamp = 60, steps = 360; // its tick and the run's length, counted from the start
    // Before the step of start + k (k from 0), on both engines alike.
    std::function<void(Engine&, std::uint64_t k)> edit;
    std::function<void(std::uint64_t k, std::array<PadSample, 4>& pads)> shape;
};

struct TravelRun {
    std::uint64_t start{}, applied{}; // the first frame all members stand ready; the frame the JOIN applied before (0: never)
    std::vector<std::uint8_t> bytes;  // (the host: its snapshot at the start and the log to it)
    std::vector<std::array<PadSample, 4>> log;
    bool ready_at_stamp{}, waits_at_limit{true};
    int anchor = -2, anchor_absent = -2, anchor_entrance = -2;
    std::optional<Mat4> place;
    Vec3f anchor_at, entrance, joiner; // the anchor at the JOIN, the joiner's entrance point, the joiner 30 steps after
    std::array<Vec3f, 4> members;      // every player at the JOIN
    float spacing{};
    std::map<std::uint64_t, std::uint64_t> fingerprints, hashes;
    std::vector<MatCtrlManager::MatBox> mats; // the stage's mats at the JOIN
};

void travel_online(Engine& engine, std::uint8_t present) {
    cross_online(engine, nullptr);
    auto* sys = engine.get<GameSystem>();
    for (int s = 1; s < 4; ++s)
        if (present & (1u << s)) {
            sys->players[std::size_t(s)].joined = true;
            sys->players[std::size_t(s)].digimon = s == 1 ? "p_agumon" : "p_vmon";
        }
    OnlineRules rules;
    rules.enabled = true;
    rules.present = present;
    engine.set_online(rules);
    engine.set_split_identity(0);
}

void travel_steps(Engine& engine, const Travel& t, const PlayerCarry& carry, TravelRun& r) {
    for (std::uint64_t k = 0; k < t.steps; ++k) {
        if (t.edit) t.edit(engine, k);
        if (k == t.stamp) {
            r.ready_at_stamp = engine.join_anchor(t.spawn) >= 0;
            r.anchor_absent = engine.join_anchor(t.slot); // (the joiner's own slot is not present yet)
            r.anchor_entrance = engine.join_anchor(kJoinSpawnEntrance);
            r.waits_at_limit = engine.join_spawn_waits(t.spawn, kJoinSpawnWaitTicks);
        }
        // Session::apply_events: a JOIN whose tick came applies at a joinable
        // step, a travel JOIN once a member is ready or 180 ticks passed.
        if (!r.applied && k >= t.stamp && engine.joinable() && !engine.join_spawn_waits(t.spawn, std::uint32_t(k - t.stamp))) {
            r.anchor = engine.join_anchor(t.spawn);
            r.spacing = engine.join_spacing();
            for (int s = 0; s < 4; ++s) r.members[std::size_t(s)] = model_at(engine, s);
            if (r.anchor >= 0) {
                r.place = engine.place_next_to(t.slot, r.anchor);
                r.anchor_at = model_at(engine, r.anchor);
            }
            if (const auto* mats = engine.get<MatCtrlManager>()) r.mats = mats->mat_boxes();
            if (const auto* points = engine.get<PlayerPointManager>())
                if (const auto m = points->point_matrix(0, t.slot)) r.entrance = {(*m)(3, 0), (*m)(3, 1), (*m)(3, 2)};
            engine.online_join_player(t.slot, carry, 0, t.spawn);
            r.applied = engine.frame();
        }
        std::array<PadSample, 4> pads{};
        for (auto& p : pads) p.connected = true;
        if (t.shape) t.shape(k, pads);
        host_step(engine, pads, nullptr);
        r.fingerprints[engine.frame()] = engine.net_fingerprint();
        if (engine.frame() % 30 == 0 && engine.state_safe()) r.hashes[engine.frame()] = engine.tick_state_hash();
        if (r.applied && engine.frame() == r.applied + 30) r.joiner = model_at(engine, t.slot);
    }
}

TravelRun travel_host(const std::filesystem::path& data, const Travel& t, const PlayerCarry& carry) {
    TravelRun r;
    Engine engine(data);
    travel_online(engine, t.present);
    engine.request_stage("dng101b1");
    std::uint64_t serial = 0;
    std::vector<std::array<PadSample, 4>> log;
    for (int i = 0; i < 2400; ++i) {
        bool ready = engine.stage_name() == "dng101b1" && engine.stage_snapshot() && engine.joinable();
        for (int s = 0; s < 4 && ready; ++s)
            if (t.present & (1u << s)) ready = engine.join_spawn_ready(s);
        if (ready) {
            r.bytes = engine.snapshot_bytes(SnapshotForm::raw);
            r.log = log;
            r.start = engine.frame();
            break;
        }
        std::array<PadSample, 4> pads{};
        for (auto& p : pads) p.connected = true;
        host_step(engine, pads, nullptr);
        if (const auto* snapshot = engine.stage_snapshot(); snapshot && snapshot->serial != serial) {
            serial = snapshot->serial;
            log.clear();
        } else {
            log.push_back(pads);
        }
    }
    if (!r.start) {
        const auto* models = engine.get<ModelCtrlManager>();
        std::cout << "  travel " << t.name << ": frame " << engine.frame() << " stage " << engine.stage_name() << " joinable "
                  << engine.joinable();
        for (int s = 0; s < 4; ++s) {
            const auto* ram = models ? models->player(s) : nullptr;
            std::cout << "; slot " << s << " ready " << engine.join_spawn_ready(s) << " model " << (ram && ram->node);
            if (ram) std::cout << " ground " << ram->on_ground << " control " << ram->control_enabled << " hp " << ram->hp;
        }
        std::cout << '\n';
    }
    check(r.start != 0, t.name + ": the members stand ready in dng101b1");
    if (r.start) travel_steps(engine, t, carry, r);
    engine.set_online(OnlineRules{});
    return r;
}

TravelRun travel_joiner(const std::filesystem::path& data, const Travel& t, const TravelRun& host, const PlayerCarry& carry) {
    TravelRun r;
    Engine engine(data);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_online_tests_cards");
    engine.restore(decode_snapshot(host.bytes));
    if (!engine.held()) engine.traverse_scene();
    engine.set_split_identity(-1);
    engine.set_replay(true);
    for (const auto& pads : host.log) host_step(engine, pads, nullptr);
    engine.set_replay(false);
    engine.set_split_identity(0);
    r.start = engine.frame();
    if (r.start == host.start) travel_steps(engine, t, carry, r);
    engine.set_online(OnlineRules{});
    return r;
}

// The probe (world queries only, alike on both engines): a spot on the
// host's floor near it and an axis facing where
//   wall: a wall stands between the host and the spot behind it, and the
//         spot at its -X side is clear;
//   corridor: walls at both sides, the spots behind and in front clear (two
//         members stand on them).
struct ProbeSpot {
    bool found{};
    Vec3f at;
    float fx{}, fz{};
    float back_y{}, front_y{}; // (corridor: the ground behind and in front)
};

ProbeSpot travel_probe(Engine& engine, bool corridor) {
    ProbeSpot out;
    const auto* models = engine.get<ModelCtrlManager>();
    const auto* ram = models ? models->player(0) : nullptr;
    auto* hitland = engine.get<HitLandManager>(); // (world(): queries only)
    if (!ram || !ram->node || !hitland) return out;
    HitLandManager::DeliveryShape shape{2.5f, 400.0f, 1.0f, 7u};
    if (const auto own = hitland->delivery_shape(ram->info_name, ram->index)) shape = *own;
    const auto& world = hitland->world();
    const float d = engine.join_spacing();
    const Vec3f p0 = model_at(engine, 0);
    auto ground = [&](float x, float y, float z) -> std::optional<float> {
        const auto land = world.check_land({x, y, z}, shape.width, shape.up, shape.down);
        if (!land.found || !land.in_range || !(std::abs(land.position.y - y) <= 0.5f * d)) return std::nullopt;
        return land.position.y;
    };
    const float reach = std::max(1.42f * shape.width, d * 0.125f);
    auto wall = [&](const Vec3f& at, float dx, float dz) {
        for (float t = reach;; t += reach + reach) {
            const float s = std::min(t, d);
            if (world.check_wall({at.x + dx * s, at.y, at.z + dz * s}, {dx, 0.0f, dz}, shape.width, shape.down, shape.flags, false).hit)
                return true;
            if (s >= d) return false;
        }
    };
    auto clear = [&](const Vec3f& at, float dx, float dz) { return !wall(at, dx, dz) && ground(at.x + dx * d, at.y, at.z + dz * d); };
    static constexpr float axes[4][2] = {{0.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {-1.0f, 0.0f}};
    for (int r = 0; r <= 40; ++r)
        for (int i = -r; i <= r; ++i)
            for (int j = -r; j <= r; ++j) {
                if (std::max(std::abs(i), std::abs(j)) != r) continue;
                const float x = p0.x + float(i), z = p0.z + float(j);
                const auto y = ground(x, p0.y, z);
                if (!y) continue;
                const Vec3f at{x, *y, z};
                for (const auto& f : axes) {
                    const float fx = f[0], fz = f[1], sx = fz, sz = -fx;
                    const bool ok = corridor ? wall(at, -sx, -sz) && wall(at, sx, sz) && clear(at, -fx, -fz) && clear(at, fx, fz)
                                             : wall(at, -fx, -fz) && clear(at, -sx, -sz);
                    if (ok)
                        return {true, at, fx, fz, ground(x - fx * d, at.y, z - fz * d).value_or(at.y),
                                ground(x + fx * d, at.y, z + fz * d).value_or(at.y)};
                }
            }
    return out;
}

// The mat probe (world queries and the stage's MATCTRL boxes only, alike on
// both engines): a mat (an exit's first) and an axis such that the host
// stands clear of every mat, faces away from this one, and the ring's first
// spot behind it is clear, on the ground and on the mat (in its box as the
// game tests a player's root point): the ring before the mat rule took it.
struct MatSpot {
    bool found{}, exit{};
    std::string name;
    Vec3f at, behind;
    float fx{}, fz{};
};

bool in_mat(const MatCtrlManager::MatBox& b, const Vec3f& p, float grow) {
    return p.x >= b.min.x - grow && p.x <= b.max.x + grow && p.y >= b.min.y - grow && p.y <= b.max.y + grow && p.z >= b.min.z - grow &&
           p.z <= b.max.z + grow;
}

MatSpot mat_probe(Engine& engine) {
    MatSpot out;
    const auto* models = engine.get<ModelCtrlManager>();
    const auto* ram = models ? models->player(0) : nullptr;
    auto* hitland = engine.get<HitLandManager>(); // (world(): queries only)
    const auto* mats = engine.get<MatCtrlManager>();
    if (!ram || !ram->node || !hitland || !mats) return out;
    HitLandManager::DeliveryShape shape{2.5f, 400.0f, 1.0f, 7u};
    if (const auto own = hitland->delivery_shape(ram->info_name, ram->index)) shape = *own;
    const auto& world = hitland->world();
    const float d = engine.join_spacing();
    auto ground = [&](float x, float y, float z) -> std::optional<float> {
        const auto land = world.check_land({x, y, z}, shape.width, shape.up, shape.down);
        if (!land.found || !land.in_range || !(std::abs(land.position.y - y) <= 0.5f * d)) return std::nullopt;
        return land.position.y;
    };
    const float reach = std::max(1.42f * shape.width, d * 0.125f);
    auto wall = [&](const Vec3f& at, float dx, float dz) {
        for (float t = reach;; t += reach + reach) {
            const float s = std::min(t, d);
            if (world.check_wall({at.x + dx * s, at.y, at.z + dz * s}, {dx, 0.0f, dz}, shape.width, shape.down, shape.flags, false).hit)
                return true;
            if (s >= d) return false;
        }
    };
    const auto boxes = mats->mat_boxes();
    static constexpr float axes[4][2] = {{0.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {-1.0f, 0.0f}};
    for (const bool exits : {true, false})
        for (const auto& b : boxes) {
            const bool exit = engine.script_mentions(b.name + ".lua", "funcStageChange");
            if (exit != exits) continue;
            const float cx = (b.min.x + b.max.x) * 0.5f, cz = (b.min.z + b.max.z) * 0.5f;
            for (const auto& f : axes) {
                const float fx = f[0], fz = f[1];
                // The host just clear of the box (grown by the half-width).
                const float half = std::abs(fx) * (b.max.x - b.min.x) * 0.5f + std::abs(fz) * (b.max.z - b.min.z) * 0.5f;
                const float e = half + 1.5f * shape.width, x = cx + fx * e, z = cz + fz * e;
                for (const float from : {b.min.y, b.max.y, model_at(engine, 0).y}) {
                    const auto y = ground(x, from, z);
                    if (!y) continue;
                    const Vec3f at{x, *y, z};
                    if (std::any_of(boxes.begin(), boxes.end(), [&](const auto& other) { return in_mat(other, at, shape.width); })) continue;
                    const auto by = ground(x - fx * d, at.y, z - fz * d);
                    if (!by || wall(at, -fx, -fz)) continue;
                    const Vec3f behind{x - fx * d, *by, z - fz * d};
                    if (!in_mat(b, behind, 0.0f)) continue;
                    return {true, exit, b.name, at, behind, fx, fz};
                }
            }
        }
    return out;
}

// A member onto `at` facing the axis (fx, fz) by the game's own MOVETRANS
// (the input scripts' placement; its yaw in degrees).
void face_at(Engine& engine, int slot, const Vec3f& at, float fx, float fz) {
    for (const int yaw : {0, 90, 180, 270}) {
        char where[128];
        std::snprintf(where, sizeof where, "V<%.4f,%.4f,%.4f>/V<0,%d,0>", double(at.x), double(at.y), double(at.z), yaw);
        place_member(engine, slot, where);
        const auto* ram = engine.get<ModelCtrlManager>()->player(slot);
        if (ram && ram->node && ram->node->matrix(2, 0) * fx + ram->node->matrix(2, 2) * fz > 0.99f) return;
    }
}

float flat_distance(const Vec3f& a, float x, float z) {
    return float(std::sqrt(double(a.x - x) * double(a.x - x) + double(a.z - z) * double(a.z - z)));
}

// Which ring spot place_next_to took (the spot faces the way the anchor does).
const char* ring_name(const TravelRun& r) {
    if (!r.place) return "none";
    const auto& m = *r.place;
    const float dx = m(3, 0) - r.anchor_at.x, dz = m(3, 2) - r.anchor_at.z, half = 0.5f * r.spacing;
    const float along = dx * m(2, 0) + dz * m(2, 2), side = dx * m(2, 2) - dz * m(2, 0);
    if (dx == 0.0f && dz == 0.0f) return "the exact spot";
    return along < -half ? "behind" : along > half ? "in front" : side < 0.0f ? "-X side" : "+X side";
}

TravelRun travel_case(const std::filesystem::path& data, const Travel& t) {
    const auto carry = carry_of("p_dorumon", 3, "w_common01");
    const auto a = travel_host(data, t, carry);
    if (!a.start) return a;
    const auto b = travel_joiner(data, t, a, carry);
    const bool alike = b.start == a.start && b.applied == a.applied && b.anchor == a.anchor && same_place(a.place, b.place) &&
                       b.fingerprints == a.fingerprints && b.hashes == a.hashes && a.hashes.size() >= 3;
    if (!alike) {
        std::uint64_t first = 0;
        for (const auto& [frame, fp] : a.fingerprints)
            if (const auto it = b.fingerprints.find(frame); it == b.fingerprints.end() || it->second != fp) {
                first = frame;
                break;
            }
        std::cout << "  travel " << t.name << ": the restore at " << b.start << " (host " << a.start << "), applied " << b.applied << " / "
                  << a.applied << ", anchor " << b.anchor << " / " << a.anchor << ", spot " << (same_place(a.place, b.place) ? "same" : "DIFFERENT")
                  << ", hashes " << b.hashes.size() << " / " << a.hashes.size() << (b.hashes == a.hashes ? " equal" : " DIFFERENT")
                  << ", first fingerprint difference " << first << '\n';
    }
    std::cout << "  travel " << t.name << ": start " << a.start << ", JOIN stamped +" << t.stamp << ", applied "
              << (a.applied ? "+" + std::to_string(a.applied - a.start) : std::string("never")) << ", anchor " << a.anchor
              << ", spacing " << a.spacing;
    if (a.place)
        std::cout << ", spot " << ring_name(a) << ", " << flat_distance(a.anchor_at, (*a.place)(3, 0), (*a.place)(3, 2)) << " from the anchor (height "
                  << (*a.place)(3, 1) - a.anchor_at.y << "), the joiner 30 steps later "
                  << flat_distance(a.joiner, (*a.place)(3, 0), (*a.place)(3, 2)) << " from it";
    else
        std::cout << ", the joiner 30 steps later " << flat_distance(a.joiner, a.entrance.x, a.entrance.z) << " from its entrance point";
    std::cout << "; two engines " << (alike ? "alike" : "DIFFERENT") << " (" << a.fingerprints.size() << " steps, " << a.hashes.size()
              << " tick state hashes)\n";
    check(alike, "travel " + t.name + ": the host's engine and a fresh restore alike through the JOIN (fingerprints, tick state, spot)");
    return a;
}

void travel_joins(const std::filesystem::path& data) {
    // A ring spot: the stage's spacing away from the anchor.
    auto ring_spot = [](const TravelRun& r) {
        return r.place && std::abs(flat_distance(r.anchor_at, (*r.place)(3, 0), (*r.place)(3, 2)) - r.spacing) < 0.01f;
    };
    auto stands_there = [](const TravelRun& r) { return r.place && flat_distance(r.joiner, (*r.place)(3, 0), (*r.place)(3, 2)) < 1.5f; };
    {
        Travel t;
        t.name = "next to a standing host";
        t.stamp = 30;
        t.steps = 120;
        const auto r = travel_case(data, t);
        check(r.applied == r.start + t.stamp && r.ready_at_stamp && r.anchor == 0 && ring_spot(r) && stands_there(r),
              "travel: next to a standing host at the JOIN's tick, the stage's spacing away, and the joiner stands there");
        check(r.anchor_absent == 0 && r.anchor_entrance == -1 && !r.waits_at_limit,
              "travel: a spawn at a slot not present takes the lowest ready member; 0xFF never; no wait at 180 ticks");
    }
    {
        Travel t;
        t.name = "a wall behind the host";
        auto spot = std::make_shared<ProbeSpot>();
        t.edit = [spot](Engine& engine, std::uint64_t k) {
            if (k != 0) return;
            *spot = travel_probe(engine, false);
            if (spot->found) face_at(engine, 0, spot->at, spot->fx, spot->fz);
        };
        const auto r = travel_case(data, t);
        check(spot->found, "travel: the probe found a spot with a wall behind the host in dng101b1");
        bool behind = true;
        if (r.place) {
            const float dx = (*r.place)(3, 0) - r.anchor_at.x, dz = (*r.place)(3, 2) - r.anchor_at.z;
            behind = dx * spot->fx + dz * spot->fz < -0.5f * r.spacing;
        }
        check(r.anchor == 0 && ring_spot(r) && !behind && stands_there(r),
              "travel: a wall behind the host: the joiner stands at a side (not behind the wall)");
    }
    {
        // The host waits just off a mat (an exit, a floor portal) with the
        // mat behind it: the joiner must not appear on it (its script would
        // run for the joiner at once), so it stands at a side.
        Travel t;
        t.name = "a mat behind the host";
        auto spot = std::make_shared<MatSpot>();
        t.edit = [spot](Engine& engine, std::uint64_t k) {
            if (k != 0) return;
            *spot = mat_probe(engine);
            if (spot->found) face_at(engine, 0, spot->at, spot->fx, spot->fz);
        };
        const auto r = travel_case(data, t);
        std::cout << "  travel " << t.name << ": mat " << spot->name << (spot->exit ? " (an exit)" : "") << ", host at (" << spot->at.x << ", "
                  << spot->at.y << ", " << spot->at.z << "), the spot behind it (" << spot->behind.x << ", " << spot->behind.y << ", "
                  << spot->behind.z << ") on the mat\n";
        check(spot->found && spot->exit, "travel: the probe found an exit mat in dng101b1 with clear ground behind a host just off it");
        bool on_a_mat = true;
        if (r.place) {
            const Vec3f p{(*r.place)(3, 0), (*r.place)(3, 1), (*r.place)(3, 2)};
            on_a_mat = false;
            for (const auto& b : r.mats) on_a_mat = on_a_mat || in_mat(b, p, 0.0f);
        }
        check(r.anchor == 0 && r.place && !on_a_mat && ring_spot(r) && stands_there(r) && std::string(ring_name(r)) != "behind",
              "travel: a mat behind the host: the joiner stands next to it, off every mat");
    }
    {
        Travel t;
        t.name = "no free spot";
        t.present = 0b0011;
        t.slot = 3;
        t.stamp = 90;
        auto spot = std::make_shared<ProbeSpot>();
        t.edit = [spot](Engine& engine, std::uint64_t k) {
            // (A direct start generates two players: the third joins.)
            if (k == 0) engine.online_join_player(2, carry_of("p_vmon", 2, ""), 0);
            if (k != 30) return;
            *spot = travel_probe(engine, true);
            if (!spot->found) return;
            const float d = engine.join_spacing();
            const Vec3f& p = spot->at;
            face_at(engine, 0, p, spot->fx, spot->fz);
            face_at(engine, 1, {p.x - spot->fx * d, spot->back_y, p.z - spot->fz * d}, spot->fx, spot->fz);
            face_at(engine, 2, {p.x + spot->fx * d, spot->front_y, p.z + spot->fz * d}, spot->fx, spot->fz);
        };
        const auto r = travel_case(data, t);
        std::cout << "  travel " << t.name << ": corridor at (" << spot->at.x << ", " << spot->at.y << ", " << spot->at.z << ") along ("
                  << spot->fx << ", " << spot->fz << "); at the JOIN";
        for (const auto& m : r.members) std::cout << " (" << m.x << ", " << m.y << ", " << m.z << ")";
        std::cout << '\n';
        check(spot->found, "travel: the probe found a corridor narrower than twice the spacing in dng101b1");
        check(r.anchor == 0 && r.place && (*r.place)(3, 0) == r.anchor_at.x && (*r.place)(3, 1) == r.anchor_at.y &&
                  (*r.place)(3, 2) == r.anchor_at.z,
              "travel: walls at both sides and members behind and in front: the host's exact spot");
    }
    {
        Travel t;
        t.name = "a host in mid-air";
        t.shape = [&t](std::uint64_t k, std::array<PadSample, 4>& pads) {
            if (k + 4 == t.stamp || k + 3 == t.stamp) pads[0].buttons |= dw4::pad_button::x; // (X: jump)
        };
        const auto r = travel_case(data, t);
        check(!r.ready_at_stamp && r.applied > r.start + t.stamp && r.applied < r.start + t.stamp + kJoinSpawnWaitTicks && r.anchor == 0 &&
                  r.place && stands_there(r),
              "travel: a host in mid-air: the JOIN waits for him on the ground, then next to him");
    }
    {
        Travel t;
        t.name = "a host out of control for 3 s";
        t.stamp = 30;
        t.steps = 300;
        t.edit = [&t](Engine& engine, std::uint64_t k) {
            if (k != 1 && k != t.stamp + kJoinSpawnWaitTicks + 30) return;
            Packet none;
            const Messenger::PortOnly port(engine.messenger());
            engine.messenger().send(engine, "PLAYER", std::nullopt, 0, k == 1 ? "OFCTRL" : "ONCTRL", none);
        };
        const auto r = travel_case(data, t);
        check(!r.ready_at_stamp && r.applied == r.start + t.stamp + kJoinSpawnWaitTicks && r.anchor == -1 && !r.place &&
                  flat_distance(r.joiner, r.entrance.x, r.entrance.z) < 1.5f,
              "travel: no member ready for 180 ticks: the JOIN applies then at the entrance point");
    }
    {
        Travel t;
        t.name = "a defeated host";
        t.present = 0b0011;
        t.slot = 2;
        t.stamp = 30;
        t.steps = 120;
        t.edit = [](Engine& engine, std::uint64_t k) {
            if (k == 1) engine.online_test_hook(0, 1, 0); // (TestHook::defeat)
        };
        const auto r = travel_case(data, t);
        check(r.ready_at_stamp && r.applied == r.start + t.stamp && r.anchor == 1 && r.place &&
                  (ring_spot(r) || flat_distance(r.anchor_at, (*r.place)(3, 0), (*r.place)(3, 2)) == 0.0f) && stands_there(r),
              "travel: a defeated host: next to the lowest ready member");
    }
}

// Goburimon's own hit script and the records used by stag0102's generators.
// The same model appears with and without a crown. Its defeat event must
// still name the killer when the icon itself was never drawn.
void crowned_enemy(const std::filesystem::path& data) {
    Engine engine(data);
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    sys->players[0].joined = true;
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 1;
    engine.set_online(rules);
    engine.request_stage("stag0102");
    for (int i = 0; i < 1800 && !engine.stage_active(); ++i) host_step(engine, {}, nullptr);
    auto* db = engine.get<DatabaseManager>();
    auto* enemy = engine.get<ModelCtrlManager>()->find("e_goburi", 0);
    check(engine.stage_active() && enemy && db, "crown: Goburimon and the database are loaded");
    engine.set_port_events(true);
    auto defeat = [&](int record, int icon, bool crowned) {
        Packet spawn;
        spawn.ints = {record, 1};
        spawn.vectors = {{0, 0, 0}, {0, 0, 0}};
        engine.messenger().send(engine, "MODELCTRL", "e_goburi", 0, "GENERATE", spawn);
        check(enemy->record == record && db->text("enemy", record, "MODEL") == enemy->info_name, "crown: the requested enemy record");
        if (icon) {
            Packet rare;
            rare.ints = {icon};
            engine.messenger().send(engine, "MODELCTRL", "e_goburi", 0, "SETRAREICON", rare);
        }
        sys->prepare_player(engine, 0);
        auto& player = sys->players[0];
        player.stats.meichuritsu = player.stats.tsuyosa = 1000;
        ModelScriptContext hit;
        hit.category = "ENEMY";
        hit.name = enemy->info_name;
        hit.index = 0;
        hit.shooter = 0;
        hit.shooter_name = player.digimon;
        hit.bullet_kind = 10000;
        engine.push_model_context(std::move(hit));
        const bool ran = engine.run_script("hit_e_goburi.lua");
        engine.pop_model_context();
        int defeats = 0;
        for (const auto& event : engine.take_port_events()) {
            if (event.kind != PortEvent::Kind::enemy_defeated) continue;
            ++defeats;
            check(event.value == record && event.slot == 0 && event.extra == int(crowned), "crown: correct record, killer and crown");
        }
        check(ran && defeats == 1, "crown: the hit script reports exactly one defeat");
    };
    defeat(1, 0, false);
    defeat(379, 0, true);
    defeat(391, 0, true);
    defeat(1, 2, true);
    engine.set_online(OnlineRules{});
}

// 3.7, dungeon_of_the_own_world with the game's scripts: a guest meets a host
// who has beaten the Humid Cave, goes home and walks into the own cave. Its
// boss is there (dng101b2's mat g08 starts Blossomon unless flag 119 is on).
void own_cave_after_a_visit(const std::filesystem::path& data) {
    namespace o = dw4::game::online;
    namespace w = o::wire;
    Engine engine(data);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_online_tests_cards");
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    sys->players[0].joined = true;
    sys->players[0].digimon = "p_agumon";
    o::EngineHooks hooks;
    hooks.engine = [&]() -> Engine& { return engine; };
    o::GameEngineLink link(hooks, {});
    link.start_online(0, 0b0001);
    RoomStory story;
    story.flags[1] = 1;
    story.revision = 1;
    const auto go = [&](const char* stage, w::Decision decision, w::StoryMode mode, std::uint32_t wid, std::uint32_t bridge = 0) {
        w::BarrierOk ok;
        ok.decision = decision;
        ok.slot_map = {0, -1, -1, -1};
        ok.mode = decision == w::Decision::dissolve ? w::Mode::hub : w::Mode::solo;
        ok.story_mode = mode;
        ok.story = story::encode_story(story);
        ok.story_revision = story.revision;
        ok.wid = wid;
        ok.bridge = bridge;
        engine.request_stage(stage);
        link.set_barrier(ok);
        for (int i = 0; i < 40 && engine.barrier_set(); ++i) host_step(engine, {}, nullptr);
        for (int i = 0; i < 1800 && !(engine.stage_active() && engine.joinable()) && !(engine.stage_active() && Engine::hub_stage(stage)); ++i)
            host_step(engine, {}, nullptr);
        for (int i = 0; i < 300; ++i) host_step(engine, {}, nullptr);
        check(!engine.barrier_set() && engine.stage_active() && engine.stage_name() == stage, std::string("own cave: in ") + stage);
    };
    go("stag0101", w::Decision::new_instance, w::StoryMode::replace, 7);
    engine.counters()[2] = 101; // the host's engine, which a JOIN takes over
    engine.flags()[119] = 1;
    go("stagml11", w::Decision::dissolve, w::StoryMode::replace, 0);
    go("dng101b1", w::Decision::new_instance, w::StoryMode::merge, 8);
    check(engine.counters()[2] == 101, "own cave: the first floor names the cave");
    go("dng101b2", w::Decision::new_instance, w::StoryMode::merge, 8);
    std::optional<Vec3f> mat;
    for (const auto& box : engine.get<MatCtrlManager>()->mat_boxes())
        if (box.name == "matg08") mat = Vec3f{(box.min.x + box.max.x) / 2, 10, (box.min.z + box.max.z) / 2};
    check(mat.has_value(), "own cave: the boss's mat");
    std::ostringstream at;
    at << "V<" << mat->x << ',' << mat->y << ',' << mat->z << ">/V<0,90,0>";
    place_member(engine, 0, at.str().c_str());
    const auto boss = [&] {
        const auto* ram = engine.get<ModelCtrlManager>()->find("e_blosso", 0);
        return ram && ram->generated;
    };
    int waited = 0;
    for (; waited < 1200 && !boss(); ++waited) host_step(engine, {}, nullptr);
    check(boss(), "own cave: its boss waits for the member (flag 119 is " + std::to_string(int(engine.flags()[119])) + ")");
    go("dng310f1", w::Decision::new_instance, w::StoryMode::merge, 8, 1 | (1u << 25));
    check(engine.counter(2) == 310 && engine.flag_on(100) && engine.flag_on(186) && !engine.flag_on(119),
          "NEW runs floor 1 with shared switches but no foreign dungeon flags");
    link.merge_bridge((1u << 13) | (1u << 25));
    check(link.bridge_progress() == 1 && engine.flag_on(147), "JOIN retains other floors and reports only the current floor");
    go("dng310f2", w::Decision::new_instance, w::StoryMode::merge, 8, 1);
    check(engine.flag_on(100) && engine.flag_on(186) && (link.bridge_progress() & (1u << 13)),
          "return to floor 2 keeps the group switches");
    std::cout << "  own cave after a visit: Blossomon after " << waited << " frames on its mat\n";
    engine.set_online(OnlineRules{});
}

// The relay keeps stepping through the original pause. A JOIN first
// requested under START waits, the next START belongs to just one player,
// and after a LEAVE solo pause works again even if the owner disconnects.
void solo_status(const std::filesystem::path& data) {
    Scenario sc;
    sc.name = "dng101b1 solo status and weapon cycle";
    sc.stage = "dng101b1";
    sc.species = {"p_agumon"};
    sc.steps = 2520;
    sc.join_at = 1590;
    Planned join;
    join.kind = Planned::join;
    join.slot = 1;
    join.earliest = 1570;
    join.carry = carry_of("p_dorumon", 3, "w_common01");
    Planned leave;
    leave.kind = Planned::remove;
    leave.slot = 1;
    leave.earliest = 2100;
    sc.plan = {join, leave};
    sc.shape = [](std::uint64_t frame, std::array<PadSample, 4>& pads) {
        namespace b = dw4::pad_button;
        pads = {};
        pads[0].connected = pads[1].connected = true;
        if (frame == 1400) pads[0].buttons = b::right;
        if (frame == 1500 || frame == 1850 || frame == 2180) pads[0].buttons = b::start;
        if (frame == 1630 || frame == 1990) pads[0].buttons = b::b;
        if (frame == 1810) pads[0].buttons = b::left;
    };
    sc.edit = [](Engine& engine, std::uint64_t frame) {
        if (frame == 2320) engine.online_mark_leaving(0);
    };
    sc.observe = [](Engine& engine, std::uint64_t frame) {
        const auto* windows = engine.get<SubWindowManager>();
        if (frame == 1440 || frame == 1830) {
            const auto& sockets = engine.get<GameSystem>()->players[0].power_socket;
            check(sockets == (frame == 1440 ? std::vector<int>{1, 2, 0} : std::vector<int>{0, 1, 2}),
                  "solo: right before JOIN, left in the group");
        }
        if (frame != 1590 && frame != 1790 && frame != 1950 && frame != 2270 && frame != 2470) return;
        const bool paused = frame == 1590 || frame == 2270;
        const auto* player = engine.get<ModelCtrlManager>()->player(0);
        check(player && player->frozen == paused && windows->shared_window_open() == paused, "solo: START freezes only when alone");
        check(engine.own_window_open(0) == (frame == 1950), "solo: only a group has private START");
        check(engine.membership_safe() == !paused && engine.joinable() == !paused, "solo: JOIN waits only for the original pause");
    };
    const auto a = run_scenario(data, sc, nullptr);
    check(a.applied.size() == 2 && a.applied[0].frame > 1630 && a.applied[0].frame < 1790 && a.final_present == 1,
          "solo: JOIN after unfreeze, then LEAVE");
    const auto joined = run_joiner(data, sc, a);
    check(compare(a, joined, sc.name) > 900, "solo: catch-up during pause agrees at every live step");
}

// Protocol 58 (Session::menu_yield): somebody waits while a lone member
// stands in its START window. The member's own B, 3 of 30 steps, backs out of
// it from every page, the JOIN applies then, and an engine that takes the
// recorded pads follows bit for bit.
void solo_status_yields(const std::filesystem::path& data) {
    namespace b = dw4::pad_button;
    constexpr std::uint64_t opened = 1500, yields = 1790;
    const std::vector<std::pair<const char*, std::vector<std::uint32_t>>> pages = {
        {"the first page", {}},
        {"one page in", {b::a}},
        {"two pages in", {b::a, b::a}},
        {"four presses in", {b::a, b::a, b::a, b::a}},
        {"the second row, two pages in", {b::down, b::a, b::a}},
        {"the third row, two pages in", {b::down, b::down, b::a, b::a}},
        {"the fourth row, two pages in", {b::down, b::down, b::down, b::a, b::a}},
        {"the last row, two pages in", {b::up, b::a, b::a}},
    };
    std::uint64_t longest = 0;
    for (const auto& [name, presses] : pages) {
        Scenario sc;
        sc.name = std::string("menu yield from ") + name;
        sc.stage = "dng101b1";
        sc.species = {"p_agumon"};
        sc.steps = 2700;
        sc.join_at = 1740; // (the joiner restores inside the window, catches up and goes on through the yield)
        Planned join;
        join.kind = Planned::join;
        join.slot = 1;
        join.earliest = yields;
        join.carry = carry_of("p_dorumon", 3, "w_common01");
        sc.plan = {join};
        bool open = false, at_yield = false;
        std::uint64_t steps = 0, closed = 0;
        std::map<std::uint64_t, std::uint32_t> pressed; // the recorded run's own pad, what the others replay
        sc.shape = [&](std::uint64_t frame, std::array<PadSample, 4>& pads) {
            pads = {};
            pads[0].connected = pads[1].connected = true;
            if (const auto it = pressed.find(frame); it != pressed.end()) {
                pads[0].buttons = it->second;
                return;
            }
            std::uint32_t buttons = frame == opened ? std::uint32_t(b::start) : 0u;
            for (std::size_t i = 0; i < presses.size(); ++i)
                if (frame == opened + 90 + 40 * i) buttons = presses[i];
            if (frame >= yields && open && steps++ % 30 < 3) buttons = b::b;
            pads[0].buttons = pressed[frame] = buttons;
        };
        sc.observe = [&](Engine& engine, std::uint64_t frame) {
            const bool now = engine.get<SubWindowManager>()->shared_status_open();
            if (frame == yields) at_yield = now;
            if (open && !now && frame > yields && !closed) closed = frame;
            open = now;
        };
        const auto a = run_scenario(data, sc, nullptr);
        check(at_yield, sc.name + ": the window was open");
        check(closed && closed - yields < 15 * 60, sc.name + ": B leaves the window within 15 seconds");
        check(a.applied.size() == 1 && a.applied[0].frame < yields + 15 * 60 && a.final_present == 0b0011, sc.name + ": the JOIN applied");
        const auto joined = run_joiner(data, sc, a);
        check(compare(a, joined, sc.name) > 900, sc.name + ": the joiner replays the presses and stays equal");
        std::cout << "  " << sc.name << ": closed after " << closed - yields << " steps, JOIN after " << a.applied[0].frame - yields << '\n';
        longest = std::max(longest, closed - yields);
    }
    check(longest > 30, "menu yield: some page took more than one press");
}

// A teammate opens Disks and then Techniques during our START menu. The
// quick panel belongs to the shared HUD. Only the paused picture hides it.
void quick_panels_in_status(const std::filesystem::path& data) {
    Scenario sc;
    sc.name = "dng101b1 quick panels during private START";
    sc.stage = "dng101b1";
    sc.players = 2;
    sc.species = {"p_agumon", "p_weregaru"};
    sc.steps = 1940;
    sc.edit = [](Engine& engine, std::uint64_t frame) {
        if (frame == 0) {
            auto rules = engine.online();
            rules.player_cameras = rules.present;
            rules.leash_off = true;
            engine.set_online(rules);
        }
        if (frame != 1440) return;
        auto* sys = engine.get<GameSystem>();
        auto& user = sys->players[1];
        user.stats.level = 200;
        user.stats.skill.fill(900);
        sys->prepare_player(engine, 1);
        user.mp = user.max_mp;
        user.disk_count(0) = 4;
    };
    sc.shape = [](std::uint64_t frame, std::array<PadSample, 4>& pads) {
        pads = {};
        pads[0].connected = pads[1].connected = true;
        if (frame == 1500) pads[0].buttons = dw4::pad_button::start;
        if (frame == 1600) pads[1].buttons = dw4::pad_button::l;
        if (frame == 1700) pads[1].buttons = dw4::pad_button::r;
        if (frame == 1800) pads[0].buttons = dw4::pad_button::b;
    };
    int samples = 0;
    sc.listen = [&](Engine& engine) {
        const auto frame = engine.frame();
        if (frame != 1660 && frame != 1760 && frame != 1920) return;
        ++samples;
        const auto at = "quick panel, view " + std::to_string(engine.view_slot()) + ", frame " + std::to_string(frame) + ": ";
        const bool pause = frame < 1800, disk = frame == 1660;
        const bool hidden = pause && engine.view_slot() == 0;
        check(engine.own_window_open(0) == pause && !engine.own_window_open(1), at + "only player one pauses");
        const auto* panels = engine.get<PanelManager>();
        auto* models = engine.get<ModelCtrlManager>();
        const auto* text = engine.get<TextCtlManager>();
        check(panels && models && text && models->player(1) && models->player(1)->panel_open &&
                  panels->disk_under_cursor(1).has_value() == disk,
              at + "player two switches from Disks to Techniques");
        for (const char* name : {"i_wzslbase00", "i_wzslcursel"}) {
            const auto* model = models->find(name, 1);
            check(model && model->node && model->generated && picture_leaves_out(engine, model->node) == hidden, at + name);
        }
        const auto before = engine.net_fingerprint();
        std::vector<DrawItem> items;
        FrameCamera camera;
        Vec4f clear;
        engine.render(items, camera, clear, nullptr);
        bool names = false, counts = false, mp = false;
        for (const auto& item : items) {
            if (!item.geometry) continue;
            const auto line = text->line_of(item.geometry);
            if (!line || !line->text || line->text->empty()) continue;
            names |= line->layer == "WZSELFONT";
            counts |= line->layer == "WZXFONT";
            mp |= line->layer == "WZMPFONT";
        }
        check(names == !hidden && counts == (disk && !hidden) && mp == (!disk && !hidden),
              at + "visible names, disk counts and MP costs match the picture");
        check(engine.net_fingerprint() == before, at + "rendering leaves both panels alone");
    };
    const auto a = run_scenario(data, sc, nullptr, 0);
    const auto b = run_scenario(data, sc, &a.applied, 1);
    check(samples == 6 && compare(a, b, sc.name) == sc.steps, "quick panels: both views agree at every step");
}

// A hit still reaches a member in the START menu. When the capsule comes
// out its screen follows the survivor, with the dungeon behind the players.
void defeat_in_status(const std::filesystem::path& data) {
    Scenario sc;
    sc.name = "dng101b1 defeat in own status window";
    sc.stage = "dng101b1";
    sc.players = 2;
    sc.species = {"p_agumon", "p_dorumon"};
    sc.steps = 1900;
    Planned hit;
    hit.kind = Planned::kill;
    hit.slot = 0;
    hit.earliest = 1620;
    sc.plan = {hit};
    sc.edit = [](Engine& engine, std::uint64_t frame) {
        if (frame != 0) return;
        auto rules = engine.online();
        rules.player_cameras = rules.present;
        rules.leash_off = true;
        engine.set_online(rules);
    };
    sc.shape = [](std::uint64_t frame, std::array<PadSample, 4>& pads) {
        pads = {};
        pads[0].connected = pads[1].connected = true;
        if (frame >= 1500 && frame < 1503) pads[0].buttons = dw4::pad_button::start;
    };
    sc.listen = [](Engine& engine) {
        const auto frame = engine.frame();
        if (frame != 1440 && frame != 1590 && frame != 1650 && frame != 1850) return;
        const bool menu = frame == 1590;
        check(engine.own_window_open(0) == menu && !engine.own_window_open(1), "defeat: only the victim opens START, then it closes");
        check(engine.own_input_held(0) == menu, "defeat: the menu releases the player's input");
        const auto* layers = engine.get<LayerManager>();
        int groups = 0;
        for (const char* name : {"BG01", "BG02", "BG03", "GM01", "GM03"}) {
            const auto* group = layers ? layers->group(name) : nullptr;
            if (!group) continue;
            ++groups;
            check(picture_leaves_out(engine, group) == (menu && engine.view_slot() == 0),
                  "defeat: " + std::string(name) + " hidden only in the open menu, view " +
                      std::to_string(engine.view_slot()) + " frame " + std::to_string(frame));
        }
        check(groups > 0, "defeat: the stage has world layers");
        if (frame == 1850)
            check(engine.picture_slot() == 1 && !engine.get<ModelCtrlManager>()->player(0),
                  "defeat: both pictures now follow the living member");
    };
    const auto a = run_scenario(data, sc, nullptr, 0);
    check(a.applied.size() == 1 && a.applied[0].frame == hit.earliest && a.final_stage == sc.stage, "defeat: the dungeon stays loaded");
    const auto b = run_scenario(data, sc, &a.applied, 1);
    check(compare(a, b, sc.name) == a.fingerprints.size(), "defeat: both views agree at every step");
}

// The weapon preview's question (SubWindowManager::weapon_row) with two members
// in START at once, the offline windows are weapon_row_tests.cpp's. Slot 0
// stands on a weapon of its Device Folder, slot 1 on another line of its own,
// then in its item menu; slot 0 is defeated with its list open. The recorded
// run asks 1,000 times after every step, the second engine (slot 1's machine)
// never.
// Mistakes these checks catch:
// - the question goes to the engine's view slot, to slot 0 or to the first
//   open window: one member reads the other's folder;
// - a view slot without a window falls through to somebody's own window
//   (slots 2 and 3: the third player's picture shows a stranger's weapon);
// - a defeat puts only the top window into state 2: a test on the list alone
//   leaves the panel over the running game;
// - an answer that writes: the two engines part, or their tick states do.
void own_weapon_rows(const std::filesystem::path& data) {
    using Row = SubWindowManager::WeaponRow;
    namespace pb = dw4::pad_button;
    constexpr std::uint64_t open0 = 1500, open1 = 1560, hit_at = 2400, last = 3000;
    Scenario sc;
    sc.name = "dng101b1 two members' weapon rows";
    sc.stage = "dng101b1";
    sc.players = 2;
    sc.species = {"p_agumon", "p_dorumon"};
    sc.steps = last;
    Planned hit;
    hit.kind = Planned::kill;
    hit.slot = 0;
    hit.earliest = hit_at;
    sc.plan = {hit};
    // Behind the three start weapons, other records for each member.
    static constexpr std::array<std::array<int, 3>, 2> records{{{50, 76, 101}, {3, 120, 151}}};
    sc.edit = [](Engine& engine, std::uint64_t frame) {
        if (frame == 0) {
            auto rules = engine.online(); // (as in defeat_in_status)
            rules.player_cameras = rules.present;
            rules.leash_off = true;
            engine.set_online(rules);
        }
        if (frame != 600) return;
        auto* sys = engine.get<GameSystem>();
        for (std::size_t s = 0; s < 2; ++s) {
            auto& devices = sys->players[s].devices;
            check(devices.size() == 3, "weapon rows: three start weapons");
            for (const int record : records[s]) devices.push_back(ItemDevice{0, record, false, 0, int(5 + s)});
        }
    };
    // START, Folder, Device Folder; slot 0 down to line 3, slot 1 to line 4,
    // into its item menu, back, and out.
    sc.shape = [](std::uint64_t frame, std::array<PadSample, 4>& pads) {
        static constexpr std::pair<std::uint64_t, std::uint32_t> both[] = {{0, pb::start}, {100, pb::down}, {200, pb::a},   {300, pb::a},
                                                                            {400, pb::down}, {440, pb::down}, {480, pb::down}};
        static constexpr std::pair<std::uint64_t, std::uint32_t> one[] = {{520, pb::down}, {620, pb::a},  {760, pb::b},
                                                                           {900, pb::b},    {960, pb::b},  {1020, pb::b}, {1080, pb::b}};
        pads = {};
        pads[0].connected = pads[1].connected = true;
        const auto press = [&](std::uint64_t open, const auto& steps, PadSample& pad) {
            for (const auto& [at, button] : steps)
                if (frame >= open + at && frame < open + at + 3) pad.buttons = button;
        };
        press(open0, both, pads[0]);
        press(open1, both, pads[1]);
        press(open1, one, pads[1]);
    };
    bool defeated = false, showed = false; // (the recorded run's)
    int looks = 0;
    std::array<std::map<std::uint64_t, std::uint64_t>, 2> ticks;
    sc.listen = [&](Engine& engine) {
        const auto frame = engine.frame();
        const auto* windows = engine.get<SubWindowManager>();
        if (engine.view_slot() == 0) {
            const auto& players = engine.get<GameSystem>()->players;
            const auto at = [&](int slot) { return "weapon rows: slot " + std::to_string(slot) + " at frame " + std::to_string(frame) + ": "; };
            std::array<std::optional<Row>, 4> rows;
            for (int i = 0; i < 1000; ++i) rows[std::size_t(i % 4)] = windows->weapon_row(engine, i % 4);
            check(!rows[2] && !rows[3], at(2) + "no window, no answer");
            for (int s = 0; s < 2; ++s) {
                const auto& row = rows[std::size_t(s)];
                if (!row) continue;
                check(engine.own_window_open(s) && row->player == s, at(s) + "the answer is its own window's");
                check(players[std::size_t(s)].hp > 0, at(s) + "no answer from the step of the defeat on");
                // Never the other member's weapons, neither the row nor its neighbours.
                for (const int record : records[std::size_t(1 - s)])
                    check((!row->weapon || row->weapon->record != record) &&
                              std::find(row->around.begin(), row->around.end(), record) == row->around.end(),
                          at(s) + "record " + std::to_string(record) + " is the other member's");
            }
            const auto stands = [&](int slot, int line) {
                const auto& row = rows[std::size_t(slot)];
                check(row && row->settled && row->place == Row::Place::list && row->weapon, at(slot) + "a weapon of the Device Folder");
                check(row->weapon->pack() == players[std::size_t(slot)].devices[std::size_t(line)].pack(),
                      at(slot) + "line " + std::to_string(line) + ", not record " + std::to_string(row->weapon->record));
                ++looks;
            };
            if (frame == open1 + 610) {
                stands(0, 3);
                stands(1, 4);
            }
            if (frame == open1 + 740) {
                stands(0, 3);
                check(rows[1] && !rows[1]->settled && !rows[1]->weapon && rows[1]->place == Row::Place::menu, at(1) + "its item menu, not settled");
                ++looks;
            }
            if (frame == hit_at - 5) {
                stands(0, 3);
                stands(1, 4);
            }
            // The step of the defeat: slot 0's answer goes, slot 1's stays.
            if (showed && players[0].hp <= 0) {
                defeated = true;
                check(!rows[0], at(0) + "defeated: no answer in the same step");
                stands(1, 4);
            }
            showed = rows[0].has_value();
        }
        // The windows are closed again: the whole tick state.
        if (frame >= last - 100 && frame % 20 == 0 && !windows->window_open() && engine.state_safe())
            ticks[std::size_t(engine.view_slot() & 1)][frame] = engine.tick_state_hash();
    };
    const auto a = run_scenario(data, sc, nullptr, 0);
    check(looks == 7 && defeated, "weapon rows: every look taken (" + std::to_string(looks) + "), the defeat seen with the list open");
    check(a.applied.size() == 1 && a.applied[0].frame == hit_at && a.final_stage == sc.stage, "weapon rows: the defeat, the dungeon stays");
    const auto b = run_scenario(data, sc, &a.applied, 1);
    check(compare(a, b, sc.name) == a.fingerprints.size(), "weapon rows: 1,000 questions a step change nothing");
    check(!ticks[0].empty() && ticks[0] == ticks[1], "weapon rows: the same tick states after the windows (" + std::to_string(ticks[0].size()) + ")");
    std::cout << "  " << sc.name << ": each member its own row, none for the others, none from the defeat on; " << ticks[0].size()
              << " equal tick states\n";
}

// Undead Yard: the original reward script totals only *joined* players.
// Run the real dungeon opening, supply the kill split at the exit and talk
// to the actual Digi-Elf through hit_n_digilfm.lua in the private lobby.
void undead_yard(const std::filesystem::path& data) {
    namespace o = dw4::game::online;
    namespace w = o::wire;
    const auto run = [&](int own, int count, std::array<int, 4> kills, int difficulty, int time, bool unlock,
                         bool took = true, bool different = false, bool wipe = false) {
        const std::string what = "yard: slot " + std::to_string(own) + " of " + std::to_string(count) +
                                 ", time " + std::to_string(time) + ", kills " + std::to_string(kills[0]) + ": ";
        auto holder = std::make_unique<Engine>(data);
        auto& e = *holder;
        auto& sys = *e.get<GameSystem>();
        CardSetting none;
        none.mode = CardSetting::Mode::none;
        e.set_card_setting(0, none);
        e.set_card_setting(1, none);
        if (auto* sound = e.get<SoundManager>()) (void)sound->missing_cues(e, {});
        sys.direct_start = true;
        sys.ninzu = count;
        for (int s = 0; s < count; ++s) {
            auto& p = sys.players[std::size_t(s)];
            p.joined = true;
            p.digimon = "p_agumon";
        }
        o::EngineHooks hooks;
        hooks.engine = [&]() -> Engine& { return e; };
        o::RoomSettings settings;
        sys.difficulty = settings.difficulty = different ? 1 : difficulty;
        o::GameEngineLink link(hooks, settings);
        link.start_online(own, std::uint8_t((1 << count) - 1));
        e.set_pad_input_enabled(true);
        e.flags()[90] = e.flags()[409] = e.flags()[424] = 1;
        // A helper was still doing another quest at home.
        e.flags()[took ? 377 : 378] = 1;
        if (!took) {
            e.counters()[3] = 13;
            sys.flag_folder[11] = 1;
        }
        if (different) e.counters()[2] = 902;
        RoomStory home;
        home.flags[90] = 1;
        const auto enter = [&](const char* stage, bool back) {
            w::BarrierOk ok;
            ok.decision = back ? w::Decision::dissolve : w::Decision::new_instance;
            ok.mode = back ? w::Mode::hub : w::Mode::sealed;
            ok.wid = back ? 0 : 7;
            ok.own_slot = std::uint8_t(back ? 0 : own);
            if (back) {
                ok.slot_map[std::size_t(own)] = 0;
            } else {
                for (int s = 0; s < count; ++s) ok.slot_map[std::size_t(s)] = std::int8_t(s);
            }
            ok.story_mode = own && (back || e.stage_name().empty()) ? w::StoryMode::replace : w::StoryMode::merge;
            ok.story = story::encode_story(home);
            ok.settings.difficulty = std::uint8_t(back ? settings.difficulty : difficulty);
            e.request_stage(stage);
            link.set_barrier(ok);
        };
        std::array<PadSample, 4> pads{};
        pads[0].connected = true;
        const auto step = [&](int f) {
            pads[0].buttons = f % 16 == 3 ? dw4::pad_button::a : 0;
            e.step(pads);
            if (!e.held()) e.traverse_scene();
        };
        enter("dngq2b1e", false);
        // A FOLLOW join gets the host's session flags from its snapshot.
        e.flags().erase(378);
        e.counters()[2] = 0; // the host's fresh first floor, not the visitor's old dungeon
        e.flags()[377] = 1;
        sys.flag_folder.erase(11);
        for (int f = 0; f < 2500; ++f) {
            step(f);
            if (e.stage_active() && e.flag_on(385) && e.counter(0) > 0 && !e.demo().running()) break;
        }
        check(e.counter(2) == 902 && e.session_context_hash() == 5 && sys.difficulty == difficulty, what + "quest started");
        // The second floor keeps the first one's score. An ordinary
        // change of floor must leave the per-slot counts alone.
        if (count == 4 || difficulty) {
            e.counters()[3] = 15;
            e.counters()[4] = 27;
            const char* next = difficulty ? "dngq2b2h" : "dngq2b2e";
            enter(next, false);
            for (int f = 0; f < 2500 && (e.barrier_set() || !e.stage_active() || e.demo().running()); ++f) step(f);
            check(e.stage_name() == next && e.counter(3) == 15 && e.counter(4) == 27, what + "second floor");
        }
        e.counters()[0] = time;
        for (int s = 0; s < 4; ++s) e.counters()[3 + s] = kills[std::size_t(s)];
        if (wipe) {
            for (const int f : {377, 385, 409, 424, 571}) e.flags().erase(f);
            e.counters()[2] = 0;
        }
        if (different) e.flags()[105] = 1;
        enter("stagml11", true);
        for (int f = 0; f < 2500 && (e.barrier_set() || !e.stage_active() || !e.has_script("treasure02.lua") || e.demo().running()); ++f)
            step(f);
        check(!e.barrier_set() && e.has_script("treasure02.lua") && e.online().present == 1, what + "private lobby");
        if (!took || different || wipe) {
            check(!e.flag_on(385) && e.flag_on(377) == (took && !wipe), what + "no borrowed completion");
            if (!took)
                check(e.flag_on(378) && e.counter(3) == 13 && sys.flag_folder[11] == 1, what + "own quest restored");
            if (wipe) check(e.counter(3) == kills[0], what + "no credit on a wipe");
            if (different) check(e.counter(2) == 902 && !e.flag_on(105), what + "no borrowed dungeon flags");
            return;
        }
        auto& p = sys.players[0];
        for (int i = 0; i < (difficulty ? 5 : 2); ++i) p.base_isuse[std::size_t(i)] = 1;
        p.base_exp[0] = 200;
        p.base_exp[1] = 2;
        const std::size_t form = difficulty ? 7 : 6;
        check(!p.base_isuse[form] && !e.flag_on(416), what + "unclaimed");
        ModelScriptContext talk;
        talk.category = "NPC";
        talk.name = "n_digilfm";
        talk.index = 2;
        talk.shooter = 0;
        talk.shooter_name = p.digimon;
        e.push_model_context(talk);
        const bool ran = e.run_script("hit_n_digilfm.lua");
        e.pop_model_context();
        for (int f = 0; f < 320; ++f) step(f);
        check(ran && e.flag_on(416) && !e.flag_on(385), what + "turned in");
        check(bool(p.base_isuse[form]) == unlock, what + "personal reward from the team score");
    };
    run(0, 1, {279}, 0, 800, true);
    run(0, 2, {159, 120}, 0, 800, true);
    run(1, 2, {159, 120}, 0, 800, true);
    run(3, 4, {50, 80, 74, 75}, 0, 800, true);
    run(0, 2, {159, 119}, 0, 800, false);
    run(0, 2, {150, 152}, 1, 600, true);
    run(1, 2, {150, 152}, 1, 600, true);
    run(1, 2, {150, 152}, 1, 599, false);
    run(1, 2, {279, 0}, 0, 800, false, false);
    run(1, 2, {159, 120}, 0, 800, false, true, true);
    run(0, 2, {159, 120}, 0, 800, false, true, false, true);
}

void data_scenarios(const std::filesystem::path& data) {
    // Development shortcuts for the travel gate, travel JOINs, defeat in START
    // and the weapon rows of two members.
    if (const char* only = std::getenv("DW4_ONLINE_TESTS_ONLY"); only && std::string_view(only) == "cross") {
        link_restore_with_data(data);
        cross_stage_restore(data);
        return;
    } else if (only && std::string_view(only) == "travel") {
        travel_joins(data);
        return;
    } else if (only && std::string_view(only) == "yield") {
        solo_status_yields(data);
        return;
    } else if (only && std::string_view(only) == "panels") {
        quick_panels_in_status(data);
        return;
    } else if (only && std::string_view(only) == "defeat") {
        crowned_enemy(data);
        solo_status(data);
        defeat_in_status(data);
        return;
    } else if (only && std::string_view(only) == "cave") {
        own_cave_after_a_visit(data);
        return;
    } else if (only && std::string_view(only) == "yard") {
        undead_yard(data);
        return;
    } else if (only && std::string_view(only) == "rows") {
        own_weapon_rows(data);
        return;
    }
    crowned_enemy(data);
    solo_status(data);
    solo_status_yields(data);
    quick_panels_in_status(data);
    defeat_in_status(data);
    own_weapon_rows(data);
    undead_yard(data);
    home_with_data(data);
    own_cave_after_a_visit(data);
    link_restore_with_data(data);
    cross_stage_restore(data);
    travel_joins(data);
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
    far_sounds(data);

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
        bonus_rates();
        level_orders();
        snapshot_bytes();
        level_sync_bytes();
        carries_and_barriers();
        session_tables();
        forbidden_environment();
        rules_offline_defaults();
        rules_cheats_and_resets();
        rules_input_masking();
        rules_pad_redirect();
        rules_context_hash();
        rules_field_personal();
        rules_guards();
        rules_replay_and_split_without_players();
        barrier_without_data();
        dissolve_through_the_link();
        return_mat_of_a_guest();
        dungeon_of_the_own_world();
        story_at_the_barrier();
        world_paths_without_data();
        restore_through_the_link();
        restore_with_rules();
        title_application_at_every_game_start();
        leaving_redirect();
        scoped_commands();
        std::string data = argc > 1 ? argv[1] : "";
        if (data.empty())
            if (const char* env = std::getenv("DW4_TEST_DATA")) data = env;
        if (argc > 2 && std::string_view(argv[2]) == "far_sounds") {
            far_sounds(data);
            std::cout << checks << " online checks passed\n";
            return 0;
        }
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
