// Loot boxes (FUSION_LOOTBOX design 4, 5 and 7.1): with the game data
// (argument 1 or DW4_TEST_DATA), offline, the engine headless, stagml12.
//  - rules: the rows against the game's tables; a golden list; one million
//    rolls against the shown table; the average sale value at every level
//    1-999 (design 4.4); every content valid by the server's device rules;
//    the purchase (refusals, the reload, the system generator untouched);
//  - menu: the box windows by pad (SUBWND GENERATE CNOS): the menu's third
//    line, the first page, the odds pages, no / B / yes, the result, Buy
//    another one., the folder full, bits short, back to the menu;
//  - save (on request, argument 3 the file): the save of the game's menu
//    run (tools/menu/loot_box.sh);
//  - card (on request, arguments 3 and 4: a save file in, one out): an online
//    scenario's card (tools/online_test FL1): box 1's character with 40,000
//    bits and the unequipped devices from line 30 on taken out (room for the
//    boxes), written with the port's save writer; prints the next boxes.
// Argument 2 names one section (rules, menu, save, card); "dump" prints the
// tables' rows.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/loot_box.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/random.hpp"
#include "dw4/save_data.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::PadSample;
namespace b = dw4::pad_button;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void set_env(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str()); // (an empty value removes it)
#else
    if (value.empty()) unsetenv(name);
    else setenv(name, value.c_str(), 1);
#endif
}

std::filesystem::path scratch() {
    auto dir = std::filesystem::temp_directory_path() / "dw4_loot_box_tests";
    std::filesystem::create_directories(dir / "cards" / "Card A");
    std::filesystem::create_directories(dir / "cards" / "Card B");
    return dir;
}

// Every engine log line since the last take (the engine keeps the last 400).
struct LogTap {
    const std::string* seen{};
    std::vector<std::string> lines;
    void take(const Engine& engine) {
        const auto& log = engine.log_lines();
        auto it = log.begin();
        if (seen)
            for (auto at = log.begin(); at != log.end(); ++at)
                if (&*at == seen) {
                    it = std::next(at);
                    break;
                }
        for (; it != log.end(); ++it) lines.push_back(*it);
        if (!log.empty()) seen = &log.back();
    }
    bool has(const std::string& part) const {
        for (const auto& line : lines)
            if (line.find(part) != std::string::npos) return true;
        return false;
    }
};

struct Rig {
    std::unique_ptr<Engine> engine;
    LogTap tap;
    GameSystem& sys() { return *engine->get<GameSystem>(); }
    GameSystem::PlayerSlot& p(int slot = 0) { return sys().players[std::size_t(slot)]; }
    DatabaseManager& db() { return *engine->get<DatabaseManager>(); }
    void step(std::uint32_t buttons = 0) {
        std::array<PadSample, 4> pads{};
        pads[0].connected = true;
        pads[0].buttons = buttons;
        engine->step(pads);
        if (!engine->held()) engine->traverse_scene();
        tap.take(*engine);
    }
    // A press of 3 frames, then `wait` idle frames.
    void press(std::uint32_t button, int wait = 40) {
        for (int i = 0; i < 3; ++i) step(button);
        for (int i = 0; i < wait; ++i) step();
    }
    void presses(std::uint32_t button, int n, int wait = 20) {
        for (int i = 0; i < n; ++i) press(button, wait);
    }
    bool window() { return engine->get<SubWindowManager>()->window_open(); }
    void close_all() {
        for (int i = 0; i < 12 && window(); ++i) press(b::b, 60);
        check(!window(), "the windows close");
    }
};

void start(Rig& rig, const std::filesystem::path& data, const std::string& stage) {
    rig.engine = std::make_unique<Engine>(data);
    auto& engine = *rig.engine;
    engine.set_card_root(scratch() / "cards");
    CardSetting none;
    none.mode = CardSetting::Mode::none;
    engine.set_card_setting(0, none);
    engine.set_card_setting(1, none);
    engine.cheats() = Cheats{};
    engine.cheats().fast_loading = true;
    engine.cheats().god = true;
    engine.set_port_events(false);
    auto& sys = rig.sys();
    sys.direct_start = true;
    sys.players[0].digimon = "p_agumon";
    sys.players[0].joined = true;
    for (std::size_t slot = 1; slot < sys.players.size(); ++slot) sys.players[slot].joined = false;
    sys.ninzu = 1;
    engine.request_stage(stage);
    auto* models = engine.get<ModelCtrlManager>();
    int frames = 0;
    for (; frames < 6000; ++frames) {
        rig.step();
        const auto* self = models->player(0);
        if (!engine.loading() && engine.stage_active() && self && self->generated) break;
    }
    check(frames < 6000, stage + ": the player is up");
    for (int i = 0; i < 240; ++i) rig.step(); // (the stage's start demo)
}


int cell(Rig& rig, const char* table, int record, const char* column) { return rig.db().number(table, record, column).value_or(0); }

const LootCategory kCats[5] = {LootCategory::weapon, LootCategory::chip, LootCategory::board, LootCategory::xdata, LootCategory::core};
const char* cat_name(LootCategory c) {
    static const char* names[5] = {"weapon", "chip", "board", "xdata", "core"};
    return names[std::size_t(c)];
}
const char* table_of(LootCategory c) {
    switch (c) {
    case LootCategory::weapon: return "weapon";
    case LootCategory::core: return "armor1";
    case LootCategory::board: return "armor2";
    default: return "abChip";
    }
}
// A name without its trailing letter glyph (two bytes) and spaces.
std::string stem(std::string name) {
    if (name.size() > 2 && static_cast<unsigned char>(name[name.size() - 2]) >= 0x80) name.resize(name.size() - 2);
    while (!name.empty() && name.back() == ' ') name.pop_back();
    return name;
}

// ---------------------------------------------------------------------------
// The fixed rows against the game's tables.
// ---------------------------------------------------------------------------
void tables(Rig& rig) {
    auto& db = rig.db();
    // Weapons: 10 lines of 25; the base grade is the weapon shop's best by its level rows, at most 22 (design 4.3:
    // grade 1 to level 9, 7 at 37-41, 10 at 52-60, 14 at 78-82, 18 at 98-102, 22 from 118).
    for (int line = 0; line < 10; ++line)
        for (int g = 1; g <= 25; ++g) {
            const int r = loot_record(LootCategory::weapon, line, g);
            check(r == 25 * line + g - 1 && r < 250 && !db.text("weapon", r, "NAME").empty(), "tables: weapon row");
        }
    const std::pair<int, int> points[] = {{1, 1}, {9, 1}, {10, 2}, {37, 7}, {41, 7}, {52, 10}, {60, 10}, {78, 14}, {82, 14}, {98, 18}, {102, 18}, {117, 21}, {118, 22}, {999, 22}};
    for (const auto& [level, grade] : points)
        check(loot_grades(LootCategory::weapon, 3, level)[0] == grade, "tables: weapon base grade " + std::to_string(grade) + " at level " + std::to_string(level));
    // Cores: 3 lines of 9, LVPOINT by grade; never the special rows 27-31.
    static const int core_levels[9] = {1, 22, 37, 61, 78, 93, 113, 138, 168};
    for (int k = 0; k < 3; ++k)
        for (int g = 1; g <= 9; ++g) {
            const int r = loot_record(LootCategory::core, k, g);
            check(r >= 0 && r < 27 && cell(rig, "armor1", r, "LVPOINT") == core_levels[g - 1], "tables: core row " + std::to_string(r));
            if (g > 1) check(cell(rig, "armor1", r, "KAITORI") > cell(rig, "armor1", r - 1, "KAITORI"), "tables: core grades rise");
        }
    // Boards: 14 kinds of 3 (LVPOINT 1, 61, 113, one name), never 42-44.
    for (int k = 0; k < 14; ++k)
        for (int g = 1; g <= 3; ++g) {
            const int r = loot_record(LootCategory::board, k, g);
            check(r >= 0 && r < 42 && cell(rig, "armor2", r, "LVPOINT") == (g == 1 ? 1 : g == 2 ? 61 : 113), "tables: board row " + std::to_string(r));
            check(stem(db.text("armor2", r, "NAME")) == stem(db.text("armor2", loot_record(LootCategory::board, k, 1), "NAME")), "tables: one board name");
        }
    // Chips: 15 families; every grade a plain row (no "+N" X-Data step), the price rising, one name.
    int three = 0, five = 0;
    std::vector<int> seen;
    for (int f = 0; f < 15; ++f) {
        const int last = loot_last_grade(LootCategory::chip, f);
        (last == 3 ? three : five) += 1;
        for (int g = 1; g <= last; ++g) {
            const int r = loot_record(LootCategory::chip, f, g);
            const std::string name = db.text("abChip", r, "NAME");
            check(r >= 0 && r < 185 && name.find('+') == std::string::npos, "tables: chip row " + std::to_string(r) + " is a plain grade");
            check(stem(name) == stem(db.text("abChip", loot_record(LootCategory::chip, f, 1), "NAME")), "tables: one chip name");
            if (g > 1) check(cell(rig, "abChip", r, "KAITORI") > cell(rig, "abChip", loot_record(LootCategory::chip, f, g - 1), "KAITORI"), "tables: chip grades rise");
            check(std::find(seen.begin(), seen.end(), r) == seen.end(), "tables: a chip row once");
            seen.push_back(r);
        }
    }
    check(three == 11 && five == 4, "tables: 11 chip families of three, 4 of five");
    std::cout << "  tables: weapons, Cores, Boards and chips match the game's tables\n";
}

// ---------------------------------------------------------------------------
// The golden list: one made-up character, boxes 1-20, levels 1 / 60 / 120 / 200.
// ---------------------------------------------------------------------------
std::string describe(const LootContent& c) {
    if (!c.device) return "x" + std::to_string(c.xdata);
    std::string out = std::string(1, "wcbxk"[std::size_t(c.roll.category)]) + std::to_string(c.item.record);
    if (c.item.rank) out += "m" + std::to_string(c.item.rank);
    if (c.item.value) out += "+" + std::to_string(c.item.value);
    if (c.shown == LootLuck::great) out += "!";
    if (c.shown == LootLuck::super) out += "!!";
    return out;
}
void golden(Rig&) {
    static const char* expected = "k18+1 k18+22 k22+36 k23+36\n"
                                  "c115 c115 c116 c116\n"
                                  "x200 x200 x200 x200\n"
                                  "w77+1! w86+55! w98+91! w98+91!\n"
                                  "x500 x500 x500 x500\n"
                                  "x500 x500 x500 x500\n"
                                  "c135 c135 c140 c140\n"
                                  "w25m2+1 w34m2+29 w46m2+48 w46m2+48\n"
                                  "c110 c110 c111 c111\n"
                                  "w125m2 w134m2 w146m2 w146m2\n"
                                  "b33+1 b33+37 b34+61 b34+61\n"
                                  "x500 x500 x500 x500\n"
                                  "c90 c90 c95 c95\n"
                                  "w27m2! w36m2! w48m2! w48m2!\n"
                                  "c75 c75 c80 c80\n"
                                  "c105 c105 c106 c106\n"
                                  "b39+1 b39+42 b40+70 b40+70\n"
                                  "w226+1 w235+47 w247+77 w247+77\n"
                                  "b18 b18 b19 b19\n"
                                  "w50m2 w59m2 w71m2 w71m2\n";
    std::string got;
    for (std::uint32_t n = 0; n < 20; ++n) {
        const auto roll = loot_roll(0x1234ABCDu, u"Tester", n);
        for (const int level : {1, 60, 120, 200}) got += describe(loot_content(roll, level)) + (level == 200 ? "\n" : " ");
    }
    if (got != expected) std::cout << "golden list:\n" << got;
    check(got == expected, "golden: boxes 1-20 of the made-up character");
    // Another name or UNIQUE is another series; the same inputs the same box.
    check(describe(loot_content(loot_roll(0x1234ABCDu, u"Tester", 3), 99)) == describe(loot_content(loot_roll(0x1234ABCDu, u"Tester", 3), 99)), "golden: pure");
    int differ = 0;
    for (std::uint32_t n = 0; n < 20; ++n) {
        differ += describe(loot_content(loot_roll(0x1234ABCDu, u"Testes", n), 99)) != describe(loot_content(loot_roll(0x1234ABCDu, u"Tester", n), 99));
        differ += describe(loot_content(loot_roll(0x1234ABCEu, u"Tester", n), 99)) != describe(loot_content(loot_roll(0x1234ABCDu, u"Tester", n), 99));
    }
    check(differ >= 30, "golden: another name or UNIQUE gives another series (" + std::to_string(differ) + " of 40 differ)");
    std::cout << "  golden: 20 boxes at 4 levels\n";
}

// ---------------------------------------------------------------------------
// One million rolls against the shown table (+-0.2 points).
// ---------------------------------------------------------------------------
void million(Rig& rig) {
    const auto& o = kLootOdds;
    std::array<long, 5> cat{};
    std::array<std::array<long, 15>, 5> kind{};
    std::array<long, 4> luck{};
    std::array<long, 6> mods{};
    std::array<long, 101> plus{};
    std::array<std::array<long, 6>, 5> cat_mods{};
    std::array<std::array<long, 4>, 5> cat_luck{};
    long plus_on = 0;
    double sale60 = 0, sale138 = 0;
    const long n = 1000000;
    auto& db = rig.db();
    for (long i = 0; i < n; ++i) {
        const std::uint32_t unique = std::uint32_t(i / 1000) * 2654435761u;
        const std::u16string name = u"Tamer" + std::u16string(1, char16_t(u'A' + (i / 1000) % 26));
        const auto r = loot_roll(unique, name, std::uint32_t(i % 1000));
        ++cat[std::size_t(r.category)];
        ++kind[std::size_t(r.category)][std::size_t(r.kind)];
        ++luck[std::size_t(r.luck)];
        ++mods[std::size_t(r.mods)];
        ++cat_mods[std::size_t(r.category)][std::size_t(r.mods)];
        ++cat_luck[std::size_t(r.category)][std::size_t(r.luck)];
        plus_on += r.plus_on;
        check(r.plus >= 1 && r.plus <= 100, "million: +N 1..100");
        ++plus[std::size_t(r.plus)];
        if (i % 10 == 0) {
            const auto a = loot_content(r, 60), b = loot_content(r, 138);
            sale60 += a.device ? device_price(db, a.item, false) : 0;
            sale138 += b.device ? device_price(db, b.item, false) : 0;
        }
    }
    double worst = 0;
    auto near = [&](long count, long total, double share, const std::string& what) {
        const double got = 100.0 * double(count) / double(total), want = 100.0 * share;
        worst = std::max(worst, std::abs(got - want));
        check(std::abs(got - want) <= 0.2, "million: " + what + " " + std::to_string(got) + " % against " + std::to_string(want) + " %");
    };
    for (std::size_t c = 0; c < 5; ++c) {
        near(cat[c], n, o.category[c] / 10000.0, std::string(cat_name(LootCategory(c))));
        const int kinds = o.kinds[c];
        for (int k = 0; k < kinds; ++k) {
            const double share = c == std::size_t(LootCategory::xdata) ? o.xdata[std::size_t(k)] / 10000.0 : 1.0 / kinds;
            near(kind[c][std::size_t(k)], cat[c], share, std::string(cat_name(LootCategory(c))) + " kind " + std::to_string(k));
        }
        for (int k = kinds; k < 15; ++k) check(kind[c][std::size_t(k)] == 0, "million: no kind past the list");
    }
    for (std::size_t l = 0; l < 4; ++l) near(luck[l], n, o.luck[l] / 10000.0, "luck " + std::to_string(l));
    for (std::size_t m = 0; m < 6; ++m) near(mods[m], n, o.mods[m] / 10000.0, "Mods " + std::to_string(m));
    near(plus_on, n, o.plus / 10000.0, "+N");
    // The draws are independent of each other: the category with the luck and the Mods.
    for (std::size_t c = 0; c < 5; ++c) {
        for (std::size_t l = 0; l < 4; ++l)
            near(cat_luck[c][l], n, o.category[c] / 10000.0 * o.luck[l] / 10000.0, std::string(cat_name(LootCategory(c))) + " with luck " + std::to_string(l));
        for (std::size_t m = 0; m < 6; ++m)
            near(cat_mods[c][m], n, o.category[c] / 10000.0 * o.mods[m] / 10000.0, std::string(cat_name(LootCategory(c))) + " with Mods " + std::to_string(m));
    }
    for (int v = 1; v <= 100; ++v) near(plus[std::size_t(v)], n, 0.01, "+" + std::to_string(v));
    std::cout << "  million: every share within " << worst << " points of the table; sample sale value level 60 " << long(sale60 / (n / 10))
              << ", level 138 " << long(sale138 / (n / 10)) << "\n";
}

// ---------------------------------------------------------------------------
// The value check (design 4.4, D10) and the grades' order, levels 1-999.
// ---------------------------------------------------------------------------
void value(Rig& rig) {
    auto& db = rig.db();
    const auto& o = kLootOdds;
    double best_avg = 0;
    int best_level = 0, best_single = 0;
    std::string table;
    std::array<std::array<int, 280>, 4> plain_price{};
    for (auto& row : plain_price) row.fill(-1);
    for (int level = 1; level <= 999; ++level) {
        // The exact average over every outcome (shares per 10,000): sale = KAITORI(row) + 25 +N + the Mods bonus.
        double avg = 0, rich = 0;
        for (std::size_t c = 0; c < 5; ++c) {
            const auto cat_c = LootCategory(c);
            if (cat_c == LootCategory::xdata) continue; // X-Data cannot be sold (design 1.6)
            const double pc = o.category[c] / 10000.0;
            for (int k = 0; k < o.kinds[c]; ++k)
                for (std::size_t l = 0; l < 4; ++l)
                    for (std::size_t m = 0; m < 6; ++m)
                        for (int pv = 0; pv <= 100; ++pv) {
                            // pv 0: no +N (half), else +pv (1/200 each)
                            const double pp = pv == 0 ? (10000 - o.plus) / 10000.0 : o.plus / 10000.0 / o.plus_max;
                            LootRoll r;
                            r.category = cat_c;
                            r.kind = k;
                            r.luck = LootLuck(l);
                            r.mods = int(m);
                            r.plus_on = pv > 0;
                            r.plus = std::max(pv, 1);
                            const bool uses_mods = cat_c == LootCategory::weapon || cat_c == LootCategory::core;
                            if (!uses_mods && m > 0) continue;
                            if (cat_c == LootCategory::chip && pv > 0) continue;
                            const double pm = uses_mods ? o.mods[m] / 10000.0 : 1.0;
                            const double ppl = cat_c == LootCategory::chip ? 1.0 : pp;
                            const double p = pc / o.kinds[c] * o.luck[l] / 10000.0 * pm * ppl;
                            // The plain device's price from the table (once per grade), the +N and the Mods added as 803B08F8
                            // does; checked against device_price at the richest outcome.
                            const auto content = loot_content(r, level);
                            static const int sell_rank[6] = {0, 250, 750, 3000, 6000, 12000};
                            auto& plain = plain_price[std::size_t(content.item.type)][std::size_t(content.item.record)];
                            if (plain < 0) plain = device_price(db, ItemDevice{content.item.type, content.item.record}, false);
                            const int sale = plain + 25 * content.item.value + (uses_mods ? sell_rank[m] : 0);
                            if (m == 5 && pv == 100) check(sale == device_price(db, content.item, false), "value: the sale price is 803B08F8's");
                            avg += p * sale;
                            if (sale >= kLootBoxPrice) rich += p;
                            best_single = std::max(best_single, sale);
                        }
        }
        check(avg < 5000 && avg < kLootBoxPrice / 2, "value: level " + std::to_string(level) + " sells for " + std::to_string(avg) + " on average");
        if (avg > best_avg) best_avg = avg, best_level = level;
        // Design 4.4's table (computed with +N even on 1..min(level, 100)): within 5 bits, the share selling for 10,000+ exact.
        static const std::array<std::array<int, 3>, 7> design{{{1, 724, 5}, {40, 1062, 5}, {60, 1332, 5}, {80, 2417, 11}, {100, 3115, 27}, {120, 4175, 61}, {138, 4407, 95}}};
        for (const auto& row : design)
            if (row[0] == level)
                check(std::abs(avg - row[1]) <= 5 && int(rich * 1000 + 0.5) == row[2],
                      "value: level " + std::to_string(level) + " average " + std::to_string(avg) + " (design " + std::to_string(row[1]) + "), 10,000+ " +
                          std::to_string(rich * 100) + " %");
        if (level == 1 || level == 40 || level == 60 || level == 80 || level == 100 || level == 120 || level == 138 || level == 999)
            table += " " + std::to_string(level) + ":" + std::to_string(long(avg + 0.5)) + "/" + std::to_string(int(rich * 1000 + 0.5) / 10.0).substr(0, 4) + "%";
        // The grades: never lower at a higher level; weapons and Cores Normal < Good < Great < Super.
        for (const auto c : kCats) {
            if (c == LootCategory::xdata) continue;
            for (int k = 0; k < o.kinds[std::size_t(c)]; ++k) {
                const auto g = loot_grades(c, k, level), up = loot_grades(c, k, level + 1);
                for (std::size_t l = 0; l < 4; ++l) {
                    check(up[l] >= g[l] && g[l] >= 1 && g[l] <= loot_last_grade(c, k), "value: a higher level never gives a lower grade");
                    if (l > 0) check(g[l] >= g[l - 1], "value: more luck never a lower grade");
                }
                if (c == LootCategory::weapon || c == LootCategory::core)
                    check(g[0] < g[1] && g[1] < g[2] && g[2] < g[3], "value: Normal < Good < Great < Super for " + std::string(cat_name(c)) +
                                                                          " at level " + std::to_string(level));
            }
        }
    }
    check(best_single == 33665, "value: the best single box sells for " + std::to_string(best_single) + " (design: 33,665)");
    std::cout << "  value: average sale value / share selling for 10,000+ by level:" << table << "; the highest " << long(best_avg)
              << " (level " << best_level << "), the best box " << best_single << "\n";
}

// ---------------------------------------------------------------------------
// Every content valid by the server's device rules (SEAMLESS 9.1.6 device_*,
// lane S's CharacterRows) and the engine's (cheat_device_valid); none of the
// forbidden rows (design 1.4).
// ---------------------------------------------------------------------------
void valid(Rig& rig) {
    auto& db = rig.db();
    static const int max_record[4] = {276, 31, 44, 185};
    long n = 0;
    for (int level = 1; level <= 999; ++level)
        for (const auto c : kCats)
            for (int k = 0; k < kLootOdds.kinds[std::size_t(c)]; ++k)
                for (int l = 0; l < 4; ++l)
                    for (int m = 0; m <= 5; m += 5)
                        for (const int pv : {0, 1, 100}) {
                            LootRoll r{c, LootLuck(l), k, m, pv > 0, std::max(pv, 1)};
                            const auto content = loot_content(r, level);
                            ++n;
                            if (!content.device) {
                                check(content.xdata == 200 || content.xdata == 500 || content.xdata == 1000, "valid: X-Data 200 / 500 / 1,000");
                                continue;
                            }
                            const auto& d = content.item;
                            const auto word = d.pack();
                            const auto back = ItemDevice::unpack(word);
                            check(back.type == d.type && back.record == d.record && back.rank == d.rank && back.value == d.value,
                                  "valid: the device word holds it");
                            check(d.type >= 0 && d.type <= 3 && d.record >= 0 && d.record <= max_record[d.type] && d.record < db.rows(device_table(d)),
                                  "valid: device_kind / device_record");
                            check(!d.flag && (word & 0x800u) == 0, "valid: not equipped, bit 11 clear");
                            check(d.rank >= 0 && d.rank <= (d.type <= 1 ? 5 : 0), "valid: device_mods (Mods only on weapons and Cores)");
                            check(d.type != 3 || d.value == 0, "valid: no +N on chips");
                            check(d.value >= 0 && d.value <= std::min(100, level), "valid: +N at most 100 and the level");
                            check(GameSystem::cheat_device_valid(*rig.engine, d), "valid: the engine's device rule");
                            // Forbidden (design 1.4): signature and start weapons, placeholders, the special Cores and Boards, X-Data chip steps.
                            if (d.type == 0) check(d.record < 250, "valid: a line weapon");
                            if (d.type == 1) check(d.record < 27, "valid: a line Core");
                            if (d.type == 2) check(d.record < 42, "valid: a plain Board");
                            if (d.type == 3) check(d.record < 185 && db.text("abChip", d.record, "NAME").find('+') == std::string::npos, "valid: a plain chip");
                        }
    std::cout << "  valid: " << n << " contents (levels 1-999, every kind, luck, Mods 0 / 5, +N 0 / 1 / 100)\n";
}

// ---------------------------------------------------------------------------
// The purchase on a slot: refusals in order, the one step, the same box
// after a reload, the system generator untouched, X-Data cut at 9,999.
// ---------------------------------------------------------------------------
void open(Rig& rig) {
    auto& engine = *rig.engine;
    auto& p = rig.p();
    p.unique = 0x5EED0001u;
    p.name = u"Boxer";
    p.boxes_opened = 7;
    p.devices.assign(3, ItemDevice{0, 266});
    p.xdata = 100;
    p.stats.level = 30;
    p.base_level.fill(1);
    p.base_level[5] = 87; // another form's level counts
    check(loot_level(p) == 87, "open: the highest level of any form");
    const SystemRandom random_before = fight::generator();
    // Refusals: bits before the folder, the number must be the shown one.
    p.bits = kLootBoxPrice - 1;
    check(loot_refusal(p) == LootRefusal::bits && !loot_open(engine, 0, 7), "open: 9,999 bits refused");
    p.bits = 50000;
    p.devices.assign(36, ItemDevice{0, 266});
    check(loot_refusal(p) == LootRefusal::folder_full && !loot_open(engine, 0, 7), "open: a full folder refused");
    p.bits = kLootBoxPrice - 1;
    check(loot_refusal(p) == LootRefusal::bits, "open: bits are told first");
    p.bits = 50000;
    p.devices.assign(3, ItemDevice{0, 266});
    check(!loot_open(engine, 0, 6) && p.boxes_opened == 7 && p.bits == 50000, "open: another number changes nothing");
    check(p.bits == 50000 && p.boxes_opened == 7 && p.devices.size() == 3, "open: refusals change nothing");
    // Three boxes, then the reload: the same three.
    const auto before = p;
    std::vector<std::string> first, again;
    for (int i = 0; i < 3; ++i) {
        const auto want = loot_content(loot_roll(p.unique, p.name, p.boxes_opened), 87);
        const auto got = loot_open(engine, 0, p.boxes_opened);
        check(got && describe(*got) == describe(want), "open: the box is the pure function's");
        first.push_back(describe(*got));
    }
    check(p.bits == 20000 && p.boxes_opened == 10, "open: 3 x 10,000 bits, the number 10");
    // Through the save record (bytes 1-3) and back.
    const auto record = rig.sys().make_record(engine, 0);
    check(record.boxes_opened == 10, "open: the record keeps the number");
    p = before;
    for (int i = 0; i < 3; ++i) again.push_back(describe(*loot_open(engine, 0, p.boxes_opened)));
    check(first == again, "open: after a reload the same three boxes");
    // A form switch changes nothing (the highest level).
    p = before;
    p.stats.level = 87;
    p.base_level[5] = 30;
    check(describe(*loot_open(engine, 0, 7)) == first[0], "open: another form, the same box");
    // X-Data: cut at 9,999 (find an X-Data box of this series).
    p = before;
    std::uint32_t x = 0;
    while (loot_roll(p.unique, p.name, x).category != LootCategory::xdata) ++x;
    p.boxes_opened = x;
    p.xdata = 9900;
    const auto xd = loot_open(engine, 0, x);
    check(xd && !xd->device && p.xdata == kLootXdataCap && p.devices.size() == before.devices.size(), "open: X-Data cut at 9,999, no device");
    check(fight::generator() == random_before, "open: the system generator untouched");
    p = before;
    p.boxes_opened = kLootBoxLast;
    check(loot_refusal(p) == LootRefusal::last_box && !loot_open(engine, 0, kLootBoxLast), "open: the 24-bit number's end");
    p = before;
    std::cout << "  open: refusals, three boxes, the reload, a form switch, X-Data, the generator\n";
}

// ---------------------------------------------------------------------------
// The box windows by pad (design 4.2): SUBWND GENERATE CNOS as the keeper's
// talk script sends it; the menu's third line.
// ---------------------------------------------------------------------------
void open_keeper(Rig& rig) {
    Packet open;
    open.strings = {"CNOS"};
    open.ints = {0};
    rig.tap.lines.clear();
    rig.engine->messenger().send(*rig.engine, "SUBWND", std::nullopt, -1, "GENERATE", open);
    for (int i = 0; i < 150; ++i) rig.step();
    check(rig.window(), "CNOS opens");
}
std::string seen(Rig& rig) {
    std::string out;
    for (const auto& line : rig.tap.lines)
        if (line.find("text STWINFONT") != std::string::npos) out += "\n    " + line;
    return out;
}
void expect_text(Rig& rig, const std::string& text, const std::string& what) {
    check(rig.tap.has(text), what + ": \"" + text + "\" shown; the texts:" + seen(rig));
}
// The first box number from `from` on whose content is a device (a weapon if `weapon`).
std::uint32_t device_box(const GameSystem::PlayerSlot& p, std::uint32_t from, bool weapon) {
    std::uint32_t n = from;
    for (;; ++n) {
        const auto c = loot_content(loot_roll(p.unique, p.name, n), loot_level(p));
        if (c.device && (!weapon || (c.item.type == 0 && c.shown != LootLuck::normal))) return n;
    }
}
// Agumon at level 87 (every form's highest), a start weapon in socket 1 and `loose` more, every skill 30.
void set_player(Rig& rig, int loose, int bits, int xdata) {
    auto& p = rig.p();
    p.devices.assign(1, ItemDevice{0, 266, true});
    for (int i = 0; i < loose; ++i) p.devices.push_back(ItemDevice{0, 100});
    p.power_socket = {0, -1, -1};
    p.power_pocket.assign(5, -1);
    p.main_slot.assign(1, -1);
    p.main_pocket.assign(5, -1);
    p.sub_slot.assign(1, -1);
    p.stats.skill.fill(30);
    p.stats.level = 87;
    p.base_level[std::size_t(p.stats.species)] = 87;
    p.bits = bits;
    p.xdata = xdata;
    if (p.unique == 0) p.unique = 0x0BADBEEFu;
    if (p.name.empty()) p.name = u"Tester";
    rig.sys().recalc_player(*rig.engine, 0);
}

void menu(Rig& rig) {
    auto& p = rig.p();
    set_player(rig, 2, 25000, 9500);
    p.boxes_opened = device_box(p, 0, true);
    const std::uint32_t n0 = p.boxes_opened;
    const auto want = loot_content(loot_roll(p.unique, p.name, n0), 87);
    // 1. The menu's third line, the first page.
    open_keeper(rig);
    expect_text(rig, "Buy a Loot Box.", "menu");
    rig.press(b::down, 20);
    rig.press(b::down, 20);
    rig.tap.lines.clear();
    rig.press(b::a, 90);
    expect_text(rig, "Buy it.", "first page");
    expect_text(rig, "Show the odds.", "first page");
    expect_text(rig, "10,000", "first page: the price");
    expect_text(rig, "Box No.", "first page");
    expect_text(rig, "In 100 boxes:", "first page");
    expect_text(rig, "  Weapon", "first page: weapons");
    check(!rig.tap.has("Better things come"), "first page: no note at level 87");
    // 2. The odds pages: right turns, A back.
    rig.press(b::down, 20);
    rig.tap.lines.clear();
    rig.press(b::a, 90);
    expect_text(rig, "What is in it", "odds 1");
    expect_text(rig, "Weapon, 10 kinds", "odds 1");
    expect_text(rig, "7.2", "odds 1: 200 X-Data");
    rig.tap.lines.clear();
    rig.press(b::right, 40);
    expect_text(rig, "How good it is", "odds 2");
    expect_text(rig, "  Mods: 5", "odds 2");
    rig.tap.lines.clear();
    rig.press(b::right, 40);
    expect_text(rig, "Grades, level 87", "odds 3");
    expect_text(rig, "Weapons, Cores, Boards:", "odds 3: +N on Boards too");
    expect_text(rig, "+N on half: +1 to +87", "odds 3");
    rig.tap.lines.clear();
    rig.press(b::right, 40);
    expect_text(rig, "Mod Chip, 4 kinds", "odds 4");
    rig.tap.lines.clear();
    rig.press(b::right, 40);
    check(!rig.tap.has("text STWINFONT13"), "odds: no page after the last" + seen(rig));
    rig.tap.lines.clear();
    rig.press(b::a, 90);
    expect_text(rig, "Buy it.", "odds: A back to the first page");
    check(p.bits == 25000 && p.boxes_opened == n0, "odds: nothing paid");
    // 3. Buy it.: the question (the X-Data warning), the cursor on No: A = no.
    rig.tap.lines.clear();
    rig.press(b::a, 90);
    expect_text(rig, "Open Box No. " + std::to_string(n0 + 1) + " for 10,000 BITS?", "question");
    expect_text(rig, "You have 25,000 BITS.", "question");
    expect_text(rig, "X-Data over 9,999 is lost.", "question");
    rig.press(b::a, 60);
    rig.press(b::a, 90); // No (the cursor starts on it)
    check(p.bits == 25000 && p.boxes_opened == n0 && p.devices.size() == 3, "no: nothing changed");
    // 4. B on the question is no too.
    rig.press(b::a, 90);
    rig.press(b::b, 90);
    check(p.bits == 25000 && p.boxes_opened == n0 && rig.window(), "B on the question: nothing changed");
    // 5. Yes: the result, then Buy another one. (yes: the question of the next box, B).
    rig.press(b::a, 90);
    rig.press(b::a, 60);
    rig.press(b::up, 20);
    rig.tap.lines.clear();
    rig.press(b::a, 90);
    check(p.bits == 15000 && p.boxes_opened == n0 + 1 && p.devices.size() == 4 && p.devices[3].pack() == want.item.pack(),
          "yes: 10,000 bits for the box's content");
    std::string plain; // the name's ASCII part (the trace writes the glyphs as <hex>)
    for (const char ch : stem(rig.db().text("weapon", want.item.record, "NAME")))
        if (static_cast<unsigned char>(ch) < 0x80) plain += ch;
    while (!plain.empty() && plain.front() == ' ') plain.erase(0, 1);
    expect_text(rig, plain, "result: the name");
    expect_text(rig, "Grade", "result: the grade");
    expect_text(rig, want.shown == LootLuck::super ? "Super!" : "Great!", "result: the luck");
    expect_text(rig, "Needs ", "result: the skill");
    rig.tap.lines.clear();
    rig.press(b::a, 60);
    expect_text(rig, "Buy another one.", "another");
    rig.press(b::up, 20);
    rig.tap.lines.clear();
    rig.press(b::a, 90);
    expect_text(rig, "Open Box No. " + std::to_string(n0 + 2) + " for", "another: the next box's question");
    rig.press(b::b, 90);
    check(p.bits == 15000 && p.boxes_opened == n0 + 1, "another: B, nothing more paid");
    // 6. The folder full: the game's note, nothing changed.
    while (p.devices.size() < 36) p.devices.push_back(ItemDevice{0, 100});
    rig.tap.lines.clear();
    rig.press(b::a, 90);
    check(!rig.tap.has("Open Box No."), "folder full: no question" + seen(rig));
    rig.press(b::a, 90);
    check(p.bits == 15000 && p.boxes_opened == n0 + 1 && p.devices.size() == 36, "folder full: nothing changed");
    // 7. Bits short (told before the folder).
    p.bits = kLootBoxPrice - 1;
    rig.tap.lines.clear();
    rig.press(b::a, 90);
    check(!rig.tap.has("Open Box No."), "bits: no question" + seen(rig));
    rig.press(b::a, 90);
    check(p.bits == kLootBoxPrice - 1 && p.boxes_opened == n0 + 1, "bits: nothing changed");
    // 8. B: the keeper's menu again.
    rig.tap.lines.clear();
    rig.press(b::b, 90);
    expect_text(rig, "Appraise an Item.", "back: the menu");
    rig.close_all();
    // 9. Below level 60 the first page says better things come with a higher level.
    set_player(rig, 2, 25000, 0);
    p.stats.level = 30;
    p.base_level.fill(1);
    open_keeper(rig);
    rig.press(b::down, 20);
    rig.press(b::down, 20);
    rig.tap.lines.clear();
    rig.press(b::a, 90);
    expect_text(rig, "Better things come", "level 30");
    check(!rig.tap.has("X-Data over"), "level 30: no X-Data warning before the question");
    rig.close_all();
    std::cout << "  menu: the first page, the odds pages, no / B / yes, the result, another, folder full, bits, back\n";
}

// ---------------------------------------------------------------------------
// The save of the game's menu run (tools/menu/loot_box.sh): Agumon at level
// 87, a start weapon in socket 1 and 34 more (the folder full after one box),
// 35,000 bits, 9,500 X-Data, the box number at a lucky weapon.
// ---------------------------------------------------------------------------
void run_save(Rig& rig, const std::filesystem::path& path) {
    set_player(rig, 34, 35000, 9500);
    auto& p = rig.p();
    p.boxes_opened = device_box(p, 0, true);
    std::vector<dw4::save::Record> records{rig.sys().make_record(*rig.engine, 0)};
    const auto file = dw4::save::write_file(std::vector<std::uint8_t>(dw4::save::kHeaderSize, 0), records);
    const auto head = dw4::save::encode_gci_entry(dw4::save::GciEntry{});
    std::vector<std::uint8_t> gci(head.begin(), head.end());
    gci.insert(gci.end(), file.begin(), file.end());
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(gci.data()), std::streamsize(gci.size()));
    check(bool(out), "save: written to " + path.string());
    const auto c = loot_content(loot_roll(p.unique, p.name, p.boxes_opened), 87);
    std::cout << "  save: box " << p.boxes_opened + 1 << " = weapon " << c.item.record << " (" << describe(c) << "), 35 devices, 35000 bits\n";
}

void run_card(const std::filesystem::path& in, const std::filesystem::path& out_path) {
    std::ifstream file(in, std::ios::binary);
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)), {});
    check(bytes.size() > dw4::save::kGciEntrySize + dw4::save::kHeaderSize, "card: " + in.string() + " read");
    const std::span<const std::uint8_t> body(bytes.data() + dw4::save::kGciEntrySize, bytes.size() - dw4::save::kGciEntrySize);
    auto records = dw4::save::read_file(body);
    check(records && !records->empty() && (*records)[0].used, "card: box 1 holds a character");
    auto& r = (*records)[0];
    r.bits = 40000;
    auto referenced = [&](int i) {
        auto in_list = [&](const auto& list) { return std::find(list.begin(), list.end(), i) != list.end(); };
        return in_list(r.power_socket) || in_list(r.power_pocket) || in_list(r.main_pocket) || r.main_slot == i || r.sub_slot == i;
    };
    int freed = 0;
    for (int i = 30; i < 36; ++i)
        if (r.devices[std::size_t(i)] != -1 && !referenced(i) && !(r.devices[std::size_t(i)] & 0x400)) {
            r.devices[std::size_t(i)] = -1;
            ++freed;
        }
    check(std::all_of(r.devices.begin() + 30, r.devices.end(), [](std::int32_t d) { return d == -1; }), "card: lines 30-35 empty");
    const auto written = dw4::save::write_file(body.subspan(0, dw4::save::kHeaderSize), *records);
    std::ofstream out(out_path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(dw4::save::kGciEntrySize));
    out.write(reinterpret_cast<const char*>(written.data()), std::streamsize(written.size()));
    check(bool(out), "card: written to " + out_path.string());
    int level = r.level;
    for (const auto l : r.base_level) level = std::max(level, int(l));
    std::cout << "  card: " << freed << " devices out, 40000 bits, level " << level << ", boxes opened " << r.boxes_opened << "; next:";
    for (std::uint32_t n = r.boxes_opened; n < r.boxes_opened + 3; ++n) std::cout << " " << describe(loot_content(loot_roll(r.unique, r.name, n), level));
    std::cout << "\n";
}

void dump(Rig& rig) {
    auto& db = rig.db();
    for (int r = 0; r < 277; ++r) {
        std::string txt = db.text("weapon", r, "TXT");
        txt = txt.substr(0, txt.find('\r'));
        std::cout << "  weapon " << r << " " << db.text("weapon", r, "NAME") << " | SKILL " << db.number("weapon", r, "SKILL").value_or(-9)
                  << " SKILLPOINT " << db.number("weapon", r, "SKILLPOINT").value_or(-9) << " | " << txt << "\n";
    }
    for (const char* table : {"armor1", "armor2", "abChip"}) {
        const int rows = db.rows(table);
        std::cout << table << " " << rows << " rows\n";
        for (int r = 0; r < rows; ++r)
            std::cout << "  " << r << " " << db.text(table, r, "NAME") << " | LV " << db.number(table, r, "LVPOINT").value_or(-9)
                      << " KAI " << db.number(table, r, "KAITORI").value_or(-9) << " HAN " << db.number(table, r, "HANBAI").value_or(-9)
                      << " NEXTX " << db.number(table, r, "NEXTX").value_or(-9) << " ISHAKAI " << db.number(table, r, "ISHAKAI").value_or(-9) << "\n";
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        const char* env = std::getenv("DW4_TEST_DATA");
        const std::filesystem::path data = argc > 1 && argv[1][0] ? argv[1] : env ? env : "";
        if (data.empty() || !std::filesystem::exists(data)) {
            std::cout << "loot_box: no game data, skipped\n";
            return 0;
        }
        set_env("DW4_TRACE_TEXT", "1");
        set_env("DW4_CARD_RECORD", "");
        const std::string only = argc > 2 ? argv[2] : "";
        Rig rig;
        start(rig, data, "stagml12");
        if (only == "dump") dump(rig);
        if (only.empty() || only == "rules") {
            tables(rig);
            golden(rig);
            million(rig);
            value(rig);
            valid(rig);
            open(rig);
        }
        if (only.empty() || only == "menu") menu(rig);
        if (only == "save") run_save(rig, argc > 3 ? std::filesystem::path(argv[3]) : scratch() / "box_run.gci");
        if (only == "card" && argc > 4) run_card(argv[3], argv[4]);
        std::cout << "loot_box: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "loot_box FAILED: " << error.what() << '\n';
        return 1;
    }
}
