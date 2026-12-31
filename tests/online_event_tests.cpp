// What the rates of an online event (BonusRates, docs/PLAYER_GUIDE.md "Bonus
// events") do inside the engine. All with the game data (argument 1, the CMake
// cache value DW4_TEST_DATA), in stag0101 with one member:
//  - finds: the colours' chances for each difficulty, the level rule's edges,
//    armour, Mods; the draws of the system generator and their order, written
//    a second time here (every member of a group must draw alike);
//  - drops: the same through the enemy generator's real lists, and the finds
//    and draws of an event without colours and Mods equal to no event's;
//  - pickups: Bits and X-Data at the rate of the kill, the host's notice;
//  - the party's EXP;
//  - a tick state between a drop and its pickup, and the peer check.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/engine/random.hpp"
#include "dw4/engine/tick_state.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::PadSample;
using ModelRam = ModelCtrlManager::ModelRam;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

constexpr std::uint8_t kWeapons = BonusRates::weapons, kArmor = BonusRates::armor, kBound = BonusRates::level_bound;
constexpr std::uint8_t kBoth = kWeapons | kArmor;
constexpr const char* kDifficulty[] = {"Normal", "Hard", "Very Hard"};
constexpr const char* kColor[] = {"blue", "green", "yellow", "orange", "purple"};
constexpr std::array<int, 5> kLow{1, 31, 101, 501, 1000}, kHigh{30, 100, 500, 999, 1000};
// The table the website suggests: a row for each difficulty.
constexpr std::array<std::array<std::uint16_t, 5>, 3> kSuggested{{{2000, 600, 100, 10, 0}, {2000, 1000, 300, 50, 5}, {2000, 1200, 500, 100, 10}}};

// 0 without a +value, 1 blue to 5 purple.
int color_of(int value) {
    int color = 0;
    while (color < 5 && value >= kLow[std::size_t(color)]) ++color;
    return color;
}
BonusRates one_color(int color, int chance, int flags) {
    BonusRates rates{.flags = std::uint8_t(flags)};
    rates.color[std::size_t(color)] = std::uint16_t(chance);
    check(rates.valid(), "rates a relay can send");
    return rates;
}

struct Find {
    ItemDevice device;
    SystemRandom random;
    bool operator==(const Find& o) const { return device.pack() == o.device.pack() && random == o.random; }
};

// The rules written a second time, with the order of the draws: 1. one draw
// for all five colours; 2. the value of a colour in reach; 3. the Mods'
// chance; 4. their number. The better of the two always stays.
Find by_the_rules(Find f, const BonusRates& rates, int level) {
    const auto draw = [&](int below) { return int(f.random() % std::uint32_t(below)); };
    auto& d = f.device;
    if (d.type > 2 || d.record == std::array{276, 31, 44}[std::size_t(d.type)]) return f;
    if (rates.colors() && (rates.flags & (d.type == 0 ? kWeapons : kArmor))) {
        const int roll = draw(10000);
        int end = 0;
        for (std::size_t c = 0; c < 5; ++c) {
            const int begin = end;
            end += rates.color[c];
            if (roll < begin || roll >= end) continue;
            const int high = (rates.flags & kBound) ? std::min(kHigh[c], level + 1) : kHigh[c];
            if (high >= kLow[c]) d.value = std::max(d.value, kLow[c] + draw(high - kLow[c] + 1));
        }
    }
    if (rates.mods && d.type < 2 && draw(10000) < rates.mods) {
        constexpr std::array<int, 6> share{0, 2800, 1800, 900, 400, 100};
        int all = 0;
        for (int n = rates.mods_min; n <= 5; ++n) all += share[std::size_t(n)];
        const int roll = draw(all);
        int end = 0;
        for (int n = rates.mods_min; n <= 5; ++n)
            if (const int begin = end; roll >= begin && roll < (end += share[std::size_t(n)])) d.rank = std::max(d.rank, n);
    }
    return f;
}

// `hits` of `tries` against a chance in basis points: within 4.5 standard
// deviations. The draws start at a fixed seed, so a run never differs.
void share(int hits, int tries, double chance, const std::string& what) {
    const double p = chance / 10000, expected = tries * p, slack = 4.5 * std::sqrt(tries * p * (1 - p));
    if (std::abs(hits - expected) > slack + 1e-9)
        throw std::runtime_error(what + ": " + std::to_string(hits) + " of " + std::to_string(tries) + " instead of " + std::to_string(expected));
    ++checks;
}

// The engine's log (a line for each spawn and each drop) off, for loops of
// thousands of kills.
struct Quiet {
    std::streambuf* before = std::cerr.rdbuf(nullptr);
    ~Quiet() {
        std::cerr.rdbuf(before);
        std::cerr.clear();
    }
};

// stag0101, one member on the ground, every generator at rest.
struct Rig {
    Engine engine;
    GameSystem* sys;
    ModelCtrlManager* models;
    GeneraterManager* generators;
    std::array<PadSample, 4> pads{};

    explicit Rig(const std::filesystem::path& data) : engine(data) {
        engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_online_event_tests_cards");
        sys = engine.get<GameSystem>();
        models = engine.get<ModelCtrlManager>();
        generators = engine.get<GeneraterManager>();
        sys->direct_start = true;
        sys->players[0].joined = true;
        OnlineRules rules;
        rules.enabled = true;
        rules.present = 1;
        engine.set_online(rules);
        engine.set_split_identity(0);
        engine.request_stage("stag0101");
        pads[0].connected = true;
        for (int i = 0; i < 1000; ++i) step();
        check(engine.staff_safe(0, true) && player().stats.ready, "a live player");
        generator("RESET");
    }
    ~Rig() { engine.set_online({}); }

    GameSystem::PlayerSlot& player() { return sys->players[0]; }
    void step() {
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
    }
    void generator(std::string_view command, const char* name = nullptr) {
        Packet packet;
        if (name) packet.strings.emplace_back(name);
        engine.messenger().send(engine, "GENERATER", std::nullopt, -1, command, packet);
    }
    // The next list roll (a draw % 10000) lies in roll .. roll + 19.
    static void aim(int roll) {
        auto& random = fight::generator();
        for (int i = 0; i < 100000; ++i) {
            auto peek = random;
            if (const int v = int(peek() % 10000u); v >= roll && v < roll + 20) return;
            (void)random();
        }
        throw std::runtime_error("no such roll");
    }
    // One enemy of a generator falls, through the real update: what it
    // dropped. Without `seeded` the system generator goes on from where it is.
    ModelRam* kill(const char* name, int roll, int difficulty, const BonusRates& rates, bool seeded = true) {
        engine.set_bonus_rates(rates);
        sys->difficulty = difficulty;
        for (auto& m : models->rams())
            if (m->category == "ITEM" || m->category == "ENEMY") m->generated = false;
        generator("RESTART", name);
        generators->update(engine);
        generator("STOP", name);
        const auto waves = generators->waves();
        check(waves.size() == 1 && waves[0].name == name && !waves[0].members.empty(), std::string("the test wave starts: ") + name);
        auto* enemy = models->find(waves[0].enemy, waves[0].members[0]);
        enemy->hp = 0;
        enemy->generated = false;
        if (seeded) fight::generator().seed(5150);
        aim(roll);
        generators->update(engine);
        for (const int member : waves[0].members) models->find(waves[0].enemy, member)->generated = false;
        generator("RESET", name);
        for (auto& m : models->rams())
            if (m->category == "ITEM" && m->generated && m->item_table >= 0) return m.get();
        return nullptr;
    }
};

// ---------------------------------------------------------------------------
// Finds
// ---------------------------------------------------------------------------
const ItemDevice kWeapon{0, 0}, kCore{1, 5}, kBoard{2, 7}, kChip{3, 3};

void colors(Rig& rig) {
    int& level = rig.player().stats.level;
    auto& random = fight::generator();
    random.seed(6043);
    for (const int lvl : {99, 100, 499, 500, 998, 999}) {
        level = lvl;
        for (int n = 0; n < 128; ++n) {
            for (const auto& source : {kWeapon, kCore, kBoard, kChip}) {
                auto actual = roll_item_device(source.type + 3, source.record, level);
                const auto before = random;
                Find expected{actual, before};
                if (source.type < 3) {
                    // A Board draws only its value. No second rank or Mod roll.
                    const int second = roll_item_device(5, 0, level).value;
                    expected.device.value = std::max(expected.device.value, second);
                    expected.random = random;
                    expected = by_the_rules(expected, {.color = {0, 0, 600, 300, 5}, .flags = kBoth | kBound}, level);
                }
                random = before;
                add_ultimate_bonus(rig.engine, actual);
                check(Find{actual, random} == expected && actual.value <= level + 1, "Ultimate value and colour, draw for draw");
            }
        }
    }
    // What the event makes of a device, checked against the rules above.
    const auto find = [&](ItemDevice device, const BonusRates& rates) {
        const auto expected = by_the_rules({device, random}, rates, level);
        add_event_bonus(rig.engine, device, rates);
        check(Find{device, random} == expected, "an event's find follows the rules, draw for draw");
        return device;
    };
    // The number of draws a call takes.
    const auto draws = [&](const ItemDevice& device, const BonusRates& rates) {
        auto before = random;
        (void)find(device, rates);
        int n = 0;
        while (!(before == random)) {
            (void)before();
            check(++n <= 4, "at most four draws");
        }
        return n;
    };
    random.seed(5150);

    // Each colour alone, always: its band, both ends reached, two draws.
    level = 1;
    for (int c = 0; c < 5; ++c)
        for (const auto& device : {kWeapon, kCore, kBoard}) {
            const auto rates = one_color(c, 10000, device.type == 0 ? kWeapons : kArmor);
            int low = 9999, high = 0;
            for (int i = 0; i < 4000; ++i) {
                const auto got = find(device, rates);
                low = std::min(low, got.value);
                high = std::max(high, got.value);
                check(got.rank == 0 && got.record == device.record && !got.flag, "only the value changes");
            }
            check(low == kLow[std::size_t(c)] && high == kHigh[std::size_t(c)], std::string("the whole band without the level rule: ") + kColor[c]);
            check(draws(device, rates) == 2, "a hit takes the colour's draw and the value's");
        }

    // Bound to the level: the first level of each colour, and what it gives.
    const auto most = [&](int at_level, int c) {
        level = at_level;
        int high = 0;
        for (int i = 0; i < 4000; ++i) high = std::max(high, find(kWeapon, one_color(c, 10000, kWeapons | kBound)).value);
        check(high == 0 || color_of(high) == c + 1, "never another colour");
        return high;
    };
    const std::array<std::array<int, 3>, 16> edges{{{1, 0, 2}, {5, 0, 6}, {28, 0, 29}, {29, 0, 30}, {30, 0, 30}, {999, 0, 30}, {5, 1, 0}, {29, 1, 0},
                                                    {30, 1, 31}, {99, 1, 100}, {99, 2, 0}, {100, 2, 101}, {499, 3, 0}, {500, 3, 501}, {998, 4, 0}, {999, 4, 1000}}};
    for (const auto& [at_level, c, high] : edges)
        check(most(at_level, c) == high, std::string(kColor[c]) + " at level " + std::to_string(at_level) + " reaches +" + std::to_string(high));
    level = 5;
    check(draws(kWeapon, one_color(1, 10000, kWeapons | kBound)) == 1, "a colour out of reach: nothing, and exactly one draw");
    level = 29;
    for (int i = 0; i < 2000; ++i) {
        const auto got = find(kWeapon, BonusRates{.color = {0, 5000, 5000}, .flags = kWeapons | kBound});
        check(got.value == 0, "out of reach never falls back to a lower colour");
    }

    // The better one stays, and the draws are the same either way.
    level = 100;
    const auto green = one_color(1, 10000, kBoth);
    for (int value : {0, 1, 30, 100, 101, 1000}) {
        auto device = kWeapon;
        device.value = value;
        device.rank = 3;
        random.seed(5150);
        const auto got = find(device, green);
        const auto after = random;
        random.seed(5150);
        const auto plain = find(kWeapon, green);
        check(after == random && got.value == std::max(value, plain.value) && got.rank == 3, "a natural value of " + std::to_string(value));
    }

    // Weapons, armour, chips and the rows without an item.
    level = 999;
    BonusRates every{.color = {2000, 2000, 2000, 2000, 2000}, .mods = 10000, .mods_min = 1, .flags = kBoth};
    check(draws(kWeapon, every) == 4 && draws(kCore, every) == 4, "a weapon and a Core: a colour and Mods");
    check(draws(kBoard, every) == 2 && find(kBoard, every).rank == 0, "a Board: a colour, never Mods");
    check(draws(kChip, every) == 0 && find(kChip, every).pack() == kChip.pack(), "a chip: nothing, no draw");
    for (const auto& none : {ItemDevice{0, 276}, ItemDevice{1, 31}, ItemDevice{2, 44}})
        check(draws(none, every) == 0 && find(none, every).pack() == none.pack(), "a row without an item: nothing, no draw");
    every.flags = kWeapons;
    check(draws(kWeapon, every) == 4 && draws(kCore, every) == 2 && draws(kBoard, every) == 0, "colours for weapons only");
    every.flags = kArmor;
    check(draws(kWeapon, every) == 2 && draws(kCore, every) == 4 && draws(kBoard, every) == 2, "colours for armour only");
    for (const auto& quiet : {BonusRates{}, BonusRates{.exp = 200, .bits = 200, .drop = 200, .xdata = 200, .party = 50}, BonusRates{.boss = 3, .flags = kBound}})
        check(draws(kWeapon, quiet) == 0 && draws(kCore, quiet) == 0, "no colour, no Mods: no draw");

    // Any rates, any device, any level: draw for draw the rules above.
    random.seed(5150);
    SystemRandom dice;
    dice.seed(77);
    for (int i = 0; i < 20000; ++i) {
        const auto any = [&](int below) { return int(dice() % std::uint32_t(below)); };
        BonusRates rates;
        for (auto& chance : rates.color) chance = std::uint16_t(any(3) ? any(2001) : 0);
        if (rates.colors()) rates.flags = std::uint8_t(1 + any(3) + (any(2) ? kBound : 0));
        if (any(2)) {
            rates.mods = std::uint16_t(1 + any(10000));
            rates.mods_min = std::uint8_t(1 + any(5));
        }
        check(rates.valid(), "rates a relay can send");
        level = any(4) ? 1 + any(999) : std::array{29, 30, 99, 100, 499, 500, 998, 999}[std::size_t(any(8))];
        const auto natural = roll_item_device(3 + any(4), any(31), level);
        const auto got = find(natural, rates);
        check(got.value >= natural.value && got.rank >= natural.rank && (got.pack() == natural.pack() || GameSystem::cheat_device_valid(rig.engine, got)),
              "never lower, never beyond what the game holds");
    }

    // The level sync: a lowered player 1 gets the colours of the level he plays at, not of his own.
    level = 999;
    int& cap = rig.player().stats.level_cap;
    cap = 33;
    int low = 9999, high = 0;
    for (int i = 0; i < 2000; ++i) {
        auto device = kWeapon;
        add_event_bonus(rig.engine, device, one_color(1, 10000, kWeapons | kBound));
        low = std::min(low, device.value);
        high = std::max(high, device.value);
    }
    check(low == 31 && high == 34, "level 999 playing at 33: green +" + std::to_string(low) + " to +" + std::to_string(high) + " instead of +31 to +34");
    for (int i = 0; i < 2000; ++i) {
        auto device = kWeapon;
        add_event_bonus(rig.engine, device, one_color(2, 10000, kWeapons | kBound));
        check(device.value == 0, "yellow is out of his reach there");
    }
    cap = 0;
    level = 1;
}

void mods(Rig& rig) {
    auto& random = fight::generator();
    random.seed(5150);
    constexpr std::array<int, 6> shares{0, 2800, 1800, 900, 400, 100};
    for (int least = 1; least <= 5; ++least) {
        int all = 0;
        for (int n = least; n <= 5; ++n) all += shares[std::size_t(n)];
        constexpr int tries = 20000;
        for (const int chance : {10000, 2500}) {
            const BonusRates rates{.mods = std::uint16_t(chance), .mods_min = std::uint8_t(least)};
            check(rates.valid(), "rates a relay can send");
            std::array<int, 6> found{};
            for (int i = 0; i < tries; ++i) {
                auto device = i % 2 ? kWeapon : kCore;
                add_event_bonus(rig.engine, device, rates);
                check(device.value == 0 && device.rank >= 0 && device.rank <= 5, "only the Mods change");
                ++found[std::size_t(device.rank)];
            }
            const auto what = "at least " + std::to_string(least) + " Mods at " + std::to_string(chance / 100) + " %";
            share(tries - found[0], tries, chance, what);
            for (int n = 1; n <= 5; ++n)
                share(found[std::size_t(n)], tries, n < least ? 0.0 : double(chance) * shares[std::size_t(n)] / all, what + ", exactly " + std::to_string(n));
        }
    }
    // More natural Mods stay.
    for (int rank = 0; rank <= 5; ++rank) {
        random.seed(5150);
        auto device = kWeapon;
        add_event_bonus(rig.engine, device, {.mods = 10000, .mods_min = 1});
        const auto after = random;
        random.seed(5150);
        ItemDevice natural{0, 0, false, rank, 7};
        add_event_bonus(rig.engine, natural, {.mods = 10000, .mods_min = 1});
        check(random == after && natural.rank == std::max(rank, device.rank) && natural.value == 7, "natural Mods: " + std::to_string(rank));
    }
}

// ---------------------------------------------------------------------------
// Drops of the enemy generator
// ---------------------------------------------------------------------------
// What stag0101's lists hold at a list roll: a weapon, a Core and a Board on
// every difficulty, the rows without an item (Very Hard boxes; a box is a
// generator's enemy too), Bits, X-Data and disks.
struct Source {
    const char* generator;
    int difficulty, roll, table, record = -1;
};
constexpr const char* kFirst = "GENE-01";
constexpr std::array<Source, 19> kSources{{
    {kFirst, 0, 100, 3}, {kFirst, 1, 50, 3}, {kFirst, 2, 610, 3},                                                 // weapons
    {"GBOX-01", 0, 950, 4}, {"GBOX-01", 1, 520, 4}, {"GBOX-01", 2, 520, 4},                                       // Cores
    {"GENE-14", 0, 50, 5}, {"GENE-14", 1, 450, 5}, {"GENE-14", 2, 730, 5},                                        // Boards
    {"GENE-14", 2, 990, 6}, {"GBOX-01", 2, 2590, 3, 276}, {"GBOX-01", 2, 2740, 4, 31}, {"GBOX-01", 2, 2900, 5, 44}, // a chip, no item
    {kFirst, 0, 1500, 1, 0}, {"GENE-14", 1, 1100, 1, 0}, {"GENE-14", 1, 920, 1, 1}, {"GENE-14", 2, 1340, 1, 2},   // Bits, X-Data
    {kFirst, 0, 2300, 0}, {kFirst, 2, 3000, 0},                                                                   // disks
}};
constexpr const Source& kBits = kSources[13];

void drops(Rig& rig) {
    auto& random = fight::generator();
    auto& p = rig.player();
    struct Drop {
        int table = -1, record{};
        std::uint32_t word{};
        SystemRandom random;
        bool operator==(const Drop&) const = default;
    };
    const auto kill = [&](const Source& s, const BonusRates& rates) {
        const auto* item = rig.kill(s.generator, s.roll, s.difficulty, rates);
        if (!item) return Drop{.random = random};
        return Drop{item->item_table, item->item_record, item->item_device.pack(), random};
    };

    // An event without colours and Mods: the same finds and the same draws.
    for (const auto& source : kSources) {
        const auto plain = kill(source, {});
        check(plain.table == source.table && (source.record < 0 || plain.record == source.record),
              std::string("the list of ") + source.generator + " at " + std::to_string(source.roll));
        for (const auto& rates : {BonusRates{.exp = 200}, BonusRates{.bits = 350}, BonusRates{.xdata = 250}, BonusRates{.party = 50},
                                  BonusRates{.boss = 3, .flags = kBound}, BonusRates{.exp = 200, .bits = 350, .drop = 200, .xdata = 250, .party = 50}})
            check(kill(source, rates) == plain, "a natural hit without a chance for more: unchanged, draw for draw");
    }
    for (int difficulty = 0; difficulty < 3; ++difficulty) {
        const Source miss{kFirst, difficulty, 9700, -1};
        const auto plain = kill(miss, {});
        check(plain.table < 0 && kill(miss, {.bits = 350, .xdata = 250, .party = 50}) == plain && kill(miss, {.color = {10000}, .flags = kBoth}) == plain,
              "a miss: no colour, no draw");
    }
    const Source extra{kFirst, 0, 3300, 3};
    check(kill(extra, {}).table < 0, "a natural miss");
    const auto more = kill(extra, {.drop = 200});
    check(more.table >= 0 && more.table != 2, "2x opens the second interval without a story key");
    check(kill(extra, {.exp = 250, .bits = 300, .drop = 200, .xdata = 300, .party = 100}) == more, "an extra drop, unchanged by the other rates");
    check(kill({kFirst, 0, 6500, -1}, {.drop = 200}).table < 0, "the 2x table still misses beyond its weight");
    check(kill({kFirst, 0, 9700, -1}, {.drop = 1000}).table >= 0, "the multiplied table caps at a guaranteed drop");

    // Colours and Mods on what the list gave, on all three difficulties: the
    // relay has picked the row already, so the engine never asks.
    for (const auto& source : kSources)
        for (const int level : {1, 100, 999})
            for (const auto& rates :
                 {BonusRates{.color = {10000}, .flags = kBoth}, BonusRates{.color = {0, 0, 10000}, .flags = kWeapons}, BonusRates{.mods = 10000, .mods_min = 2},
                  BonusRates{.exp = 200, .bits = 150, .xdata = 200, .color = {3000, 2000, 1000, 500, 100}, .mods = 5000, .mods_min = 3, .flags = kBoth | kBound}}) {
                p.stats.level = level;
                const auto plain = kill(source, {});
                const auto got = kill(source, rates);
                const auto expected = source.table < 3 ? Find{{}, plain.random}
                                                       : by_the_rules({ItemDevice::unpack(plain.word), plain.random}, rates, level);
                check(got.table == plain.table && got.record == plain.record && got.random == expected.random &&
                          (source.table < 3 || got.word == expected.device.pack()),
                      std::string("a real drop follows the rules: ") + kDifficulty[source.difficulty] + ", table " + std::to_string(source.table));
            }
    p.stats.level = 1;

    // The rates of Bits and X-Data go with the drop.
    bool status_ups = false;
    for (const auto& source : kSources) {
        const auto* item = rig.kill(source.generator, source.roll, source.difficulty, {.bits = 300, .xdata = 250});
        check(item && item->item_bits_rate == (source.table != 1 || item->item_record > 3 ? 100 : item->item_record == 0 ? 300 : 250),
              "Bits and X-Data carry their rate, nothing else does");
    }
    // Rules 2 keep Bits and their event multiplier on a real drop.
    rig.engine.cheats().randomizer = {77, randomizer::kRulesPlaces, randomizer::option::loot_places};
    const auto* bits = rig.kill(kFirst, 1500, 0, {.bits = 300, .xdata = 250});
    check(bits && bits->item_table == 1 && bits->item_record == 0 && bits->item_bits_rate == 300, "a place shuffle keeps Bits and the event rate");
    // No list here has a status up. Use the old table shuffle only as a
    // test fixture to produce one from the same Bits roll.
    for (std::uint32_t seed = 1; seed <= 1000; ++seed) {
        rig.engine.cheats().randomizer = dw4::engine::randomizer::legacy_run(seed, true, 0, 0);
        const int record = GeneraterManager::randomized_record(rig.engine, "insItem", 0);
        if (const auto* item = record > 3 ? rig.kill(kFirst, 1500, 0, {.bits = 300, .xdata = 250}) : nullptr) {
            check(item->item_table == 1 && item->item_record == record && item->item_bits_rate == 100, "a status up has no rate");
            status_ups = true;
            break;
        }
    }
    rig.engine.cheats().randomizer = {};
    check(status_ups, "a status up drops");

    // The entered chance against real drops: every weapon of the first
    // generator, its row of the suggested table, level 1, no level rule.
    std::cout << "  real weapon drops by the suggested rows (chance, found):\n";
    for (std::size_t row = 0; row < kSuggested.size(); ++row) {
        const auto& weapon = kSources[row];
        const BonusRates rates{.color = kSuggested[row], .flags = kWeapons};
        std::array<int, 6> found{};
        constexpr int tries = 20000;
        random.seed(5150);
        for (int i = 0; i < tries; ++i) {
            const auto* item = rig.kill(weapon.generator, weapon.roll, weapon.difficulty, rates, false);
            check(item && item->item_table == 3, "a weapon each time");
            ++found[std::size_t(color_of(item->item_device.value))];
        }
        std::cout << "    " << kDifficulty[row] << ':';
        for (int c = 0; c < 5; ++c) {
            std::cout << "  " << kColor[c] << ' ' << rates.color[std::size_t(c)] / 100.0 << "% " << found[std::size_t(c) + 1] * 100.0 / tries << '%';
            // (At level 1 the game's own roll makes 9 weapons in 6000 blue:
            // those the event gave no colour stay so.)
            const double own = c == 0 ? 15.0 * (10000 - rates.colors()) / 10000 : 0.0;
            share(found[std::size_t(c) + 1], tries, rates.color[std::size_t(c)] + own, std::string(kDifficulty[row]) + ' ' + kColor[c]);
        }
        std::cout << '\n';
    }
}

// ---------------------------------------------------------------------------
// Pickups, EXP, checkpoints
// ---------------------------------------------------------------------------
void pickups(Rig& rig) {
    auto& engine = rig.engine;
    auto& p = rig.player();
    // Bits of a real drop, as another record of insItem (each has the same work).
    const auto lying = [&](int record, const BonusRates& rates) {
        auto* item = rig.kill(kBits.generator, kBits.roll, kBits.difficulty, rates);
        check(item && item->item_table == 1 && item->item_record == 0 && item->item_bits_rate == rates.bits, "Bits lie there");
        item->item_record = record;
        if (record) item->item_bits_rate = record <= 3 ? rates.xdata : std::uint16_t(100);
        return item;
    };
    // Walks onto it: what the player got, and the host's notices.
    const auto collect = [&](ModelRam* item, auto value) {
        (void)engine.take_port_events();
        const int before = value();
        for (int i = 0; i < 120 && value() == before; ++i) {
            item->node->matrix = rig.models->player(0)->node->matrix;
            rig.step();
        }
        return value() - before;
    };
    engine.set_port_events(true);
    const auto xdata = [&] { return p.xdata; };
    const auto notices = [&] {
        std::vector<PortEvent> out;
        for (auto& e : engine.take_port_events())
            if (e.kind == PortEvent::Kind::xdata_bonus) out.push_back(std::move(e));
        return out;
    };
    const std::array<int, 4> up{0, 5, 20, 100};
    for (int record = 1; record <= 3; ++record)
        for (const auto& [rate, got] : {std::pair{100, up[std::size_t(record)]}, std::pair{250, up[std::size_t(record)] * 5 / 2}, std::pair{1000, up[std::size_t(record)] * 10}}) {
            const auto what = "X-Data +" + std::to_string(up[std::size_t(record)]) + " at " + std::to_string(rate) + " %";
            check(collect(lying(record, {.xdata = std::uint16_t(rate)}), xdata) == got, what);
            const auto told = notices();
            check(rate == 100 ? told.empty() : told.size() == 1 && told[0].slot == 0 && told[0].value == got && told[0].extra == up[std::size_t(record)],
                  what + ": the host's notice");
        }
    // A status up (record 4, +1 of UPCNT 2) stays what it is.
    const auto status = [&] { return p.upcnt[2]; };
    const int plain_up = collect(lying(4, {}), status);
    check(plain_up > 0 && collect(lying(4, {.bits = 1000, .xdata = 1000}), status) == plain_up && notices().empty(), "a status up is never raised");
    const int kept = p.upcnt[2];
    p.upcnt[2] = 99999;
    auto* plug = lying(4, {});
    for (int i = 0; i < 120 && plug->generated && plug->node; ++i) {
        plug->node->matrix = rig.models->player(0)->node->matrix;
        rig.step();
    }
    check(!plug->generated && status() == 99999, "a Plug at the boost limit keeps the save valid");
    p.upcnt[2] = kept;
    engine.get<GameSystem>()->recalc_player(engine, 0);
    // The event ends between the drop and the pickup, and a checkpoint lies there too.
    const BonusRates event{.exp = 200, .bits = 300, .xdata = 250, .color = {2000, 600, 100}, .mods = 2000, .mods_min = 2, .party = 50, .flags = kBoth | kBound};
    for (const int record : {0, 3}) {
        auto* item = lying(record, event);
        const auto state = engine.save_tick_state();
        const auto hash = engine.net_fingerprint();
        const auto rate = item->item_bits_rate;
        check(rate == (record ? 250 : 300), "the rate of the kill");
        item->item_bits_rate = 100;
        check(engine.net_fingerprint() != hash, "the drop's rate participates in the peer check");
        const auto value = [&] { return record ? p.xdata : p.bits; };
        const int plain = collect(item, value);
        check(notices().empty(), "no notice without a rate");
        engine.set_bonus_rates({});
        engine.apply_tick_state(state);
        check(engine.online().bonus == event && item->item_bits_rate == rate && engine.net_fingerprint() == hash,
              "a checkpoint restores the event and the unclaimed drop");
        engine.set_bonus_rates({});
        check(plain > 0 && collect(item, value) == plain * rate / 100, "the pickup pays the rate of the kill after the event's end");
    }
    engine.set_port_events(false);
    // The relay's own grants and drops are what they say.
    engine.set_bonus_rates({.exp = 1000, .bits = 1000, .drop = 1000, .xdata = 1000, .color = {0, 0, 0, 0, 10000}, .mods = 10000, .mods_min = 5, .flags = kBoth});
    for (auto& m : rig.models->rams())
        if (m->category == "ITEM") m->generated = false;
    const int bits_before = p.bits;
    engine.online_staff({.id = 600, .slot = 0, .op = std::uint8_t(StaffOpKind::set_bits), .a = 5000, .c = 1});
    engine.online_staff({.id = 601, .slot = 0, .op = std::uint8_t(StaffOpKind::drop), .a = 3, .b = 10, .c = 1});
    for (int i = 0; i < 120 && !engine.online().staff.pending.empty(); ++i) rig.step();
    const auto staff_drop = std::find_if(rig.models->rams().begin(), rig.models->rams().end(),
                                         [](const auto& m) { return m->category == "ITEM" && m->generated && m->item_table == 3; });
    check(p.bits == bits_before + 5000, "the relay's grant is never multiplied");
    check(staff_drop != rig.models->rams().end() && (*staff_drop)->item_record == 10 && (*staff_drop)->item_device.value <= 2 &&
              (*staff_drop)->item_device.rank < 5,
          "a staff drop has no event colour and no event Mods");
    (void)engine.take_staff_results();
    engine.set_bonus_rates({});
}

void experience(Rig& rig) {
    auto& engine = rig.engine;
    auto* sys = rig.sys;
    const bool collecting = engine.port_events_enabled();
    engine.set_port_events(true);
    const auto saved = sys->players;
    // One K.O. by slot 1 (alone: 0) for `members` players: everybody's gain.
    const auto gains = [&](int members, const BonusRates& rates) {
        engine.set_bonus_rates(rates);
        for (int s = 0; s < 4; ++s) {
            auto& p = sys->players[std::size_t(s)];
            p = saved[0];
            p.joined = s < members;
            p.hp = p.max_hp;
            p.stats.level = 1;
            p.stats.exp = 0;
            p.stats.next_exp = std::numeric_limits<int>::max(); // no level up
        }
        const int killer = members > 1 ? 1 : 0;
        (void)engine.take_port_events();
        const int shown = sys->experience_up(engine, killer, 0);
        std::array<int, 4> out{};
        for (int s = 0; s < 4; ++s) out[std::size_t(s)] = sys->players[std::size_t(s)].stats.exp;
        std::array<int, 4> reported{};
        for (const auto& e : engine.take_port_events())
            if (e.kind == PortEvent::Kind::exp_earned) reported.at(std::size_t(e.slot)) += e.value;
        check(reported == out, "the meter gets each player's final award after the party split, event and difficulty");
        check(shown == out[std::size_t(killer)], "the number on the screen is the killer's gain");
        return out;
    };
    for (int members = 1; members <= 4; ++members) {
        const auto plain = gains(members, {});
        for (int s = 0; s < 4; ++s) check((plain[std::size_t(s)] > 0) == (s < members), "everybody in the stage gains");
        for (const int exp : {100, 200, 250, 1000})
            for (const int party : {0, 50, 100}) {
                const auto got = gains(members, {.exp = std::uint16_t(exp), .party = std::uint8_t(party)});
                const int rate = std::min(1000, exp * (100 + party * (members - 1)) / 100);
                for (int s = 0; s < 4; ++s)
                    check(got[std::size_t(s)] == plain[std::size_t(s)] * rate / 100,
                          std::to_string(members) + " players, EXP " + std::to_string(exp) + " %, party " + std::to_string(party) + " %");
            }
    }
    check(gains(1, {.party = 100}) == gains(1, {}) && gains(4, {.exp = 1000, .party = 100}) == gains(4, {.exp = 1000}), "alone nothing, and 1000 % at most");
    const int prior = sys->difficulty;
    sys->difficulty = 2;
    const auto normal = gains(4, {});
    sys->difficulty = 3;
    const auto raised = gains(4, {.exp = 200, .party = 10});
    const auto ceiling = gains(4, {.exp = 400, .party = 100});
    for (std::size_t i = 0; i < normal.size(); ++i) {
        check(raised[i] == normal[i] * 650 / 100, "Ultimate x event x party after the split");
        check(ceiling[i] == normal[i] * 10, "Ultimate and event EXP share the ceiling");
    }
    sys->difficulty = prior;
    sys->players = saved;
    engine.set_port_events(collecting);
}

// Every step from a checkpoint with drops, a pickup and the event in it: the
// second run of the same steps is the first.
void checkpoint(Rig& rig) {
    auto& engine = rig.engine;
    const BonusRates event{.exp = 200, .bits = 150, .drop = 300, .xdata = 200, .color = {3000, 2000, 1000}, .mods = 5000, .mods_min = 2, .party = 50,
                           .flags = kBoth | kBound};
    (void)rig.kill(kFirst, 0, 0, event);
    const auto state = engine.save_tick_state();
    const auto run = [&] {
        std::vector<std::uint64_t> out{engine.net_fingerprint()};
        for (int i = 0; i < 40; ++i) {
            const auto* item = rig.kill(kFirst, 0, i % 3, event, false);
            check(item, "a drop");
            out.push_back(item->item_device.pack());
            for (int k = 0; k < 5; ++k) rig.step();
            out.push_back(engine.net_fingerprint());
        }
        out.push_back(engine.tick_state_hash());
        return out;
    };
    const auto first = run();
    engine.set_bonus_rates({.exp = 1000, .color = {0, 0, 0, 0, 10000}, .flags = kWeapons});
    engine.apply_tick_state(state);
    check(engine.online().bonus == event && run() == first, "a rolled back event run repeats itself, find for find");
    // The last check of the rig: a refused state leaves the engine half applied.
    auto* item = rig.kill(kFirst, 1500, 0, event);
    check(item && item->item_bits_rate == 150, "Bits lie there");
    for (const int rate : {99, 1001}) {
        item->item_bits_rate = std::uint16_t(rate);
        bool refused = false;
        try {
            engine.apply_tick_state(engine.save_tick_state());
        } catch (const TickStateError&) {
            refused = true;
        }
        check(refused, "a drop's rate out of range is refused in a state");
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        std::string data = argc > 1 ? argv[1] : "";
        if (data.empty())
            if (const char* env = std::getenv("DW4_TEST_DATA")) data = env;
        if (!data.empty() && std::filesystem::exists(data)) {
            Rig rig(data);
            for (const auto& [name, part] : {std::pair{"colours", colors}, std::pair{"Mods", mods}, std::pair{"drops", drops}, std::pair{"pickups", pickups},
                                             std::pair{"EXP", experience}, std::pair{"a checkpoint", checkpoint}}) {
                const auto t0 = std::chrono::steady_clock::now();
                {
                    const Quiet quiet;
                    part(rig);
                }
                std::cout << "  " << name << ": " << std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() << " s" << std::endl;
            }
        } else {
            std::cout << "online event tests skipped (no game data: DW4_TEST_DATA)\n";
        }
        std::cout << checks << " online event checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "online_event_tests FAILED after " << checks << " checks: " << e.what() << '\n';
        return 1;
    }
}
