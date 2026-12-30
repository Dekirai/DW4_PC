// The extra weapon of a boss during an online event (boss_reward.hpp,
// GeneraterManager::boss_reward, add_boss_bonus). The table and the rules are
// written a second time here, with the order of the draws (every member of a
// group must draw alike):
//  - without game data: every row on every difficulty, what the table leaves
//    out, the weapon records;
//  - with it (argument 1, the CMake cache value DW4_TEST_DATA): the colour and
//    the Mods; then every row on every difficulty in its real stage with four
//    players: the trigger exists, the game's own drop stays as it is, the
//    count, the grade, the place, the draws, once per visit, also when the
//    generator is held while the boss falls (in stag0302 by the stage's own
//    script). On one row also fewer players, a full ground, the randomizer, a
//    checkpoint, no event.
// Argument 2: only the stages whose name begins with it.
#include "dw4/engine/boss_reward.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/engine/random.hpp"
#include "dw4/engine/tick_state.hpp"
#include "dw4/pad.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <optional>
#include <set>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::PadSample;
using ModelRam = ModelCtrlManager::ModelRam;
using Wave = GeneraterManager::Wave;
using Place = std::array<float, 3>;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

constexpr std::uint8_t kBoth = BonusRates::weapons | BonusRates::armor, kBound = BonusRates::level_bound;
constexpr const char* kDifficulty[] = {"Normal", "Hard", "Very Hard"};
constexpr std::array<int, 5> kLow{1, 31, 101, 501, 1000}, kHigh{30, 100, 500, 999, 1000};

// ---------------------------------------------------------------------------
// The table
// ---------------------------------------------------------------------------
struct Row {
    std::string_view stage, enemy;
    BossTrigger trigger;
    std::array<int, 3> grade; // Normal, Hard, Very Hard; -1: does not pay
};
constexpr auto kWave = BossTrigger::wave, kChest = BossTrigger::first_chest, kBeside = BossTrigger::beside_player;
constexpr auto kRows = std::to_array<Row>({
    {"dng101b2", "e_blosso", kWave, {1, 12, 20}},   {"dng102b3", "e_mammos", kWave, {1, 11, 20}},   {"dng204b2", "e_skulgrey", kWave, {1, 11, 21}},
    {"dng205b3", "e_anomalo", kWave, {1, 11, 23}},  {"dng307b2", "e_tonogeko", kWave, {3, 13, 24}}, {"dng308b3", "e_mecha4", kWave, {3, 13, 24}},
    {"dng309b4", "e_diabolo", kWave, {3, 13, 24}},  {"dng411b3", "e_mecha5", kWave, {5, 17, 24}},   {"dng412b4", "e_ldknight", kWave, {5, 17, 24}},
    {"dngq1b2e", "e_mammos", kWave, {6, 11, 20}},   {"dngq4b2e", "e_anomalo", kWave, {2, 12, 23}},  {"dngq4b2h", "e_anomalo", kWave, {2, 12, 23}},
    {"dngq4b2v", "e_anomalo", kWave, {2, 12, 23}},  {"dngq7b2e", "e_tonogeko", kWave, {9, 19, 24}}, {"dngq8b3e", "e_ldknight", kWave, {10, 19, 24}},
    {"dngq8b3h", "e_ldknight", kWave, {10, 19, 24}}, {"dngq8b3v", "e_ldknight", kWave, {10, 19, 24}},
    {"stag0102", "e_blosso", kWave, {0, 12, 22}},   {"stag0202", "e_skulgrey", kWave, {1, 11, 24}}, {"stag0302", "e_tonogeko", kWave, {3, 13, 24}},
    {"stagbs01", "g_box", kChest, {0, 13, 21}},     {"stagbs02", "g_box", kChest, {3, 13, 23}},     {"stagbs03", "g_box", kChest, {4, 15, -1}},
    {"stagbs03", "f_luce", kBeside, {-1, -1, 24}},  {"stagbs06", "g_box", kChest, {11, 18, 24}},
});

void table() {
    check(kBossRewards.size() == kRows.size(), "the number of rows");
    for (const auto& row : kBossRewards)
        for (const auto text : {row.stage, row.enemy})
            check(!text.empty() && std::none_of(text.begin(), text.end(), [](char c) { return c >= 'A' && c <= 'Z'; }),
                  "names as the engine keeps them, in lower case: " + std::string(text));
    for (const auto& row : kRows) {
        const auto what = std::string(row.stage) + ' ' + std::string(row.enemy);
        for (std::size_t d = 0; d < 3; ++d) {
            const auto* found = find_boss_reward(row.stage, row.enemy, int(d));
            if (row.grade[d] < 0) check(!found, what + " does not pay on " + kDifficulty[d]);
            else check(found && found->trigger == row.trigger && found->grade[d] == row.grade[d], what + " on " + kDifficulty[d]);
            // One row pays in each stage: a second would pay twice in a visit.
            check(std::count_if(kBossRewards.begin(), kBossRewards.end(),
                                [&](const BossReward& r) { return r.stage == row.stage && r.grade[d] >= 0; }) == 1,
                  what + ": the only row of its stage on " + kDifficulty[d]);
        }
        check(find_boss_reward(row.stage, row.enemy, 3) == find_boss_reward(row.stage, row.enemy, 2), what + ": Ultimate uses Very Hard");
        check(!find_boss_reward(row.stage, row.enemy, -1) && !find_boss_reward(row.stage, row.enemy, 4), what + ": no other difficulty");
    }
    // Every other pair of a stage and a family, those left out on purpose too.
    std::set<std::string_view> stages{"", "stagml11", "stag0101", "stag0404", "stagbs04", "stagbs05", "dng101b1"}, families{"", "e_impdra", "e_arachne", "e_goburi"};
    for (const auto& row : kRows) {
        stages.insert(row.stage);
        families.insert(row.enemy);
    }
    for (const auto stage : stages)
        for (const auto family : families)
            if (std::none_of(kRows.begin(), kRows.end(), [&](const Row& r) { return r.stage == stage && r.enemy == family; }))
                for (int d = 0; d < 3; ++d) check(!find_boss_reward(stage, family, d), "nothing for " + std::string(family) + " in '" + std::string(stage) + "'");
    // Ten lines of 25 grades: 250 records, each once.
    std::set<int> records;
    for (int line = 0; line < 10; ++line)
        for (int grade = 0; grade < 25; ++grade) records.insert(boss_weapon_record(line, grade));
    check(kWeaponLines == 10 && kWeaponGrades == 25 && records.size() == 250 && *records.begin() == 0 && *records.rbegin() == 249, "the weapon records");
    check(boss_weapon_record(3, 12) == 87, "a grade of a line");
}

// ---------------------------------------------------------------------------
// The rules, a second time
// ---------------------------------------------------------------------------
struct Find {
    ItemDevice device;
    SystemRandom random;
    int draws{};
    int draw(int below) {
        ++draws;
        return int(random() % std::uint32_t(below));
    }
};

// 1. the value in the highest colour in reach that is not above the event's;
// 2. the Mods' chance; 3. their number. The better of the two always stays.
void bonus(Find& f, const BonusRates& rates, int level) {
    auto& d = f.device;
    if (!rates.boss) return;
    const int reach = (rates.flags & kBound) ? level + 1 : 1000;
    auto color = std::size_t(rates.boss) - 1;
    while (color > 0 && reach < kLow[color]) --color;
    d.value = std::max(d.value, kLow[color] + f.draw(std::min(kHigh[color], reach) - kLow[color] + 1));
    if (!rates.mods || f.draw(10000) >= rates.mods) return;
    constexpr std::array<int, 6> share{0, 2800, 1800, 900, 400, 100};
    int all = 0;
    for (int n = rates.mods_min; n <= 5; ++n) all += share[std::size_t(n)];
    const int roll = f.draw(all);
    int end = 0;
    for (int n = rates.mods_min; n <= 5; ++n)
        if (const int begin = end; roll >= begin && roll < (end += share[std::size_t(n)])) d.rank = std::max(d.rank, n);
}

// One weapon of a boss: its line, the game's own roll (three draws), the event's.
void weapon(Find& f, int grade, const BonusRates& rates, int level) {
    const int line = f.draw(10);
    std::swap(f.random, fight::generator());
    f.device = roll_item_device(3, line * 25 + grade, level);
    std::swap(f.random, fight::generator());
    f.draws += 3;
    bonus(f, rates, level);
}

// The draws from one state of the system generator to a later one.
int draws_between(SystemRandom from, const SystemRandom& to) {
    int n = 0;
    for (; !(from == to); ++n) {
        if (n == 10000) throw std::runtime_error("no such later state");
        (void)from();
    }
    return n;
}

// The engine's log off (a line for each spawn and each drop).
struct Quiet {
    std::streambuf* before = std::cerr.rdbuf(nullptr);
    ~Quiet() {
        std::cerr.rdbuf(before);
        std::cerr.clear();
    }
};

// ---------------------------------------------------------------------------
// A stage with four players
// ---------------------------------------------------------------------------
// An item on the ground.
struct Lying {
    std::string model;
    int index{}, table{}, record{};
    std::uint32_t device{};
    Place at{};
    bool operator==(const Lying&) const = default;
};
// One step of the generators after some of a wave fell.
struct Fall {
    SystemRandom before, after;
    std::vector<Lying> items;      // everything on the ground
    std::vector<std::string> told; // the engine's lines about boss weapons
};

struct Rig {
    Engine engine;
    GameSystem* sys;
    ModelCtrlManager* models;
    GeneraterManager* generators;
    std::array<PadSample, 4> pads{};
    std::vector<std::uint8_t> start; // the state each fight begins from

    Rig(const std::filesystem::path& data, const std::string& stage, int difficulty) : engine(data) {
        engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_online_boss_tests_cards");
        sys = engine.get<GameSystem>();
        models = engine.get<ModelCtrlManager>();
        generators = engine.get<GeneraterManager>();
        sys->direct_start = true;
        sys->difficulty = difficulty; // before the load: a stage picks its generators by it
        for (std::size_t s = 0; s < 4; ++s) sys->players[s].joined = pads[s].connected = true;
        OnlineRules rules;
        rules.enabled = true;
        rules.present = 0b1111;
        engine.set_online(rules);
        engine.cheats().fast_loading = true;
        engine.set_split_identity(0);
        // The bosses of these two fields are there only while their quest runs
        // (boot.lua loads another family without it).
        if (stage == "stag0202") engine.flags()[63] = 1;
        if (stage == "stag0302") engine.flags()[64] = 1;
        engine.request_stage(stage);
        for (int i = 0; i < 6000 && !up(); ++i) {
            // (A scene that waits for a button does not hold the test up.)
            for (auto& pad : pads) pad.buttons = i > 1500 && i % 40 < 3 ? dw4::pad_button::a : 0;
            step();
        }
        for (auto& pad : pads) pad.buttons = 0;
        check(up() && engine.stage_name() == stage, "four players in the stage (now: " + engine.stage_name() + ", " + engine.state_unsafe_reason() + ")");
        check(sys->difficulty == difficulty, "the stage's difficulty");
        rest();
        start = engine.save_tick_state();
    }
    ~Rig() { engine.set_online({}); }

    bool up() {
        if (!engine.load_end_frame() || !engine.state_safe()) return false;
        for (int s = 0; s < 4; ++s) {
            const auto* model = models->player(s);
            const auto& p = sys->players[std::size_t(s)];
            if (!model || !model->node || !p.joined || p.hp <= 0 || !p.stats.ready) return false;
        }
        return true;
    }
    void step() {
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
    }
    void generator(std::string_view command, const std::string& name = {}) {
        Packet packet;
        if (!name.empty()) packet.strings.push_back(name);
        engine.messenger().send(engine, "GENERATER", std::nullopt, -1, command, packet);
    }
    // Every generator at rest, no enemy, no chest.
    void rest() {
        generator("RESET");
        for (const auto& m : models->rams())
            if (m->category == "ENEMY" || m->info_name.starts_with("e_") || m->info_name.starts_with("f_") || m->info_name == "g_box") m->generated = false;
    }
    // Back to the start with these rates.
    void begin(const BonusRates& rates, int level) {
        engine.request_stage({}); // (the script of a cleared wave may have asked for one)
        // A previous trial can have supplied a different world. Restore
        // the authority of the original room before applying its checkpoint.
        engine.cheats().randomizer = {};
        engine.apply_tick_state(start);
        sys->players[0].stats.level = level;
        engine.set_bonus_rates(rates);
        check(engine.online().bonus == rates, "rates a relay can send");
    }

    static Place place(const ModelRam& m) { return {m.node->matrix(3, 0), m.node->matrix(3, 1), m.node->matrix(3, 2)}; }
    ModelRam& member(const Wave& wave, std::size_t i) {
        auto* m = models->find(wave.models.at(i), wave.members.at(i));
        check(m && m->generated && m->node, "a standing " + wave.enemy);
        return *m;
    }
    void put(int slot, const Place& at) {
        for (int k = 0; k < 3; ++k) models->player(slot)->node->matrix(3, k) = at[std::size_t(k)];
    }

    // The generators whose wave is of a family.
    std::vector<std::string> generators_of(std::string_view family) {
        std::set<std::string> names, out;
        for (const auto& s : generators->status()) names.insert(s.name);
        for (const auto& name : names) {
            rest();
            generator("RESTART", name);
            generators->update(engine);
            for (const auto& wave : generators->waves())
                if (wave.name == name && wave.enemy == family) out.insert(name);
        }
        rest();
        return {out.begin(), out.end()};
    }
    // A generator's whole wave stands: at once, or when player 1 comes near,
    // or after its time.
    Wave stand(const std::string& name) {
        engine.request_stage({});
        rest();
        generator("RESTART", name);
        for (int i = 0; i < 3000; ++i) {
            for (const auto& waiting : generators->radar_waiting())
                if (waiting.name == name) put(0, {waiting.base.x, waiting.base.y, waiting.base.z});
            if (i < 3) generators->update(engine);
            else step();
            const auto all = generators->status();
            if (std::none_of(all.begin(), all.end(), [&](const auto& s) { return s.name == name && s.filled; })) continue;
            for (const auto& wave : generators->waves())
                if (wave.name == name && !wave.members.empty()) return wave;
        }
        throw std::runtime_error("the wave of " + name + " never stands complete");
    }
    std::vector<Lying> lying() const {
        std::vector<Lying> out;
        for (const auto& m : models->rams())
            if (m->category == "ITEM" && m->generated && m->item_table >= 0 && m->node)
                out.push_back({m->info_name, m->index, m->item_table, m->item_record, m->item_device.pack(), place(*m)});
        return out;
    }
    // A mark in the engine's log, and its lines about boss weapons since then.
    std::string mark() {
        static int marks = 0;
        const auto line = "mark " + std::to_string(++marks);
        engine.log(line);
        return line;
    }
    std::vector<std::string> told_since(const std::string& from) const {
        const auto& log = engine.log_lines();
        auto line = std::find(log.begin(), log.end(), from);
        check(line != log.end(), "the log of a step");
        std::vector<std::string> out;
        for (; line != log.end(); ++line)
            if (line->starts_with("boss weapon")) out.push_back(*line);
        return out;
    }
    // `count` members of a wave fall in one step, the draws from a fixed seed;
    // not `beaten`: something takes them away with HP left.
    Fall fall(const Wave& wave, std::size_t from, std::size_t count = 1, std::uint32_t seed = 5150, bool beaten = true) {
        for (auto i = from; i < from + count; ++i) {
            auto& m = member(wave, i);
            if (beaten) m.hp = 0;
            check(beaten || m.hp > 0, "HP left");
            m.generated = false;
        }
        const auto before = mark();
        fight::generator().seed(seed + std::uint32_t(from));
        Fall out;
        out.before = fight::generator();
        generators->update(engine);
        out.after = fight::generator();
        out.items = lying();
        out.told = told_since(before);
        return out;
    }
    // A wave stands and falls again on the same visit: nothing more.
    void nothing_more(const std::vector<std::string>& names, const std::string& what) {
        for (const auto& name : names) {
            const auto wave = stand(name);
            for (std::size_t i = 0; i < wave.members.size(); ++i) check(fall(wave, i).told.empty(), what + " (" + name + ")");
        }
    }
};

// The weapons of one payment: `got` is the same step as `plain`, with the
// boss option. Everything else lies there and was drawn as without it.
void paid(const Rig& rig, const Fall& plain, const Fall& got, const Row& row, int difficulty, const Place& at, const std::string& what) {
    const auto& rates = rig.engine.online().bonus;
    const int level = rig.sys->players[0].stats.level, grade = row.grade[std::size_t(difficulty)];
    const auto players = std::count_if(rig.sys->players.begin(), rig.sys->players.end(), [](const auto& p) { return p.joined; });
    auto weapons = got.items;
    for (const auto& item : plain.items) {
        const auto same = std::find(weapons.begin(), weapons.end(), item);
        check(same != weapons.end(), what + ": the game's own drop stays as it is");
        weapons.erase(same);
    }
    check(plain.told.empty() && std::ptrdiff_t(weapons.size()) == players && got.told.size() == weapons.size(),
          what + ": one weapon for each player, not " + std::to_string(weapons.size()));
    for (std::size_t i = 0; i < weapons.size(); ++i) {
        const auto& w = weapons[i];
        const auto device = ItemDevice::unpack(w.device);
        check(w.model == "g_000weapon" && w.table == 3 && w.record >= 0 && w.record < 250 && w.record % 25 == grade && device.record == w.record && !device.flag,
              what + ": the grade, record " + std::to_string(w.record));
        check(w.at == at, what + ": the place");
        check(got.told[i] == "boss weapon #" + std::to_string(w.record) + " +" + std::to_string(device.value) + " Mods " + std::to_string(device.rank) + " (" +
                                 std::string(row.enemy) + ")",
              what + ": the log line, " + got.told[i]);
    }
    // Some draws of the game's own drop first; behind the payment the script
    // of a cleared wave may draw.
    check(plain.before == got.before, "the same seed");
    const int without = draws_between(plain.before, plain.after), with = draws_between(got.before, got.after);
    bool same = false;
    auto from = got.before;
    for (int own = 0; own <= without && !same; ++own, (void)from()) {
        Find f{.random = from};
        same = true;
        for (const auto& w : weapons) {
            weapon(f, grade, rates, level);
            same = same && f.device.pack() == w.device;
        }
        same = same && f.draws == with - without;
    }
    check(same, what + ": the draws and their order (" + std::to_string(with) + ", without the event " + std::to_string(without) + ")");
}

// ---------------------------------------------------------------------------
// Colour and Mods
// ---------------------------------------------------------------------------
void colors(Rig& rig) {
    int& level = rig.sys->players[0].stats.level;
    auto& random = fight::generator();
    int draws = 0; // of the last find
    const auto find = [&](ItemDevice device, const BonusRates& rates) {
        Find expected{device, random};
        bonus(expected, rates, level);
        add_boss_bonus(rig.engine, device, rates);
        check(device.pack() == expected.device.pack() && random == expected.random, "the rules, draw for draw");
        draws = expected.draws;
        return device;
    };
    random.seed(5150);
    // The event's highest colour, the level, the values it gives. A colour
    // out of reach steps down; blue is always in reach.
    struct Edge {
        int boss, level, low, high;
        bool bound = true;
    };
    for (const auto& e : std::to_array<Edge>({
             {1, 1, 1, 2},       {2, 1, 1, 2},         {5, 1, 1, 2},          {5, 28, 1, 29},          {5, 29, 1, 30},        {5, 30, 31, 31},
             {1, 30, 1, 30},     {1, 999, 1, 30},      {3, 90, 31, 91},       {3, 99, 31, 100},        {2, 100, 31, 100},     {5, 100, 101, 101},
             {5, 499, 101, 500}, {5, 500, 501, 501},   {3, 500, 101, 500},    {5, 998, 501, 999},      {4, 999, 501, 999},    {5, 999, 1000, 1000},
             {1, 1, 1, 30, false}, {2, 1, 31, 100, false}, {3, 1, 101, 500, false}, {4, 1, 501, 999, false}, {5, 1, 1000, 1000, false},
         })) {
        level = e.level;
        const BonusRates rates{.boss = std::uint8_t(e.boss), .flags = e.bound ? kBound : std::uint8_t(0)};
        check(rates.valid(), "rates a relay can send");
        int low = 9999, high = 0;
        for (int i = 0; i < 8000; ++i) {
            const auto got = find({0, 12}, rates);
            low = std::min(low, got.value);
            high = std::max(high, got.value);
            check(draws == 1 && got.rank == 0 && got.record == 12 && got.type == 0 && !got.flag, "one draw, and only the value changes");
        }
        check(low == e.low && high == e.high, "colour " + std::to_string(e.boss) + " at level " + std::to_string(e.level) + (e.bound ? "" : ", free") + ": +" +
                                                  std::to_string(low) + " to +" + std::to_string(high));
    }
    // Off: nothing at all, whatever else runs.
    level = 999;
    const auto off = find({0, 12, false, 1, 7}, {.color = {0, 0, 0, 0, 10000}, .mods = 10000, .mods_min = 5, .flags = kBoth});
    check(off.value == 7 && off.rank == 1 && draws == 0, "no boss option: no draw");
    // The chances of the finds do not count here, the Mods do.
    const auto blue = find({0, 12}, {.color = {0, 0, 0, 0, 10000}, .boss = 1, .flags = kBoth});
    check(blue.value >= 1 && blue.value <= 30 && draws == 1, "not the colours of the finds");
    const auto mods = find({0, 12}, {.mods = 10000, .mods_min = 5, .boss = 1});
    check(mods.rank == 5 && draws == 3, "Mods as with every find");
    // The better one stays; the record without an item stays as it is.
    const auto better = find({0, 12, false, 4, 1000}, {.mods = 10000, .mods_min = 1, .boss = 3});
    check(better.value == 1000 && better.rank >= 4, "a better roll of the game stays");
    ItemDevice none{0, 276};
    const auto before = random;
    add_boss_bonus(rig.engine, none, {.mods = 10000, .mods_min = 1, .boss = 5});
    check(none.pack() == ItemDevice{0, 276}.pack() && random == before, "no item: nothing, no draw");
    // Any rates, any roll, any level.
    SystemRandom dice;
    dice.seed(77);
    for (int i = 0; i < 20000; ++i) {
        const auto any = [&](int below) { return int(dice() % std::uint32_t(below)); };
        BonusRates rates{.boss = std::uint8_t(1 + any(5)), .flags = any(3) ? kBound : std::uint8_t(0)};
        if (any(2)) {
            rates.mods = std::uint16_t(1 + any(10000));
            rates.mods_min = std::uint8_t(1 + any(5));
        }
        check(rates.valid(), "rates a relay can send");
        level = any(4) ? 1 + any(999) : std::array{29, 30, 99, 100, 499, 500, 998, 999}[std::size_t(any(8))];
        const auto natural = roll_item_device(3, any(250), level);
        const auto got = find(natural, rates);
        check(got.value >= std::max(1, natural.value) && got.rank >= natural.rank && GameSystem::cheat_device_valid(rig.engine, got),
              "always a colour, never lower than the roll, never beyond what the game holds");
    }
    // The level sync: a lowered player 1 gets the colours of the level he plays at, not of his own.
    level = 999;
    rig.sys->players[0].stats.level_cap = 33;
    int low = 9999, high = 0;
    for (int i = 0; i < 2000; ++i) {
        ItemDevice device{0, 12};
        add_boss_bonus(rig.engine, device, {.boss = 5, .flags = kBound});
        low = std::min(low, device.value);
        high = std::max(high, device.value);
    }
    rig.sys->players[0].stats.level_cap = 0;
    check(low == 31 && high == 34, "level 999 playing at 33: +" + std::to_string(low) + " to +" + std::to_string(high) + " instead of +31 to +34");
}

// ---------------------------------------------------------------------------
// Every row in its stage
// ---------------------------------------------------------------------------
struct Seen {
    int loads{}, key_items{}, resumed{};
};
// A preset's colours; on Hard with Mods, which the game's own finds get too.
constexpr std::array<BonusRates, 3> kEvent{{{.boss = 2, .flags = kBound}, {.mods = 5000, .mods_min = 2, .boss = 3, .flags = kBound}, {.boss = 3, .flags = kBound}}};
constexpr std::array<int, 3> kLevel{1, 40, 600};
BonusRates without_boss(BonusRates rates) {
    rates.boss = rates.flags = 0;
    return rates;
}

void row_in_its_stage(Rig& rig, const Row& row, int difficulty, Seen& seen) {
    const auto what = std::string(row.stage) + ' ' + std::string(row.enemy) + " on " + kDifficulty[difficulty];
    const auto& event = kEvent[std::size_t(difficulty)];
    const auto quiet = without_boss(event);
    const int level = kLevel[std::size_t(difficulty)];
    const bool chests = row.trigger == kChest;
    check(std::count_if(rig.models->rams().begin(), rig.models->rams().end(), [](const auto& m) { return m->info_name == "g_000weapon"; }) == 8,
          what + ": eight weapons can lie there");
    const auto names = rig.generators_of(row.enemy);
    check(!names.empty(), what + ": the trigger exists");
    if (row.stage == "stag0202" || row.stage == "stag0302" || row.stage == "dngq8b3h" || row.stage == "dngq8b3v")
        check(names.size() > 1, what + ": several generators");

    for (const auto& name : names) { // each as the first that falls
        rig.begin(quiet, level);
        auto wave = rig.stand(name);
        const auto members = wave.members.size();
        check(members == (chests ? 4u : row.enemy == "e_mecha4" ? 3u : members), what + ": " + std::to_string(members) + " in the wave of " + name);
        const auto pays = chests ? std::size_t(0) : members - 1;
        // Without the option.
        std::vector<Fall> plain;
        for (std::size_t i = 0; i < members; ++i) {
            plain.push_back(rig.fall(wave, i));
            check(plain.back().told.empty(), what + ": nothing without the option");
        }
        for (const auto& item : plain.back().items) seen.key_items += item.table == 2;
        // An event that starts after the defeat has the next visit.
        rig.engine.set_bonus_rates(event);
        rig.nothing_more(names, what + ": the event began after the defeat");

        // With it.
        rig.begin(event, level);
        wave = rig.stand(name);
        auto at = Rig::place(rig.member(wave, pays));
        if (row.trigger == kBeside) {
            // The nearest one is down, so it is the second nearest's.
            rig.put(1, at);
            rig.sys->players[1].hp = 0;
            rig.put(2, {at[0] + 3.0f, at[1], at[2]});
            rig.put(0, {at[0] - 40.0f, at[1], at[2]});
            rig.put(3, {at[0], at[1], at[2] + 40.0f});
            auto& boss = rig.member(wave, pays);
            boss.generated = false; // (as it is when the engine asks)
            const auto spot = rig.engine.place_next_to(-1, 2, true);
            boss.generated = true;
            check(spot.has_value(), what + ": a place beside the player");
            at = {(*spot)(3, 0), (*spot)(3, 1), (*spot)(3, 2)};
        }
        for (std::size_t i = 0; i < members; ++i) {
            const auto got = rig.fall(wave, i);
            if (i == pays) {
                paid(rig, plain[i], got, row, difficulty, at, what);
                continue;
            }
            check(got.told.empty() && got.after == plain[i].after && got.items.size() == plain[i].items.size() + (i > pays ? 4 : 0),
                  what + ": member " + std::to_string(i + 1) + " drops what it always does");
        }
        // Once per visit, for a member that takes a checkpoint too.
        rig.engine.request_stage({});
        if (rig.engine.state_safe()) {
            const auto state = rig.engine.save_tick_state();
            rig.engine.apply_tick_state(rig.start);
            rig.engine.apply_tick_state(state);
            ++seen.resumed;
        }
        rig.nothing_more(names, what + ": the visit has paid");

        if (members > 1) {
            // All in one step.
            rig.begin(event, level);
            wave = rig.stand(name);
            at = Rig::place(rig.member(wave, pays));
            const auto together = rig.fall(wave, 0, members);
            const auto there = std::count_if(together.items.begin(), together.items.end(), [&](const Lying& item) {
                return item.table == 3 && item.at == at && item.record % 25 == row.grade[std::size_t(difficulty)];
            });
            check(together.told.size() == 4 && there >= 4, what + ": all in one step pay once");
        }
        if (chests) {
            // The event starts between two chests.
            rig.begin(quiet, level);
            wave = rig.stand(name);
            check(rig.fall(wave, 0).told.empty(), what + ": no event yet");
            rig.engine.set_bonus_rates(event);
            for (std::size_t i = 1; i < members; ++i) check(rig.fall(wave, i).told.empty(), what + ": only the first chest pays");
            // The first chest, then a checkpoint, then the second.
            rig.begin(event, level);
            wave = rig.stand(name);
            check(rig.fall(wave, 0).told.size() == 4, what + ": the first chest pays");
            const auto state = rig.engine.save_tick_state();
            rig.engine.apply_tick_state(rig.start);
            rig.engine.apply_tick_state(state);
            check(rig.fall(wave, 1).told.empty(), what + ": the second chest after a checkpoint");
        }
        if (row.trigger == kBeside) {
            rig.begin(event, level);
            wave = rig.stand(name);
            at = Rig::place(rig.member(wave, pays));
            for (auto& p : rig.sys->players) p.hp = 0;
            paid(rig, plain[pays], rig.fall(wave, pays), row, difficulty, at, what + ", everybody down");
        }
        if (!chests) {
            // A script holds the generator before the last one falls: the
            // game's own drop is not its "last" one then, the event pays.
            const auto held = [&](const BonusRates& rates, bool beaten) {
                rig.begin(rates, level);
                wave = rig.stand(name);
                if (row.trigger == kBeside)
                    for (auto& p : rig.sys->players) p.hp = 0; // (so it lies where the boss fell)
                for (std::size_t i = 0; i < pays; ++i) check(rig.fall(wave, i).told.empty(), what + ": not before the last one");
                at = Rig::place(rig.member(wave, pays));
                rig.generator("STOP", name);
                return rig.fall(wave, pays, 1, 5150, beaten);
            };
            const auto without = held(quiet, true);
            paid(rig, without, held(event, true), row, difficulty, at, what + ", held");
            rig.nothing_more(names, what + ": held, the visit has paid");
            // Started again, the wave ends without a second payment.
            check(held(event, true).told.size() == 4, what + ": held, once more");
            const auto mark = rig.mark();
            rig.generator("START", name);
            rig.generators->update(rig.engine);
            const auto all = rig.generators->status();
            check(std::any_of(all.begin(), all.end(), [&](const auto& s) { return s.name == name && s.done; }) && rig.told_since(mark).empty(),
                  what + ": the held wave ends later, nothing more");
            rig.nothing_more(names, what + ": held and started again, the visit has paid");
            check(held(event, false).told.empty(), what + ": taken away with HP left");
        }
    }
}

// stag0302: the time of the quest's orb runs out while the boss falls. The
// stage's own script holds the generators and lets everybody play a defeat; a
// boss with HP left was not beaten.
void orb(Rig& rig, const Row& row, int difficulty) {
    const auto name = rig.generators_of(row.enemy).at(0);
    for (const bool beaten : {true, false}) {
        rig.begin(kEvent[std::size_t(difficulty)], kLevel[std::size_t(difficulty)]);
        // (The script does nothing during a scene, so the arrival's ends first.)
        for (int i = 0; i < 3000 && rig.engine.demo().running_for(-1) != 0; ++i) {
            for (auto& pad : rig.pads) pad.buttons = i % 40 < 3 ? dw4::pad_button::a : 0;
            rig.step();
        }
        for (auto& pad : rig.pads) pad.buttons = 0;
        check(rig.engine.demo().running_for(-1) == 0, "no scene runs");
        const auto wave = rig.stand(name);
        check(wave.members.size() == 1, "one boss at the orb");
        auto& boss = rig.member(wave, 0);
        check(boss.hp > 0, "the boss stands");
        if (beaten) boss.hp = 0;
        const auto mark = rig.mark();
        check(rig.engine.run_script("tim_g_orbz03.lua"), "the orb's script");
        for (int i = 0; i < 1800 && boss.generated; ++i) rig.step();
        check(!boss.generated && (boss.hp <= 0) == beaten, "the boss is gone after the orb's script");
        rig.step();
        const auto all = rig.generators->status();
        check(std::any_of(all.begin(), all.end(), [&](const auto& s) { return s.name == name && s.stopped && s.filled && s.alive == 0; }), "the script holds the generator");
        const auto told = rig.told_since(mark).size();
        check(told == (beaten ? 4u : 0u), std::string("the orb's time runs out, the boss ") + (beaten ? "falls: " : "has HP left: ") + std::to_string(told) + " weapons");
    }
}

// What does not depend on the row, with three in a wave (dng308b3, Hard).
void details(Rig& rig, const Row& row, int difficulty) {
    const auto& event = kEvent[std::size_t(difficulty)];
    const int level = kLevel[std::size_t(difficulty)];
    const auto name = rig.generators_of(row.enemy).at(0);
    // The last of the wave falls after `prepare`, with the option or without.
    Place at{};
    const auto last = [&](bool with, const std::function<void()>& prepare = {}, std::uint32_t seed = 5150) {
        rig.begin(with ? event : without_boss(event), level);
        const auto wave = rig.stand(name);
        for (std::size_t i = 0; i + 1 < wave.members.size(); ++i) check(rig.fall(wave, i).told.empty(), "not before the last one");
        for (const auto& m : rig.models->rams())
            if (m->category == "ITEM") m->generated = false;
        if (prepare) prepare();
        at = Rig::place(rig.member(wave, wave.members.size() - 1));
        return rig.fall(wave, wave.members.size() - 1, 1, seed);
    };
    // As many as there are players, whichever slots they have.
    for (const unsigned members : {0b0001u, 0b0011u, 0b0111u, 0b1011u, 0b1010u, 0b1111u}) {
        const auto group = [&] {
            for (std::size_t s = 0; s < 4; ++s) rig.sys->players[s].joined = (members >> s & 1u) != 0;
        };
        const auto plain = last(false, group), got = last(true, group);
        check(int(got.told.size()) == std::popcount(members), std::to_string(std::popcount(members)) + " players");
        paid(rig, plain, got, row, difficulty, at, "slots " + std::to_string(members));
    }
    // Frozen by the engine instead of held by a script.
    const auto frozen = [&] { rig.generator("ONFREEZE", name); };
    const auto frozen_plain = last(false, frozen);
    paid(rig, frozen_plain, last(true, frozen), row, difficulty, at, "a frozen generator");
    // The randomizer swaps the game's own drops, never the boss's.
    const auto swapped = [&] { rig.engine.cheats().randomizer = {77, randomizer::kRulesPlaces, randomizer::option::loot_places}; };
    const auto swapped_plain = last(false, swapped);
    paid(rig, swapped_plain, last(true, swapped), row, difficulty, at, "with the randomizer");
    // Every line comes up.
    std::set<int> lines;
    for (std::uint32_t seed = 1; seed <= 60; ++seed) {
        const auto plain = last(false, {}, seed);
        const auto got = last(true, {}, seed);
        paid(rig, plain, got, row, difficulty, at, "seed " + std::to_string(seed));
        for (const auto& item : got.items)
            if (std::find(plain.items.begin(), plain.items.end(), item) == plain.items.end()) lines.insert(item.record / 25);
    }
    check(lines.size() == 10, "all ten lines, not " + std::to_string(lines.size()));
    // A full ground: as many as fit, one line about it, no further draw.
    for (int room = 0; room <= 4; ++room) {
        const auto got = last(true, [&] {
            int n = 0;
            for (const auto& m : rig.models->rams())
                if (m->info_name == "g_000weapon" && n++ >= room) {
                    m->generated = true;
                    m->item_table = -1;
                }
        });
        const auto own = std::count_if(got.items.begin(), got.items.end(), [](const Lying& item) { return item.table == 3; });
        const auto boss = std::count_if(got.told.begin(), got.told.end(), [](const std::string& line) { return line.starts_with("boss weapon #"); });
        check(boss <= own && own <= room, "no weapon beyond the free ones");
        if (boss == 4) check(got.told.size() == 4, "all of them fit");
        else check(own == room && std::ptrdiff_t(got.told.size()) == boss + 1 && got.told.back() == "boss weapon: no free item", "room for " + std::to_string(room));
        if (room == 0) {
            const int with = draws_between(got.before, got.after);
            const auto plain = last(false, [&] {
                for (const auto& m : rig.models->rams())
                    if (m->info_name == "g_000weapon") {
                        m->generated = true;
                        m->item_table = -1;
                    }
            });
            check(with == draws_between(plain.before, plain.after), "nothing free: no draw");
        }
    }
    // Offline there is no event (the last check of the rig).
    const auto offline = last(true, [&] {
        rig.engine.set_online({});
        rig.engine.set_bonus_rates(event);
    });
    check(offline.told.empty(), "nothing offline");
}

// Some quests have a stage of their own for each difficulty.
bool played(std::string_view stage, int difficulty) {
    if (!stage.starts_with("dngq4") && !stage.starts_with("dngq8")) return true;
    return stage.back() == std::string_view("ehv")[std::size_t(difficulty)];
}

void stages(const std::filesystem::path& data, std::string_view only) {
    Seen seen;
    for (const auto& row : kRows)
        for (int difficulty = 0; difficulty < 3; ++difficulty) {
            if (row.grade[std::size_t(difficulty)] < 0 || !played(row.stage, difficulty) || !row.stage.starts_with(only)) continue;
            const auto t0 = std::chrono::steady_clock::now();
            {
                const Quiet quiet;
                Rig rig(data, std::string(row.stage), difficulty);
                if (seen.loads++ == 0) {
                    colors(rig);
                    rig.begin({}, 1);
                }
                if (row.enemy == "f_luce") check(rig.generators_of("g_box").empty(), "Lucemon's chests are missing on Very Hard");
                if (row.stage == "stag0302") orb(rig, row, difficulty);
                row_in_its_stage(rig, row, difficulty, seen);
                if (row.stage == "dng308b3" && difficulty == 1) details(rig, row, difficulty);
            }
            std::cout << "  " << row.stage << ' ' << row.enemy << ", " << kDifficulty[difficulty] << ": "
                      << std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() << " s" << std::endl;
        }
    check(seen.loads > 0, "a stage of that name");
    std::cout << "  " << seen.loads << " stages loaded, " << seen.key_items << " key items kept, " << seen.resumed << " checkpoints after a payment\n";
    if (only.empty()) check(seen.key_items > 0 && seen.resumed > 0, "bosses with a key item, and checkpoints after a payment");
}
} // namespace

int main(int argc, char** argv) {
    try {
        table();
        std::string data = argc > 1 ? argv[1] : "";
        if (data.empty())
            if (const char* env = std::getenv("DW4_TEST_DATA")) data = env;
        if (!data.empty() && std::filesystem::exists(data)) stages(data, argc > 2 ? argv[2] : "");
        else std::cout << "online boss tests in the stages skipped (no game data: DW4_TEST_DATA)\n";
        std::cout << checks << " online boss checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "online_boss_tests FAILED after " << checks << " checks: " << e.what() << '\n';
        return 1;
    }
}
