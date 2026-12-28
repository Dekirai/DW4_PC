// The level sync's rule and values (GuestLevel, dw4/engine/level_sync.hpp):
// what a guest above the host's level plays with. Without the game data the
// arithmetic, who is lowered and the calls without tables; with it (argument 1
// or DW4_TEST_DATA), one offline engine in dng101b1, then one in stagml13:
//  - cells: the reference values of the plan;
//  - forms: 16 forms with the same items, each with its own signature weapon;
//  - values: 1,000 fixed characters with 8 caps each, every cap from 1 to 998:
//    all values against a second calculation written here from the rule, none
//    above the player's own (defence and spirit only where the own Board takes
//    from them), nothing of the player's own changed, and back again;
//  - stronger: for one cap a stronger guest is never the weaker one;
//  - items: the lines and steps of the tables and the records outside them;
//  - mods, shop: what a Mod counts at most is the best one the shop sells;
//  - skill, techniques: rank, damage, training and the technique events;
//  - share: HP and MP over a change of the cap, a defeated player;
//  - no one-hits, crates, power down, magic, defeat: the fight;
//  - everyone: the item caps for a guest at or below the cap, and whether
//    something of theirs counts less (the status window's sentence).
// A second argument runs only the part with that name.
// The second calculation starts from the engine's own before the level sync,
// so a cap of 0 also proves that nothing changed for everybody else.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/level_sync.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/engine/port_events.hpp"
#include "dw4/engine/random.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::PadSample;
using Slot = GameSystem::PlayerSlot;
int checks{}, failures{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
std::string str(std::int64_t value) { return std::to_string(value); }

// ---------------------------------------------------------------------------
// Without the game data
// ---------------------------------------------------------------------------
void share() {
    check(rescaled(0, 54071, 482, 1) == 0 && rescaled(54071, 54071, 482, 1) == 482, "defeated stays defeated, full stays full");
    check(rescaled(1, 99999, 10, 1) == 1 && rescaled(1, 99999, 10, 0) == 0, "at least 1 HP, but MP may reach 0");
    check(rescaled(99998, 99999, 99999, 1) == 99998, "64 bits: 99,998 of 99,999");
    check(rescaled(241, 482, 54071, 1) == 27036 && rescaled(27036, 54071, 482, 1) == 241, "up and down again");
    // Down and up again: at most half a small HP away, and the second round
    // trip changes nothing, so nobody heals by it.
    std::mt19937 rng(20);
    for (int i = 0; i < 10000; ++i) {
        const int large = 2 + int(rng() % 99998), small = 1 + int(rng() % unsigned(large));
        const int hp = 1 + int(rng() % unsigned(large));
        const int down = rescaled(hp, large, small, 1), up = rescaled(down, small, large, 1);
        const auto at = str(hp) + " of " + str(large) + " in " + str(small) + ": " + str(down) + ", back " + str(up);
        check(down >= 1 && down <= small && up >= 1 && up <= large, "within the bar: " + at);
        // (Below half a small HP the least one, 1, is up to a whole one away.
        // The last term: the rounding on the way back.)
        const bool least = std::int64_t(hp) * small * 2 < large;
        check(std::int64_t(std::abs(up - hp)) * small * 2 <= std::int64_t(large) * (least ? 2 : 1) + 2 * small, "at most half a small HP: " + at);
        check(rescaled(up, large, small, 1) == down, "the second way down is the first: " + at);
    }
}

// A Power Up adds the same number to both maxima and no HP.
void share_with_power_up() {
    check(rescaled_hp(482, 482 + 146, 54071 + 146, 146) == 54071, "full before the Power Up: his own bar without it");
    check(rescaled_hp(54071, 54071 + 146, 482 + 146, 146) == 482, "and the way down");
    check(rescaled_hp(241, 482 + 146, 54071 + 146, 146) == 27036, "the share of the bar without it");
    check(rescaled_hp(500, 482 + 146, 54071 + 146, 146) == 54071 + 18, "above that bar one to one");
    check(rescaled_hp(628, 628, 54217, 146) == 54217 && rescaled_hp(0, 628, 54217, 146) == 0 && rescaled_hp(1, 54217, 628, 146) == 1,
          "full stays full, defeated stays defeated, at least 1 HP");
    std::mt19937 rng(21);
    for (int i = 0; i < 10000; ++i) {
        const int large = 2 + int(rng() % 90000), small = 1 + int(rng() % unsigned(large)), buff = int(rng() % 2500);
        const int hp = int(rng() % unsigned(small + 1));
        const auto at = str(hp) + " of " + str(small) + " in " + str(large) + ", Power Up " + str(buff);
        check(rescaled_hp(hp, small, large, 0) == rescaled(hp, small, large, 1), "without one the plain share: " + at);
        const int with = rescaled_hp(hp, small + buff, large + buff, buff);
        check(with == (buff == 0 || hp < small ? rescaled(hp, small, large, 1) : large), "the same HP as without it: " + at);
        const int raised = 1 + int(rng() % unsigned(small + buff)), up = rescaled_hp(raised, small + buff, large + buff, buff);
        check(up >= std::min(raised, large) && up <= large + buff && rescaled_hp(up, large + buff, small + buff, buff) == raised, "up and down again: " + at);
    }
    // A bar the Power Up alone is as large as (a damaged number): nothing below 1.
    check(rescaled_hp(5, 10, 99999, 4000) >= 1 && rescaled_hp(5, 99999, 10, 4000) >= 1, "within the bar");
}

void slot_facts() {
    GameSystem::Stats stats;
    stats.level = 300;
    stats.skill[0] = 6000;
    check(!stats.lowered() && stats.fight_level() == 300 && stats.fight_skill(0) == 6000, "without a cap the own values");
    stats.level_cap = 33;
    stats.grade_cap = 30;
    check(stats.lowered() && stats.fight_level() == 33 && stats.fight_skill(0) == 990 && stats.fight_skill(1) == 1, "above the cap");
    stats.level = 33;
    check(!stats.lowered() && stats.fight_level() == 33, "at the cap: not lowered");
}

// Who plays lowered: the exempt slot never, whatever the numbers say, a guest
// at or below the cap only with the item caps for everybody.
void who() {
    Engine engine{dw4::MountedResources{}};
    auto& players = engine.get<GameSystem>()->players;
    const int levels[4] = {500, 9, 60, 999};
    for (std::size_t s = 0; s < 4; ++s) {
        players[s].joined = s != 3;
        players[s].stats.level = levels[s];
        players[s].stats.ready = true;
    }
    const GuestLevel order{11, 10, 0, 0};
    const LevelCap none{}, lowered{11, 10};
    engine.set_guest_level(order);
    check(engine.online().guest_level.none() && engine.wanted_level_cap(2) == none, "offline: no order");
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0111;
    rules.guest_level = order;
    engine.set_online(rules);
    check(engine.online().guest_level == order, "the rules bring the order");
    engine.set_guest_level({});
    check(engine.online().guest_level.none() && engine.wanted_level_cap(2) == none, "taken back: own values");
    engine.set_guest_level(order);
    check(engine.wanted_level_cap(0) == none, "the host is never lowered, also far above the cap");
    check(engine.wanted_level_cap(1) == none, "a guest below the cap: own values");
    check(engine.wanted_level_cap(2) == lowered, "a guest above it");
    check(engine.wanted_level_cap(3) == none, "a slot nobody is in");
    check(engine.wanted_level_cap(-1) == none && engine.wanted_level_cap(4) == none, "no such slot");
    players[2].stats.level = 11;
    check(engine.wanted_level_cap(2) == none, "at the cap: own values");
    players[2].stats.level = 12;
    check(engine.wanted_level_cap(2) == lowered, "one above it: lowered");
    engine.set_guest_level({11, 10, 0, GuestLevel::gear_for_all});
    check(engine.wanted_level_cap(0) == none && engine.wanted_level_cap(1) == lowered && engine.wanted_level_cap(2) == lowered &&
              engine.wanted_level_cap(3) == none,
          "the item caps for every guest: everybody but the host");
    engine.set_guest_level({11, 10, 2, 0});
    check(engine.wanted_level_cap(0) == lowered && engine.wanted_level_cap(2) == none, "the host is the named slot, not slot 0");
    engine.set_guest_level({11, 10, GuestLevel::no_slot, 0});
    check(engine.wanted_level_cap(0) == lowered && engine.wanted_level_cap(2) == lowered, "the host is elsewhere: nobody is exempt");
    for (const GuestLevel bad : {GuestLevel{10, 11, 0, 0}, GuestLevel{1000, 10, 0, 0}, GuestLevel{10, 0, 0, 0}, GuestLevel{10, 10, 4, 0},
                                 GuestLevel{10, 10, 0, 2}, GuestLevel{0, 0, 0, 0}}) {
        check(!bad.valid(), "a damaged order is not valid");
        engine.set_guest_level(bad);
        check(engine.online().guest_level.none(), "and counts as none");
    }
    engine.set_guest_level(order);
    engine.set_online(OnlineRules{});
    check(engine.online().guest_level.none() && engine.wanted_level_cap(2) == none, "offline again: none");
}

// No table to compute from: a living player's numbers are never in one scale
// and his cap in the other.
void without_tables() {
    Engine engine{dw4::MountedResources{}};
    auto& sys = *engine.get<GameSystem>();
    auto& p = sys.players[0];
    p.joined = true;
    p.stats.ready = true;
    p.stats.level = 300;
    p.hp = 20000;
    p.max_hp = p.stats.real_max_hp = 54071;
    p.mp = 7;
    p.max_mp = p.stats.real_max_mp = 900;
    sys.set_level_cap(engine, 0, 33, 30);
    const auto own = sys.real_player(0);
    check(own.hp == 20000 && own.max_hp == 54071 && own.mp == 7 && own.max_mp == 900, "without tables the own HP and MP stay readable");
    p.hp = 0;
    sys.set_level_cap(engine, 0, 22, 20);
    check(p.hp == 0 && p.stats.level_cap == 22 && p.stats.grade_cap == 20 && sys.real_player(0).hp == 0, "defeated: only the numbers are stored");
}

// ---------------------------------------------------------------------------
// The second calculation
// ---------------------------------------------------------------------------
// The item tables, each column read once.
class Tables {
public:
    explicit Tables(const DatabaseManager& database) : db(database) {}
    int number(std::string_view table, int row, std::string_view column) {
        const auto& cells = column_of(table, column);
        return row >= 0 && row < int(cells.size()) ? cells[std::size_t(row)] : 0;
    }
    int rows(std::string_view table, std::string_view column) { return int(column_of(table, column).size()); }
    const std::string& text(std::string_view table, int row, std::string_view column) {
        auto& cells = texts_[std::string(table) + '/' + std::string(column)];
        const auto found = cells.find(row);
        return found != cells.end() ? found->second : cells[row] = db.text(table, row, column);
    }
    const DatabaseManager& db;

private:
    const std::vector<int>& column_of(std::string_view table, std::string_view column) {
        const auto key = std::string(table) + '/' + std::string(column);
        const auto found = columns_.find(key);
        if (found != columns_.end()) return found->second;
        auto& cells = columns_[key];
        for (int row = 0;; ++row) {
            const auto value = db.number(table, row, column);
            if (!value) break;
            cells.push_back(*value);
        }
        return cells;
    }
    std::map<std::string, std::vector<int>> columns_;
    std::map<std::string, std::map<int, std::string>> texts_;
};

constexpr int kNoWeapon = 276, kNoCore = 31, kNoBoard = 44, kNoChip = 185; // the tables' placeholders

// The line of a signature weapon (250-265): the one with its kind of model.
constexpr int kSignatureLine[16] = {0, 25, 50, 75, 100, 100, 125, 125, 150, 150, 175, 175, 200, 200, 200, 225};
// The light line of the same skill, for a line that starts too high.
int light_line(int line) { return line == 100 ? 0 : line == 125 ? 25 : line == 150 ? 50 : line == 225 ? 75 : -1; }

int rule_weapon(Tables& t, int record, int cap) {
    if (cap == 0 || record < 0 || record >= 266) return record; // (the start weapons ask for no skill)
    const int limit = GameSystem::skill_limit(cap);
    auto fits = [&](int r) { return t.number("weapon", r, "SKILLPOINT") <= limit; };
    if (fits(record)) return record;
    const int line = record < 250 ? record / 25 * 25 : kSignatureLine[record - 250];
    for (int r = record < 250 ? record : line + 24; r >= line; --r)
        if (fits(r)) return r;
    if (const int light = light_line(line); light >= 0)
        for (int r = light + 24; r >= light; --r)
            if (fits(r)) return r;
    return line == 175 ? 274 : 275; // Crush and Shot: the start weapon
}
int rule_armor(Tables& t, const char* table, int record, int rows, int special_line, int grade) {
    if (grade == 0 || t.number(table, record, "LVPOINT") <= grade) return record;
    const int line = special_line >= 0 ? special_line : record / rows * rows;
    for (int r = special_line >= 0 ? line + rows - 1 : record; r > line; --r)
        if (t.number(table, r, "LVPOINT") <= grade) return r;
    return line;
}
int rule_core(Tables& t, int record, int grade) {
    // Invincible and Talis of Order, Mythlandia, Rainbow Veil.
    const int special = record == 27 || record == 30 ? 0 : record == 28 ? 9 : record == 29 ? 18 : -1;
    return record < 0 || record >= kNoCore ? record : rule_armor(t, "armor1", record, 9, special, grade);
}
int rule_board(Tables& t, int record, int grade) {
    // Filter Board (42) needs level 1; Talis of Chaos (43).
    return record < 0 || record >= kNoBoard || record == 42 ? record : rule_armor(t, "armor2", record, 3, record == 43 ? 0 : -1, grade);
}
int rule_chip(Tables& t, int record, std::string_view column, int grade) {
    const int own = t.number("abChip", record, column);
    if (grade == 0) return own;
    const int step = grade < 47 ? 0 : grade < 88 ? 1 : grade < 128 ? 2 : grade < 198 ? 3 : 4;
    if (column == "HPDRAIN" || column == "MPDRAIN") return std::min(own, 4 + 2 * step);
    if (column == "CHIMEIRITSU" || column == "CHOHATURITSU") return std::min(own, 8 + 2 * step);
    return std::min(own, step == 0 ? 30 : step == 1 ? 120 : 240);
}

int grown(int level, bool health, int grow, int initial, int boost, int most) {
    // (upper level, origin, HP and MP base and slope, attribute base and slope)
    static constexpr int rows[][6] = {{5, 1, 0, 10, 0, 10},          {10, 5, 40, 20, 40, 9},         {20, 10, 140, 50, 85, 8},
                                      {30, 20, 640, 80, 165, 7},     {50, 30, 1440, 120, 235, 6},    {70, 50, 3840, 180, 355, 5},
                                      {110, 70, 7440, 260, 455, 4},  {150, 110, 17840, 180, 615, 3}, {230, 150, 25040, 120, 735, 2},
                                      {999, 230, 34640, 80, 895, 1}};
    const int* row = rows[0];
    for (const auto& r : rows) {
        row = r;
        if (level <= r[0]) break;
    }
    const int base = (level - row[1]) * (health ? row[3] : row[5]) + (health ? row[2] : row[4]);
    return std::min(base * grow / 100 + boost + initial, most);
}

// RECALCPLAYER as it was before the level sync: what the slot's level, skills,
// boosts, buffs and items give. The Mods count by the shop's grade when
// `chip_grade` is set.
Slot plain(Tables& t, Slot p, int chip_grade = 0) {
    auto& s = p.stats;
    const int form = s.species;
    const ItemDevice* weapon = p.device(p.power_socket[0]);
    const ItemDevice* core = p.device(p.main_slot[0]);
    const ItemDevice* board = p.device(p.sub_slot[0]);
    const std::size_t active = weapon && weapon->rank >= 1 && weapon->rank <= 5 ? std::size_t(weapon->rank) : 0;
    auto of_form = [&](const std::string& c) { return t.number("shinka", form, c); };
    auto of_weapon = [&](const char* c) { return weapon ? t.number("weapon", weapon->record, c) : 0; };
    auto of_core = [&](const char* c) { return core ? t.number("armor1", core->record, c) : 0; };
    auto of_board = [&](const char* c, bool value = false) {
        if (!board) return 0;
        const bool main = value && t.text("armor2", board->record, "SHUSEINOURYOKU") == c;
        return t.number("armor2", board->record, c) + (main ? board->value : 0);
    };
    auto of_mods = [&](const std::vector<int>& pocket, std::size_t count, const char* c) {
        int sum = 0;
        for (std::size_t i = 0; i < pocket.size() && i < count; ++i)
            if (const auto* d = p.device(pocket[i])) sum += rule_chip(t, d->record, c, chip_grade);
        return sum;
    };
    auto of_weapon_mods = [&](const char* c) { return of_mods(p.power_pocket, active, c); };
    auto of_core_mods = [&](const char* c) { return of_mods(p.main_pocket, 5, c); };
    auto base = [&](const char* ini, const char* grow, int boost) { return grown(s.level, false, of_form(grow), of_form(ini), boost, 9999); };
    auto limit = [](int v) { return std::clamp(v, 1, 9999); };
    const auto& up = p.upcnt;
    const auto& buff = p.updata;
    const auto& down = p.downdata;

    p.max_hp = std::min(grown(s.level, true, of_form("MHP_GROW"), of_form("MHP_INI"), up[0], 99999) + buff[6] + of_core("MAXHP") + of_board("MAXHP"), 99999);
    p.max_mp = std::min(grown(s.level, true, of_form("MMP_GROW"), of_form("MMP_INI"), up[1], 99999) + of_core("MAXMP") + of_board("MAXMP"), 99999);
    s.tsuyosa = limit(base("STR_INI", "STR_GROW", up[2]) + buff[4] - down[4] + of_weapon("TSUYOSA") + (weapon ? weapon->value : 0) +
                      of_weapon_mods("TSUYOSA") + of_board("TSUYOSA", true));
    s.mamori = limit(base("AC_INI", "AC_GROW", up[3]) + buff[5] - down[5] + of_core("MAMORI") + (core ? core->value : 0) + of_board("MAMORI", true));
    auto mind = [&](const char* ini, const char* grow, int boost, const char* c, bool board_value, int extra) {
        return limit(base(ini, grow, boost) + extra + of_weapon(c) + of_weapon_mods(c) + of_core(c) + of_core_mods(c) + of_board(c, board_value));
    };
    s.kashikosa = mind("INT_INI", "INT_GROW", up[4], "KASHIKOSA", true, 0);
    s.seishin = mind("MND_INI", "MND_GROW", up[5], "SEISHIN", false, 0);
    s.subayasa = mind("DEX_INI", "DEX_GROW", up[6], "SUBAYASA", true, buff[0] - down[0]);
    static const char* const resists[] = {"RES_FIRE", "RES_ICE", "RES_THUNDER", "RES_DARK"};
    for (std::size_t i = 0; i < 4; ++i)
        s.resist[i] = limit(of_form(resists[i]) + up[7 + i] + buff[7 + i] + of_core(resists[i]) + of_core_mods(resists[i]) + of_board(resists[i], true));
    p.wazalist.clear();
    for (int n = 1; n <= 6; ++n) {
        const auto tech = "TECH" + std::to_string(n);
        const int row = of_form(tech);
        const int points = s.skill[std::size_t(std::clamp(t.number("pcTech", row, "SKILL"), 0, 8))];
        if (of_form(tech + "_LEVEL") > s.level) continue;
        for (int rank = 4; rank >= 0; --rank)
            if (of_form(tech + "_SKILL" + std::to_string(rank + 1)) <= points) {
                p.wazalist.push_back(row + rank);
                break;
            }
    }
    s.next_exp = s.level >= 999 ? 0 : (s.level + 140) * s.level * s.level + s.level * 200;
    s.attack_delay = std::min(down[6] + of_weapon("DELAY"), 70);
    s.meichuritsu = of_weapon("MEICHURITSU");
    s.chimeiritsu = std::max(buff[1] - down[1] + of_weapon("CHIMEIRITSU") + of_weapon_mods("CHIMEIRITSU"), 1);
    s.mahiritsu = of_weapon("MAHIRITSU");
    s.kaihiritsu = std::max(buff[3] - down[3] + of_core_mods("CHOHATURITSU"), 1);
    s.bougyoritsu = of_core("BOUGYORITSU");
    s.mahiteikou = std::max(buff[2] - down[2] + of_core("MAHITEIKOU"), 1);
    s.dokuteikou = of_core("DOKUTEIKOU");
    s.bit_rate = of_board("BITRITSU");
    s.exp_rate = of_board("EXPRITSU");
    s.luck_rate = of_board("LUCKRITSU");
    s.attack_zokusei = -1;
    static const char* const elements[] = {"fire", "ice", "thunder", "dark"};
    for (std::size_t i = 0; i < active && s.attack_zokusei < 0; ++i)
        if (const auto* d = p.device(p.power_pocket[i]))
            for (int e = 0; e < 4; ++e)
                if (t.text("abChip", d->record, "ZOKUSEI") == elements[e]) s.attack_zokusei = e;
    s.hp_drain = of_weapon_mods("HPDRAIN");
    s.mp_drain = of_weapon_mods("MPDRAIN");
    s.weapon_record = weapon ? weapon->record : 0;
    s.weapon_skill_no = weapon ? of_weapon("SKILL") : 0;
    p.weapons = {};
    for (std::size_t i = 0; i < 3; ++i)
        if (const auto* d = p.device(p.power_socket[i])) p.weapons[i] = t.text("weapon", d->record, "MODEL");
    s.weapon_model = p.weapons[0];
    p.real_wazalist = p.wazalist;
    s.real_max_hp = p.max_hp;
    s.real_max_mp = p.max_mp;
    return p;
}

// The rule: the slot as it plays with a cap.
Slot expected(Tables& t, const Slot& own, int cap, int grade) {
    Slot out = plain(t, own);
    if (cap == 0) return out;
    Slot low = own;
    low.stats.level = std::min(own.stats.level, cap);
    for (int& boost : low.upcnt) boost = std::min(boost, cap);
    auto worn = [&](int index, int record) {
        auto& d = low.devices[std::size_t(index)];
        d.record = record;
        d.value = std::min(d.value, cap + 1);
    };
    if (const auto* d = own.device(own.power_socket[0])) worn(own.power_socket[0], rule_weapon(t, d->record, cap));
    if (const auto* d = own.device(own.main_slot[0])) worn(own.main_slot[0], rule_core(t, d->record, grade));
    if (const auto* d = own.device(own.sub_slot[0])) worn(own.sub_slot[0], rule_board(t, d->record, grade));
    low = plain(t, low, grade);
    auto& o = out.stats;
    const auto& l = low.stats;
    // Never above the own value, but defence and spirit as the cap gives them.
    out.max_hp = std::min(out.max_hp, low.max_hp);
    out.max_mp = std::min(out.max_mp, low.max_mp);
    o.tsuyosa = std::min(o.tsuyosa, l.tsuyosa);
    o.kashikosa = std::min(o.kashikosa, l.kashikosa);
    o.subayasa = std::min(o.subayasa, l.subayasa);
    for (std::size_t i = 0; i < 4; ++i) o.resist[i] = std::min(o.resist[i], l.resist[i]);
    o.mamori = l.mamori;
    o.seishin = l.seishin;
    // (Attack speed, accuracy, element, the weapon and the Board's EXP, Bits
    // and luck stay the own ones.)
    o.chimeiritsu = l.chimeiritsu;
    o.mahiritsu = l.mahiritsu;
    o.kaihiritsu = l.kaihiritsu;
    o.bougyoritsu = l.bougyoritsu;
    o.mahiteikou = l.mahiteikou;
    o.dokuteikou = l.dokuteikou;
    o.hp_drain = l.hp_drain;
    o.mp_drain = l.mp_drain;
    // The techniques he has, each at the rank of the lowered skill, at least
    // the first.
    const int form = own.stats.species;
    for (int& row : out.wazalist)
        for (int n = 1; n <= 6; ++n) {
            const auto tech = "TECH" + std::to_string(n);
            const int first = t.number("shinka", form, tech);
            if (row < first || row > first + 4) continue;
            const int skill = own.stats.skill[std::size_t(std::clamp(t.number("pcTech", first, "SKILL"), 0, 8))];
            const int points = std::min(skill, GameSystem::skill_limit(cap));
            int rank = 4;
            while (rank > 0 && t.number("shinka", form, tech + "_SKILL" + std::to_string(rank + 1)) > points) --rank;
            row = first + rank;
            break;
        }
    return out;
}

using Facts = std::vector<std::pair<std::string, std::int64_t>>;
void list(Facts& out, const std::string& name, std::span<const int> values) {
    out.emplace_back(name + " count", std::int64_t(values.size()));
    for (std::size_t i = 0; i < values.size(); ++i) out.emplace_back(name + " " + str(std::int64_t(i)), values[i]);
}
// Everything RECALCPLAYER computes.
Facts fight_values(const Slot& p) {
    const auto& s = p.stats;
    Facts out{{"max HP", p.max_hp},
              {"max MP", p.max_mp},
              {"own max HP", s.real_max_hp},
              {"own max MP", s.real_max_mp},
              {"strength", s.tsuyosa},
              {"defence", s.mamori},
              {"wisdom", s.kashikosa},
              {"spirit", s.seishin},
              {"speed", s.subayasa},
              {"accuracy", s.meichuritsu},
              {"critical", s.chimeiritsu},
              {"stun", s.mahiritsu},
              {"delay", s.attack_delay},
              {"element", s.attack_zokusei},
              {"evasion", s.kaihiritsu},
              {"block", s.bougyoritsu},
              {"stun resistance", s.mahiteikou},
              {"poison resistance", s.dokuteikou},
              {"next EXP", s.next_exp},
              {"EXP rate", s.exp_rate},
              {"Bits rate", s.bit_rate},
              {"luck rate", s.luck_rate},
              {"HP drain", s.hp_drain},
              {"MP drain", s.mp_drain},
              {"weapon record", s.weapon_record},
              {"weapon skill", s.weapon_skill_no}};
    list(out, "resistance", s.resist);
    list(out, "technique", p.wazalist);
    list(out, "own technique", p.real_wazalist);
    return out;
}
// Everything no cap may touch.
Facts own_things(const Slot& p) {
    const auto& s = p.stats;
    Facts out{{"level", s.level}, {"EXP", s.exp}, {"species", s.species}, {"Bits", p.bits}, {"X-Data", p.xdata}, {"bank", p.bank_bits}};
    list(out, "skill", s.skill);
    list(out, "boost", p.upcnt);
    std::vector<int> words;
    for (const auto& d : p.devices) words.push_back(int(d.pack()));
    list(out, "device", words);
    list(out, "socket", p.power_socket);
    list(out, "weapon pocket", p.power_pocket);
    list(out, "Core", p.main_slot);
    list(out, "Core pocket", p.main_pocket);
    list(out, "Board", p.sub_slot);
    list(out, "form level", p.base_level);
    list(out, "form EXP", p.base_exp);
    const auto f = std::size_t(std::clamp(s.species, 0, 15));
    list(out, "form skill", p.base_skill[f]);
    list(out, "form boost", p.base_upcnt[f]);
    return out;
}
std::string difference(const Facts& is, const Facts& wanted) {
    for (std::size_t i = 0; i < is.size() && i < wanted.size(); ++i)
        if (is[i] != wanted[i]) return is[i].first + " " + str(is[i].second) + ", not " + wanted[i].first + " " + str(wanted[i].second);
    return is.size() == wanted.size() ? std::string() : std::string("another number of values");
}

// ---------------------------------------------------------------------------
// Characters
// ---------------------------------------------------------------------------
struct Build {
    int form = 6, level = 1;
    int weapon = 199, weapon_plus = 0, core = -1, core_plus = 0, board = -1, board_plus = 0; // -1: none
    std::vector<int> weapon_mods, core_mods;
    int rank = -1; // open Mod slots of the weapon, -1: as many as Mods
    std::array<int, 11> boosts{};
    std::array<int, 9> skills{};
    Build() { skills.fill(-1); } // -1: the limit of the level
};
Build with_boosts(Build b, int each) {
    b.boosts.fill(each);
    return b;
}
std::string named(const Build& b) {
    return "form " + str(b.form) + " level " + str(b.level) + " weapon " + str(b.weapon) + "+" + str(b.weapon_plus) + " Core " + str(b.core) + "+" +
           str(b.core_plus) + " Board " + str(b.board) + "+" + str(b.board_plus);
}
std::string capped(int cap, int grade) { return " at " + str(cap) + "/" + str(grade); }

// The slot of that character before its first calculation (0 HP: it fills up).
// The model of the stage stays Agumon's; the form only counts in the values.
Slot slot_of(const Build& b) {
    Slot p;
    p.joined = true;
    p.digimon = "p_agumon";
    auto& s = p.stats;
    s.ready = true;
    s.species = b.form;
    s.level = b.level;
    s.exp = GameSystem::level_start_exp(b.level);
    for (std::size_t i = 0; i < 9; ++i) s.skill[i] = b.skills[i] < 0 ? GameSystem::skill_limit(b.level) : b.skills[i];
    p.upcnt = b.boosts;
    const auto f = std::size_t(b.form);
    p.base_isuse[b.form] = 1;
    p.base_level[f] = s.level;
    p.base_exp[f] = s.exp;
    p.base_skill[f] = s.skill;
    p.base_upcnt[f] = p.upcnt;
    auto add = [&](int type, int record, int rank, int value) {
        p.devices.push_back(ItemDevice{type, record, true, rank, value});
        return int(p.devices.size()) - 1;
    };
    if (b.weapon >= 0) p.power_socket[0] = add(0, b.weapon, b.rank < 0 ? int(b.weapon_mods.size()) : b.rank, b.weapon_plus);
    if (b.core >= 0) p.main_slot[0] = add(1, b.core, int(b.core_mods.size()), b.core_plus);
    if (b.board >= 0) p.sub_slot[0] = add(2, b.board, 0, b.board_plus);
    for (std::size_t i = 0; i < b.weapon_mods.size(); ++i) p.power_pocket[i] = add(3, b.weapon_mods[i], 0, 0);
    for (std::size_t i = 0; i < b.core_mods.size(); ++i) p.main_pocket[i] = add(3, b.core_mods[i], 0, 0);
    p.hp = p.mp = 0;
    p.bits = 1234567;
    p.xdata = 42;
    return p;
}

struct Rig {
    std::unique_ptr<Engine> engine;
    std::unique_ptr<Tables> tables;
    Slot keep; // the stage's own player 1, back in the slot before each step
    GameSystem& sys() { return *engine->get<GameSystem>(); }
    ModelCtrlManager& models() { return *engine->get<ModelCtrlManager>(); }
    Slot& p() { return sys().players[0]; }
    void step() {
        std::array<PadSample, 4> pads{};
        pads[0].connected = true;
        engine->step(pads);
        if (!engine->held()) engine->traverse_scene();
    }
    // The slot becomes that character with full HP and MP, without a cap.
    void play(const Build& b) {
        p() = slot_of(b);
        sys().recalc_player(*engine, 0);
    }
    void cap(int level, int grade) { sys().set_level_cap(*engine, 0, level, grade); }
    // The stage's own player again, and a few steps for what was posted.
    void rest(int steps = 2) {
        p() = keep;
        if (auto* model = models().find(keep.digimon, 0)) {
            model->max_hp = keep.max_hp;
            model->hp = keep.hp;
        }
        for (int i = 0; i < steps; ++i) step();
        keep = p();
    }
    std::vector<std::pair<int, int>> technique_events() {
        std::vector<std::pair<int, int>> out;
        for (const auto& event : engine->take_port_events())
            if (event.kind == PortEvent::Kind::technique) out.emplace_back(event.value, event.extra);
        return out;
    }
};

Rig start(const std::filesystem::path& data, const std::string& stage) {
    Rig rig;
    rig.engine = std::make_unique<Engine>(data);
    auto& engine = *rig.engine;
    const auto cards = std::filesystem::temp_directory_path() / "dw4_level_sync_tests";
    std::filesystem::create_directories(cards);
    engine.set_card_root(cards);
    CardSetting none;
    none.mode = CardSetting::Mode::none;
    engine.set_card_setting(0, none);
    engine.set_card_setting(1, none);
    engine.cheats() = Cheats{};
    engine.cheats().fast_loading = true;
    engine.cheats().god = true; // (the stage's monsters do not disturb)
    auto& sys = rig.sys();
    sys.direct_start = true;
    sys.players[0].digimon = "p_agumon";
    for (std::size_t s = 0; s < 4; ++s) sys.players[s].joined = s == 0;
    sys.ninzu = 1;
    engine.request_stage(stage);
    bool up = false;
    for (int i = 0; i < 6000 && !up; ++i) {
        rig.step();
        const auto* self = rig.models().player(0);
        up = !engine.loading() && engine.stage_active() && self && self->generated;
    }
    check(up, stage + ": the player is up");
    for (int i = 0; i < 240; ++i) rig.step(); // (the stage's start demo)
    rig.keep = rig.p();
    rig.tables = std::make_unique<Tables>(*engine.get<DatabaseManager>());
    return rig;
}

// ---------------------------------------------------------------------------
// The reference cells
// ---------------------------------------------------------------------------
struct Cell {
    int cap, grade, strength, defence, hp, wisdom, spirit, speed, weapon, core, board;
};
void cells(Rig& rig, const Build& b, std::span<const Cell> wanted) {
    const auto& db = *rig.engine->get<DatabaseManager>();
    for (const auto& c : wanted) {
        rig.play(b);
        rig.cap(c.cap, c.grade);
        const auto& p = rig.p();
        const auto& s = p.stats;
        const int weapon = played_weapon(db, *p.device(p.power_socket[0]), c.cap).record;
        const int core = played_core(db, *p.device(p.main_slot[0]), c.cap, c.grade).record;
        const int board = played_board(db, *p.device(p.sub_slot[0]), c.cap, c.grade).record;
        const Facts is{{"strength", s.tsuyosa}, {"defence", s.mamori}, {"HP", p.max_hp}, {"wisdom", s.kashikosa}, {"spirit", s.seishin},
                       {"speed", s.subayasa},   {"weapon", weapon},    {"Core", core},   {"Board", board}};
        const Facts cell{{"strength", c.strength}, {"defence", c.defence}, {"HP", c.hp},     {"wisdom", c.wisdom}, {"spirit", c.spirit},
                         {"speed", c.speed},       {"weapon", c.weapon},   {"Core", c.core}, {"Board", c.board}};
        const auto wrong = difference(is, cell);
        check(wrong.empty(), "cell " + named(b) + capped(c.cap, c.grade) + ": " + wrong);
        check(p.hp == p.max_hp && p.mp == p.max_mp, "cell " + named(b) + capped(c.cap, c.grade) + ": full stays full");
    }
}
void reference(Rig& rig) {
    Build a;
    a.level = 999;
    a.core = 8;
    a.board = 26;
    a.weapon_plus = a.core_plus = a.board_plus = 500;
    a.weapon_mods.assign(5, 59); // (the strength Mod, γ+480)
    a = with_boosts(a, 500);
    static constexpr Cell first[] = {{0, 0, 9999, 6250, 99999, 1420, 1596, 5307, 199, 8, 26},
                                     {10, 10, 792, 274, 482, 130, 148, 282, 175, 0, 24},
                                     {11, 10, 805, 285, 548, 139, 158, 292, 175, 0, 24}};
    cells(rig, a, first);
    auto b = with_boosts(a, 100);
    b.level = 300;
    b.weapon_plus = b.core_plus = b.board_plus = 150;
    b.weapon_mods.assign(3, 59);
    static constexpr Cell second[] = {{0, 0, 9999, 4731, 54071, 321, 427, 4069, 199, 8, 26},
                                      {30, 30, 1269, 614, 2242, 300, 333, 501, 179, 1, 24},
                                      {33, 30, 1301, 640, 2713, 321, 356, 525, 179, 1, 24},
                                      {55, 50, 2351, 1076, 6617, 321, 518, 706, 184, 2, 24},
                                      {63, 58, 2546, 1136, 8497, 321, 570, 765, 185, 2, 24}};
    cells(rig, b, second);
    auto c = with_boosts(a, 4000);
    c.weapon_plus = c.core_plus = c.board_plus = 1000;
    static constexpr Cell third[] = {{110, 100, 6504, 2775, 24105, 270, 341, 1957, 194, 5, 25}};
    cells(rig, c, third);
    Build d;
    d.form = 0;
    d.level = 115;
    d.weapon = 195;
    d.core = 6;
    d.board = 26;
    d.weapon_mods.assign(3, 55);
    static constexpr Cell fourth[] = {{0, 0, 7871, 2948, 23456, 1, 1, 3319, 195, 6, 26}, {20, 20, 877, 325, 998, 1, 190, 317, 177, 0, 24}};
    cells(rig, d, fourth);
    // Level 1 with a found start weapon, the item caps for every guest. (Core
    // and Board are the ones a form of level 1 can wear, without a +.)
    Build e;
    e.weapon = 274;
    e.weapon_plus = 666;
    e.weapon_mods.assign(5, 59);
    e.core = 0;
    e.board = 24;
    static constexpr Cell fifth[] = {{5, 5, 395, 160, 290, 40, 50, 195, 274, 0, 24}};
    cells(rig, e, fifth);
}

// The strongest items a player can have on: the equipment window takes one Mod
// of a kind per list (the cells above with five are arithmetic alone).
Build veteran(int form) {
    Build b;
    b.form = form;
    b.level = 999;
    b.weapon = 149;
    b.core = 8;
    b.board = 26;
    b.weapon_plus = b.core_plus = b.board_plus = 500;
    b.weapon_mods = {59};
    b.skills.fill(9876);
    return with_boosts(b, 500);
}

void forms(Rig& rig) {
    auto& t = *rig.tables;
    static constexpr std::pair<int, Cell> wanted[] = {
        {0, {33, 30, 1160, 615, 2473, 332, 311, 516, 129, 1, 24}},  // Agumon
        {1, {33, 30, 1100, 615, 2093, 393, 280, 546, 129, 1, 24}},  // Veemon
        {4, {33, 30, 1145, 640, 2313, 443, 321, 601, 129, 1, 24}},  // WereGarurumon
        {6, {33, 30, 1215, 640, 2713, 373, 356, 566, 129, 1, 24}},  // WarGreymon
        {10, {33, 30, 1110, 670, 2113, 478, 391, 531, 129, 1, 24}}, // BlackWarGreymon
        {15, {33, 30, 1261, 665, 2913, 418, 401, 611, 129, 1, 24}}, // Susanomon
    };
    for (const auto& [form, cell] : wanted) cells(rig, veteran(form), std::span(&cell, 1));
    // No form stands out: strength at most 1.15 times the four rookies' mean.
    for (const auto& [cap, grade] : {std::pair{11, 10}, std::pair{33, 30}, std::pair{55, 50}, std::pair{110, 100}}) {
        std::array<int, 16> strength{};
        for (int form = 0; form < 16; ++form) {
            rig.play(veteran(form));
            rig.cap(cap, grade);
            strength[std::size_t(form)] = rig.p().stats.tsuyosa;
        }
        const int rookies = strength[0] + strength[1] + strength[2] + strength[3];
        for (int form = 0; form < 16; ++form)
            check(strength[std::size_t(form)] * 400 <= rookies * 115,
                  "form " + str(form) + capped(cap, grade) + ": strength " + str(strength[std::size_t(form)]) + ", four rookies " + str(rookies));
    }
    // The own signature weapon: strength, critical and stun chance of the grade
    // that counts, attack speed and accuracy of the weapon he sees.
    for (int form = 0; form < 16; ++form) {
        int own = -1;
        for (int r = 250; r < 266; ++r)
            if (t.number("weapon", r, "SOUBI") >> form & 1) own = r;
        check(own >= 0, "form " + str(form) + " has a signature weapon");
        auto b = veteran(form);
        b.weapon = own;
        b.weapon_mods.clear();
        const auto measure = [&] {
            rig.play(b);
            rig.cap(33, 30);
            return rig.p().stats;
        };
        const auto s = measure();
        const int row = rule_weapon(t, own, 33);
        b.weapon = row;
        const auto low = measure(); // (the same guest with that grade in his hand)
        const auto at = "form " + str(form) + " with signature weapon " + str(own) + ", played as " + str(row);
        check(row < 250 && s.tsuyosa == low.tsuyosa && low.tsuyosa < 9999, at + ": strength " + str(s.tsuyosa) + ", not " + str(low.tsuyosa));
        check(s.chimeiritsu == t.number("weapon", row, "CHIMEIRITSU") && s.chimeiritsu < t.number("weapon", own, "CHIMEIRITSU"), at + ": the critical chance");
        check(s.mahiritsu == t.number("weapon", row, "MAHIRITSU") && s.mahiritsu < t.number("weapon", own, "MAHIRITSU"), at + ": the stun chance");
        check(s.attack_delay == t.number("weapon", own, "DELAY") && s.meichuritsu == t.number("weapon", own, "MEICHURITSU"),
              at + ": attack speed and accuracy");
        check(s.weapon_record == own && s.weapon_model == t.text("weapon", own, "MODEL"), at + ": the look");
    }
    rig.rest();
}

// ---------------------------------------------------------------------------
// 1,000 characters
// ---------------------------------------------------------------------------
Build random_build(std::mt19937& rng, int index) {
    auto below = [&](int n) { return int(rng() % unsigned(n)); };
    Build b;
    b.form = index % 16;
    b.level = 2 + below(998);
    // Every line and the weapons outside them in turn, any grade.
    b.weapon = index % 12 < 10 ? index % 12 * 25 + below(25) : 250 + below(26);
    b.weapon_plus = below(3) ? below(1001) : 0;
    if (index % 9) b.core = index % 5 ? below(27) : 27 + below(4);
    if (index % 7) b.board = below(kNoBoard);
    b.core_plus = below(2) ? below(1001) : 0;
    b.board_plus = below(2) ? below(1001) : 0;
    for (int i = below(6); i > 0; --i) b.weapon_mods.push_back(below(kNoChip));
    for (int i = below(6); i > 0; --i) b.core_mods.push_back(below(kNoChip));
    b.rank = below(6);
    for (int& boost : b.boosts) boost = below(2) ? below(4001) : 0;
    for (int& skill : b.skills) skill = 1 + below(GameSystem::skill_limit(b.level));
    return b;
}
std::pair<int, int> cap_number(std::mt19937& rng, int n) {
    const int cap = 1 + n % 998 * 397 % 998; // (every cap from 1 to 998 in turn)
    if (n % 3 == 0) return {cap, cap};                        // no margin
    if (n % 3 == 1) return {cap, std::max(1, cap * 10 / 11)}; // about the margin of 10 percent
    return {cap, 1 + int(rng() % unsigned(cap))};
}

void values(Rig& rig) {
    auto& t = *rig.tables;
    std::mt19937 rng(1);
    int n = 0, above_defence = 0, above_spirit = 0;
    for (int i = 0; i < 1000; ++i) {
        const auto b = random_build(rng, i);
        rig.play(b);
        auto& p = rig.p();
        if (i % 3 == 0) { // (some with Power Ups and Downs on them)
            for (std::size_t k = 0; k < 7; ++k) p.updata[k] = int(rng() % 60);
            for (std::size_t k = 0; k < 7; ++k) p.downdata[k] = int(rng() % 30);
            rig.sys().recalc_player(*rig.engine, 0);
            p.hp = p.max_hp;
        }
        const Slot own = p;
        auto wrong = difference(fight_values(own), fight_values(plain(t, own)));
        check(wrong.empty(), "without a cap, " + named(b) + ": " + wrong);
        check(own.stats.weapon_model == own.weapons[0] && own.weapons == plain(t, own).weapons, "without a cap, " + named(b) + ": the weapon models");
        for (int k = 0; k < 8; ++k) {
            const auto [cap, grade] = cap_number(rng, n++);
            const auto at = named(b) + capped(cap, grade);
            rig.cap(cap, grade);
            wrong = difference(fight_values(p), fight_values(expected(t, own, cap, grade)));
            check(wrong.empty(), at + ": " + wrong);
            wrong = difference(own_things(p), own_things(own));
            check(wrong.empty(), at + ", the player's own: " + wrong);
            check(p.weapons == own.weapons && p.stats.weapon_model == own.stats.weapon_model, at + ": the look of the weapon");
            check(p.stats.level_cap == cap && p.stats.grade_cap == grade, at + ": the scale is stored");
            check(p.hp == p.max_hp && p.mp == p.max_mp, at + ": full stays full");
            // The same once more, straight from the rule's words.
            const auto &s = p.stats, &r = own.stats;
            check(s.tsuyosa <= r.tsuyosa && s.kashikosa <= r.kashikosa && s.subayasa <= r.subayasa && p.max_hp <= own.max_hp && p.max_mp <= own.max_mp,
                  at + ": strength, wisdom, speed, HP and MP never above the own");
            for (std::size_t e = 0; e < 4; ++e) check(s.resist[e] <= r.resist[e] && s.resist[e] >= 1, at + ": the resistances");
            check(s.tsuyosa >= 1 && s.mamori >= 1 && s.kashikosa >= 1 && s.seishin >= 1 && s.subayasa >= 1 && p.max_hp >= 1 && p.max_mp >= 1,
                  at + ": nothing below 1");
            auto takes = [&](const char* column) { return b.board >= 0 && t.number("armor2", b.board, column) < 0; };
            check(s.mamori <= r.mamori || takes("MAMORI"), at + ": defence above the own only where the Board takes from it");
            check(s.seishin <= r.seishin || takes("SEISHIN"), at + ": spirit above the own only where the Board takes from it");
            above_defence += s.mamori > r.mamori;
            above_spirit += s.seishin > r.seishin;
            check(p.wazalist.size() == own.wazalist.size(), at + ": the same number of techniques");
            for (std::size_t w = 0; w < p.wazalist.size(); ++w)
                check(p.wazalist[w] / 5 == own.wazalist[w] / 5 && p.wazalist[w] <= own.wazalist[w], at + ": the same techniques, no rank higher");
        }
        rig.cap(0, 0);
        wrong = difference(fight_values(p), fight_values(own));
        check(wrong.empty(), named(b) + ", own values again: " + wrong);
        check(p.hp == own.hp && p.mp == own.mp && p.stats.level_cap == 0 && p.stats.grade_cap == 0, named(b) + ": as before");
        if (i % 100 == 99) rig.rest();
    }
    rig.rest();
    check(above_defence > 0 && above_spirit > 0, "Boards that take from defence and from spirit were among them");
    std::cout << "  " << n << " caps on 1,000 characters; defence above the own " << above_defence << " times, spirit " << above_spirit << '\n';
}

// (Not the Boards: their penalties grow with the grade.)
void stronger(Rig& rig) {
    std::mt19937 rng(3);
    int compared = 0;
    for (int i = 0; i < 300; ++i) {
        const auto b = random_build(rng, i);
        const auto numbers = cap_number(rng, i);
        auto measure = [&](const Build& build) {
            rig.play(build);
            rig.cap(numbers.first, numbers.second);
            return std::array<int, 3>{rig.p().stats.tsuyosa, rig.p().stats.mamori, rig.p().max_hp};
        };
        const auto base = measure(b);
        std::vector<std::pair<std::string, Build>> better;
        Build more = b;
        more.weapon_plus = std::min(1000, more.weapon_plus + 1 + int(rng() % 400));
        more.core_plus = std::min(1000, more.core_plus + 1 + int(rng() % 400));
        better.emplace_back("more +N", more);
        more = b;
        for (int& boost : more.boosts) boost += int(rng() % 500);
        better.emplace_back("more boost", more);
        more = b;
        if (b.weapon < 250 && b.weapon % 25 < 24) {
            ++more.weapon;
            better.emplace_back("a higher weapon grade", more);
        }
        more = b;
        if (b.core >= 0 && b.core < 27 && b.core % 9 < 8) {
            ++more.core;
            better.emplace_back("a higher Core grade", more);
        }
        for (const auto& [what, build] : better) {
            const auto now = measure(build);
            for (std::size_t k = 0; k < 3; ++k)
                check(now[k] >= base[k], what + " makes him weaker: " + named(b) + capped(numbers.first, numbers.second) + ", " + str(base[k]) + " to " +
                                             str(now[k]));
            ++compared;
        }
        if (i % 100 == 99) rig.rest();
    }
    rig.rest();
    std::cout << "  " << compared << " stronger guests\n";
}

// ---------------------------------------------------------------------------
// The tables
// ---------------------------------------------------------------------------
void items(Rig& rig) {
    auto& t = *rig.tables;
    const auto& db = *rig.engine->get<DatabaseManager>();
    static_assert(kWeaponLineRows == 25 && kCoreFamilyRows == 9 && kBoardFamilyRows == 3);
    check(t.rows("weapon", "SKILLPOINT") == 277 && t.rows("armor1", "LVPOINT") == 32 && t.rows("armor2", "LVPOINT") == 45 && t.rows("abChip", "TSUYOSA") == 186,
          "the tables' sizes");
    for (int line = 0; line < 250; line += 25)
        for (int r = line; r < line + 25; ++r) {
            for (const char* column : {"SKILL", "SOUBI", "DELAY", "MEICHURITSU"})
                check(t.number("weapon", r, column) == t.number("weapon", line, column), std::string("one ") + column + " in weapon line " + str(line));
            if (r > line)
                check(t.number("weapon", r, "SKILLPOINT") > t.number("weapon", r - 1, "SKILLPOINT") &&
                          t.number("weapon", r, "TSUYOSA") > t.number("weapon", r - 1, "TSUYOSA"),
                      "weapon line " + str(line) + " rises");
        }
    static constexpr int core_steps[] = {1, 22, 37, 61, 78, 93, 113, 138, 168}, board_steps[] = {1, 61, 113};
    for (int r = 0; r < 27; ++r) check(t.number("armor1", r, "LVPOINT") == core_steps[r % 9], "the Cores' levels, record " + str(r));
    for (int r = 0; r < 42; ++r) check(t.number("armor2", r, "LVPOINT") == board_steps[r % 3], "the Boards' levels, record " + str(r));
    for (int r = 250; r < 266; ++r) {
        const int line = kSignatureLine[r - 250];
        const auto kind = db.text("weapon", r, "MODEL"), first = db.text("weapon", line, "MODEL");
        check(kind.size() > 2 && first.size() > 2 && kind.substr(0, kind.size() - 2) == first.substr(0, first.size() - 2) &&
                  t.number("weapon", r, "SKILL") == t.number("weapon", line, "SKILL"),
              "signature weapon " + str(r) + " belongs to the line of its model");
    }
    // Every item at every level.
    for (int cap = 1; cap <= 999; ++cap) {
        for (int r = 0; r < kNoWeapon; ++r) {
            if (cap > 200 && (r + cap) % 9) continue; // (up there hardly anything is lowered)
            const auto played = played_weapon(db, ItemDevice{0, r, true, 3, 700, true}, cap);
            const int wanted = rule_weapon(t, r, cap);
            check(played.record == wanted, "weapon " + str(r) + " at " + str(cap) + ": " + str(played.record) + ", not " + str(wanted));
            check(played.value == std::min(700, cap + 1) && played.type == 0 && played.rank == 3 && played.flag, "its +N, the rest as it is");
        }
        for (int r = 0; r < kNoCore; ++r) {
            const auto played = played_core(db, ItemDevice{1, r, true, 2, 700}, 999, cap);
            check(played.record == rule_core(t, r, cap) && played.value == 700 && played.rank == 2, "Core " + str(r) + " at " + str(cap));
        }
        for (int r = 0; r < kNoBoard; ++r) {
            const auto played = played_board(db, ItemDevice{2, r, true, 0, 700}, cap, cap);
            check(played.record == rule_board(t, r, cap) && played.value == std::min(700, cap + 1), "Board " + str(r) + " at " + str(cap));
        }
    }
    // Outside the lines and without a cap: the item as it is.
    auto same = [](const ItemDevice& a, const ItemDevice& b) { return a.pack() == b.pack(); };
    for (const int r : {kNoWeapon, 900}) check(same(played_weapon(db, {0, r, false, 2, 700}, 5), {0, r, false, 2, 700}), "weapon " + str(r) + " stays");
    for (const int r : {kNoCore, 900}) check(same(played_core(db, {1, r, false, 2, 700}, 5, 5), {1, r, false, 2, 700}), "Core " + str(r) + " stays");
    for (const int r : {kNoBoard, 900}) check(same(played_board(db, {2, r, false, 0, 700}, 5, 5), {2, r, false, 0, 700}), "Board " + str(r) + " stays");
    check(same(played_weapon(db, {0, 199, true, 5, 1000}, 0), {0, 199, true, 5, 1000}) &&
              same(played_core(db, {1, 8, true, 5, 1000}, 0, 0), {1, 8, true, 5, 1000}) &&
              same(played_board(db, {2, 26, true, 0, 1000}, 0, 0), {2, 26, true, 0, 1000}),
          "cap 0: the own items");
}

constexpr const char* kChipColumns[] = {"TSUYOSA",     "KASHIKOSA", "SEISHIN", "SUBAYASA", "RES_FIRE",    "RES_ICE",
                                        "RES_THUNDER", "RES_DARK",  "HPDRAIN", "MPDRAIN",  "CHIMEIRITSU", "CHOHATURITSU"};
void mods(Rig& rig) {
    auto& t = *rig.tables;
    const auto& db = *rig.engine->get<DatabaseManager>();
    for (const int grade : {0, 1, 30, 46, 47, 60, 87, 88, 110, 127, 128, 197, 198, 999})
        for (int r = 0; r <= kNoChip; ++r)
            for (const char* column : kChipColumns) {
                const int wanted = r == kNoChip ? t.number("abChip", r, column) : rule_chip(t, r, column, grade);
                check(played_chip(db, r, column, grade) == wanted, "Mod " + str(r) + " " + column + " at " + str(grade));
            }
    check(played_chip(db, 5000, "TSUYOSA", 10) == 0, "an unknown Mod gives nothing");
}

// The steps 1, 47, 88, 128, 198 are the shop's: at every level the best Mod it
// sells is the most a Mod counts.
void shop(Rig& rig) {
    auto& t = *rig.tables;
    const auto& db = *rig.engine->get<DatabaseManager>();
    check(t.rows("shopChip", "00") == 30, "stagml13 has the Mod shop's stock, " + str(t.rows("shopChip", "00")) + " lines");
    static constexpr int row_ends[] = {9,  16, 21,  26,  31,  36,  41,  46,  51,  60,  67,  72,  77,  82, 87,
                                       92, 97, 102, 107, 112, 117, 127, 137, 147, 157, 167, 177, 187, 197};
    std::vector<int> changes, before;
    for (int level = 1; level <= 250; ++level) {
        int row = 0;
        while (row < 29 && level > row_ends[row]) ++row;
        std::vector<int> best;
        for (const char* column : kChipColumns) {
            int most = 0;
            for (int line = 0; line < 36; ++line) {
                const std::string name{char('0' + line / 10), char('0' + line % 10)};
                if (const int sold = t.number("shopChip", row, name); sold >= 0 && sold < kNoChip) most = std::max(most, t.number("abChip", sold, column));
            }
            best.push_back(most);
            for (int r = 0; r < kNoChip; ++r)
                check(played_chip(db, r, column, level) == std::min(most, t.number("abChip", r, column)),
                      "Mod " + str(r) + " " + column + " at level " + str(level) + " against the shop's best, " + str(most));
        }
        if (best != before) changes.push_back(level);
        before = best;
    }
    check(changes == std::vector<int>{1, 47, 88, 128, 198}, "the shop's steps");
}

// ---------------------------------------------------------------------------
// Skill, techniques, their events
// ---------------------------------------------------------------------------
constexpr int kBlow = 10000, kTechnique = 40000; // bullet kinds (a technique's: + its first row)

void fight_skill(Rig& rig) {
    auto& engine = *rig.engine;
    auto& t = *rig.tables;
    auto& dice = fight::generator();
    const int enemies = t.rows("enemy", "HPMAX");
    for (int form = 0; form < 16; ++form) {
        Build b;
        b.form = form;
        b.level = 999;
        b.weapon = form % 10 * 25 + 24;
        b.skills.fill(9876);
        rig.play(b);
        rig.cap(33, 30);
        const Slot lowered = rig.p();
        // The same values with skill 990, the limit of level 33, and no cap.
        Slot level33 = lowered;
        level33.stats.level_cap = level33.stats.grade_cap = 0;
        level33.stats.level = 33;
        level33.stats.skill.fill(990);
        check(!lowered.wazalist.empty(), "form " + str(form) + " has techniques");
        for (const int row : lowered.wazalist) {
            int reached = 0;
            for (int n = 1; n <= 6; ++n) {
                const auto tech = "TECH" + std::to_string(n);
                if (t.number("shinka", form, tech) != row / 5 * 5) continue;
                for (int rank = 0; rank < 5; ++rank)
                    if (t.number("shinka", form, tech + "_SKILL" + std::to_string(rank + 1)) <= 990) reached = rank;
            }
            check(row % 5 == reached, "form " + str(form) + ", technique " + str(row) + ": the rank of skill 990");
        }
        std::vector<int> kinds{kBlow, 2 * kBlow, 3 * kBlow};
        for (const int row : lowered.wazalist) kinds.push_back(kTechnique + row / 5 * 5);
        for (const int kind : kinds)
            for (int k = 0; k < 12; ++k) {
                const int record = (form * 37 + k * 53) % enemies;
                const auto at = "form " + str(form) + ", kind " + str(kind) + ", enemy " + str(record);
                auto both = [&](const char* what, auto roll) {
                    dice.seed(std::uint32_t(kind + k));
                    const int a = roll(lowered);
                    const auto after = dice;
                    dice.seed(std::uint32_t(kind + k));
                    const int c = roll(level33);
                    check(a == c && dice == after, at + ": " + what + " " + str(a) + ", with skill 990 " + str(c));
                };
                both("the hit", [&](const Slot& p) { return int(fight::player_hits(engine, p.stats, record, kind, 0)); });
                for (const bool critical : {false, true})
                    both("the damage", [&](const Slot& p) { return fight::player_damage(engine, p, record, kind, critical, 0).damage; });
                if (kind < kTechnique) continue;
                both("sleep", [&](const Slot& p) { return fight::player_sleep_time(engine, p, record, kind); });
                for (const char* what : {"TIME", "DAMAGE"}) both("poison", [&](const Slot& p) { return fight::player_poison(engine, p, record, kind, what); });
                both("the time of a Power Down", [&](const Slot& p) { return fight::player_power_down(engine, p, record, kind, "TIME"); });
            }
    }
    // Training: the gains of the real skill, whatever the cap.
    for (const int kind : {kBlow, kTechnique, kTechnique + 45}) {
        Build b;
        b.level = 300;
        b.skills.fill(40);
        auto train = [&](int cap, int grade) {
            rig.play(b);
            rig.cap(cap, grade);
            dice.seed(77);
            for (int hit = 0; hit < 1000; ++hit) fight::skill_up(engine, 0, kind, 1, hit % 7 == 0);
            return std::pair{rig.p().stats.skill, dice};
        };
        const auto own = train(0, 0);
        const auto lowered = train(33, 30);
        rig.rest(4);
        check(own.first == lowered.first && own.second == lowered.second, "1,000 hits train a lowered player like any other, kind " + str(kind));
        check(own.first != b.skills, "and they do train, kind " + str(kind));
    }
}

void technique_events(Rig& rig) {
    auto& engine = *rig.engine;
    auto& sys = rig.sys();
    auto& t = *rig.tables;
    engine.set_port_events(true);
    std::mt19937 rng(8);
    std::size_t told = 0;
    for (int i = 0; i < 160; ++i) {
        Build b = random_build(rng, i);
        for (int& skill : b.skills) skill = 1 + int(rng() % 200);
        const auto numbers = cap_number(rng, i);
        const int cap = numbers.first, grade = numbers.second;
        for (const bool lowered : {false, true}) {
            const auto at = named(b) + (lowered ? capped(cap, grade) : std::string());
            rig.play(b);
            if (lowered) rig.cap(cap, grade);
            const auto before = rig.p().real_wazalist;
            check(rig.technique_events().empty(), at + ": a cap tells of no technique");
            auto& p = rig.p();
            p.updata[4] = 300; // a Power Up, and its end
            sys.recalc_player(engine, 0);
            p.updata[4] = 0;
            sys.recalc_player(engine, 0);
            const Slot carried = p; // (a JOIN brings the slot as it is)
            p = Slot{};
            p = carried;
            sys.recalc_player(engine, 0);
            if (lowered) { // the host's level falls and rises
                rig.cap(std::max(1, cap / 2), std::max(1, std::min(grade, cap / 2)));
                rig.cap(cap, grade);
            }
            p.hp = 0; // defeated, gives up, stands up at home
            rig.cap(0, 0);
            sys.prepare_player(engine, 0);
            check(rig.technique_events().empty(), at + ": none for a buff, a join, another cap, the way home");
            if (lowered) rig.cap(cap, grade);
            // Trained: what the real skill gives, each told once.
            for (int& skill : p.stats.skill) skill = 1 + (skill * 7919 + i) % 4000;
            std::vector<std::pair<int, int>> wanted;
            if (!before.empty())
                for (const int row : plain(t, p).wazalist)
                    if (std::find(before.begin(), before.end(), row) == before.end()) wanted.emplace_back(row, row % 5);
            sys.recalc_player(engine, 0);
            const auto events = rig.technique_events();
            check(events == wanted, at + ": " + std::to_string(events.size()) + " technique events, not " + std::to_string(wanted.size()));
            sys.recalc_player(engine, 0);
            check(rig.technique_events().empty(), at + ": each told once");
            told += events.size();
        }
        rig.rest(1);
        (void)rig.technique_events();
    }
    check(told > 50, "techniques were learned");
    // One point of training over the third rank's mark, by the fight's own code.
    int marks = 0;
    for (int form = 0; form < 16; ++form)
        for (int n = 1; n <= 6; ++n) {
            const auto tech = "TECH" + std::to_string(n);
            const int row = t.number("shinka", form, tech), mark = t.number("shinka", form, tech + "_SKILL3");
            const auto skill = std::size_t(std::clamp(t.number("pcTech", row, "SKILL"), 0, 8));
            const auto at = "form " + str(form) + ", " + tech;
            Build b;
            b.form = form;
            b.level = 300;
            b.skills[skill] = mark - 1;
            rig.play(b);
            rig.cap(5, 5);
            (void)rig.technique_events();
            auto& p = rig.p();
            for (int hit = 0; hit < 100000 && p.stats.skill[skill] < mark; ++hit) fight::skill_up(engine, 0, kTechnique + row, 1, 1);
            check(p.stats.skill[skill] == mark, at + ": trained to " + str(mark));
            const auto events = rig.technique_events();
            const auto of_family = std::count_if(events.begin(), events.end(), [&](const auto& e) { return e.first / 5 == row / 5; });
            check(of_family == 1 && std::count(events.begin(), events.end(), std::pair{row + 2, 2}) == 1, at + ": the new rank told once, while lowered");
            ++marks;
            if (n == 6) rig.rest(1);
        }
    check(marks == 96, "six techniques of 16 forms");
    rig.rest(4);
    engine.set_port_events(false);
}

// ---------------------------------------------------------------------------
// HP and MP over a change of the cap
// ---------------------------------------------------------------------------
void share_in_the_slot(Rig& rig) {
    Build b;
    b.level = 300;
    b.core = 8;
    b.board = 26;
    b = with_boosts(b, 100);
    rig.play(b);
    auto& p = rig.p();
    auto& sys = rig.sys();
    const int full_hp = p.max_hp, full_mp = p.max_mp;
    auto last_line = [&] { return rig.engine->log_lines().empty() ? std::string() : rig.engine->log_lines().back(); };
    for (const int percent : {1, 37, 50, 99}) {
        p.hp = full_hp * percent / 100;
        p.mp = full_mp * percent / 100;
        const int hp = p.hp, mp = p.mp;
        rig.cap(33, 30);
        const int small_hp = p.max_hp, small_mp = p.max_mp;
        check(p.hp == rescaled(hp, full_hp, small_hp, 1) && p.mp == rescaled(mp, full_mp, small_mp, 0), "the share of HP and MP, " + str(percent) + " percent");
        check(last_line().find("level cap slot=0 33/30 hp=" + str(p.hp) + "/" + str(small_hp)) != std::string::npos,
              "the change's line in the log: " + last_line());
        const auto real = sys.real_player(0);
        check(real.max_hp == full_hp && real.max_mp == full_mp && real.hp == rescaled(p.hp, small_hp, full_hp, 1) &&
                  real.mp == rescaled(p.mp, small_mp, full_mp, 0),
              "the own scale while lowered");
        const Slot before = p;
        rig.engine->log("the mark");
        rig.cap(33, 30);
        check(p.hp == before.hp && p.mp == before.mp && difference(fight_values(p), fight_values(before)).empty() &&
                  last_line().find("the mark") != std::string::npos,
              "the same cap again: nothing");
        rig.cap(0, 0);
        check(std::abs(p.hp - hp) <= full_hp / small_hp + 1 && std::abs(p.mp - mp) <= full_mp / small_mp + 1, "and back again");
        const int back_hp = p.hp, back_mp = p.mp;
        rig.cap(33, 30);
        rig.cap(0, 0);
        check(p.hp == back_hp && p.mp == back_mp, "the second round trip changes nothing");
    }
    p.hp = 1;
    p.mp = 0;
    rig.cap(11, 10);
    check(p.hp == 1 && p.mp == 0, "1 HP stays 1, 0 MP stays 0");
    // The host's level changes while a Power Up runs: the bar without it counts.
    rig.cap(0, 0);
    p.hp = p.max_hp;
    p.updata[6] = 146;
    sys.recalc_player(*rig.engine, 0);
    check(p.max_hp == full_hp + 146 && p.hp == full_hp, "a Power Up raises the maximum alone");
    rig.cap(33, 30);
    const int raised = p.max_hp;
    check(p.hp == raised - 146 && sys.real_player(0).hp == full_hp, "the full bar without it, also in the own scale");
    rig.cap(0, 0);
    check(p.hp == full_hp && p.max_hp == full_hp + 146, "and back again");
    p.updata[6] = 0;
    sys.recalc_player(*rig.engine, 0);
    check(p.hp == full_hp && p.max_hp == full_hp, "full after its end");
    // Defeated or not ready: only the numbers.
    for (const bool ready : {true, false}) {
        rig.play(b);
        p.stats.ready = ready;
        if (ready) p.hp = 0;
        const Slot before = p;
        rig.cap(33, 30);
        check(p.hp == before.hp && p.mp == before.mp && p.stats.level_cap == 33 && p.stats.grade_cap == 30 && p.stats.ready == ready &&
                  difference(fight_values(p), fight_values(before)).empty(),
              ready ? "a defeated player: the numbers only" : "a player who is not ready: the numbers only");
    }
    // The GENERATE that follows computes with them.
    rig.play(b);
    p.hp = 0;
    rig.cap(33, 30);
    sys.prepare_player(*rig.engine, 0);
    check(p.hp == p.max_hp && p.max_hp < full_hp && p.stats.real_max_hp == full_hp, "he stands up lowered");
    // What may be equipped is a question to the real skill.
    rig.play(b);
    check(sys.weapon_equippable(*rig.engine, 0, p.power_socket[0]) && sys.weapon_usable(*rig.engine, 0, b.form), "his own weapon");
    rig.cap(5, 5);
    check(sys.weapon_equippable(*rig.engine, 0, p.power_socket[0]) && sys.weapon_usable(*rig.engine, 0, b.form), "stays his to equip while lowered");
    rig.rest();
}

// ---------------------------------------------------------------------------
// The fight
// ---------------------------------------------------------------------------
struct Hit {
    bool ran{};
    int damage{}, hp{};
};
// Player 1 hits a Numemon with these numbers: its own hit script runs.
Hit strike(Rig& rig, int record, int max_hp, int kind) {
    auto& engine = *rig.engine;
    auto* enemy = rig.models().find("e_nume", 0);
    check(enemy != nullptr, "dng101b1 has a Numemon");
    if (!enemy->generated || enemy->hp <= 0) {
        Packet spawn;
        spawn.ints = {record, max_hp};
        spawn.vectors = {{0, 0, 0}, {0, 0, 0}};
        engine.messenger().send(engine, "MODELCTRL", "e_nume", 0, "GENERATE", spawn);
        check(enemy->generated, "a Numemon stands there");
    }
    enemy->record = record;
    enemy->hp = enemy->max_hp = max_hp;
    ModelScriptContext hit;
    hit.category = "ENEMY";
    hit.name = enemy->info_name;
    hit.index = 0;
    hit.shooter = 0;
    hit.shooter_name = rig.p().digimon;
    hit.bullet_kind = kind;
    engine.push_model_context(std::move(hit));
    Hit out;
    out.ran = engine.run_script("hit_e_nume.lua");
    out.damage = engine.pop_model_context().damage;
    out.hp = enemy->hp;
    return out;
}

void no_one_hits(Rig& rig) {
    check(lowered_hit_limit(50, 20) == 30 && lowered_hit_limit(50, 40) == 40 &&
          lowered_hit_limit(50, 99999) == 50, "only lift the ceiling, never past the full HP");
    check(lowered_hit_limit(1, 0) == 1 && lowered_hit_limit(99, 0) == 59,
          "without a host, keep the old one-hit protection");
    GameSystem::Stats host;
    host.weapon_skill_no = 3;
    host.skill[3] = 100;
    host.tsuyosa = 100;
    check(fight::base_weapon_damage(host, 20) == 50 && fight::base_weapon_damage(host, 0) == 0,
          "use the host's active skill against the actual enemy defence");
    auto& t = *rig.tables;
    auto& p = rig.p();
    int strikes = 0, at_limit = 0, own_one_hits = 0;
    // The strongest guests there can be, one for the blow and one for the
    // techniques: +1000, five Mods γ+480 in the weapon and the Core, boosts.
    for (int form = 0; form < 16; ++form)
        for (int cap = 0; cap <= 9; ++cap) {
            for (const bool wise : {false, true}) {
                Build b;
                b.form = form;
                b.level = 999;
                b.weapon = form % 10 * 25 + 24;
                b.core = 8;
                b.board = wise ? -1 : 26;
                b.weapon_plus = b.core_plus = b.board_plus = 1000;
                b.weapon_mods.assign(5, wise ? 14 : 59); // (wisdom, strength)
                b.core_mods.assign(5, 14);
                b = with_boosts(b, 4000);
                rig.play(b);
                rig.cap(cap, cap);
                const Slot guest = p;
                std::vector<int> kinds;
                if (!wise) kinds = {kBlow, 3 * kBlow};
                else
                    for (const int row : guest.wazalist)
                        if (t.number("pcTech", row, "HP") < 0) kinds.push_back(kTechnique + row / 5 * 5);
                for (const int kind : kinds)
                    for (const int record : {0, 12, 24, 213}) { // (50, 52, 56 and 300 HP)
                        const int full = t.number("enemy", record, "HPMAX"), most = std::max(1, full * kLoweredHitPercent / 100);
                        p = guest;
                        p.stats.meichuritsu = 1000;                        // it lands
                        if (kind < kTechnique) p.stats.chimeiritsu = 200; // a critical blow
                        const auto hit = strike(rig, record, full, kind);
                        const auto at = "form " + str(form) + " at " + str(cap) + ", kind " + str(kind) + ", enemy " + str(record) + ": " + str(hit.damage) +
                                        " of " + str(full);
                        check(hit.ran && hit.damage > 0, "the hit lands: " + at);
                        if (cap == 0) {
                            own_one_hits += hit.damage >= full;
                            continue;
                        }
                        check(hit.damage <= most && hit.hp == full - hit.damage && hit.hp > 0, "no one-hit: " + at);
                        at_limit += hit.damage == most;
                        ++strikes;
                    }
            }
            rig.rest(1);
        }
    rig.rest(4);
    std::cout << "  " << strikes << " hits of lowered guests, " << at_limit << " at the limit; with their own values " << own_one_hits << " one-hits\n";
    check(at_limit > 0 && own_one_hits > 150, "the limit was needed");
    // The limit itself: 60 percent, at least 1, only for a player above the cap.
    auto damage = [&](int level, int cap, int max_hp) {
        Build b;
        b.level = level;
        rig.play(b);
        rig.cap(cap, cap);
        p.stats.meichuritsu = 1000;
        p.stats.tsuyosa = 9999; // (more than 660 damage)
        const auto hit = strike(rig, 0, max_hp, kBlow);
        rig.rest(1);
        return hit.damage;
    };
    check(damage(31, 30, 1000) == 600 && damage(31, 30, 99) == 59 && damage(31, 30, 1) == 1, "60 percent, rounded down, at least 1");
    check(damage(30, 30, 1000) > 600, "at the cap (the item caps for every guest): no such limit");
    check(damage(31, 0, 1000) > 600, "without a cap: no such limit");
}

// A crate is no enemy: it breaks from one blow of a lowered guest too.
void crates(Rig& rig) {
    auto& engine = *rig.engine;
    auto* box = rig.models().find("g_box", 0);
    check(box != nullptr && engine.has_script("hit_g_box.lua"), "dng101b1 has crates");
    check(box->category != "ENEMY" && !engine.script_mentions("hit_g_box.lua", "BLTgetDamageValue"), "their hit script asks for no damage value");
    Build b;
    b.level = 300;
    rig.play(b);
    rig.cap(5, 5);
    box->hp = box->max_hp = 100;
    ModelScriptContext hit;
    hit.category = "MODELCTRL";
    hit.name = "g_box";
    hit.index = 0;
    hit.shooter = 0;
    hit.shooter_name = rig.p().digimon;
    hit.bullet_kind = kBlow;
    engine.push_model_context(std::move(hit));
    const bool ran = engine.run_script("hit_g_box.lua");
    (void)engine.pop_model_context();
    check(ran && box->hp <= 0, "a crate breaks from one blow, " + str(box->hp) + " HP left");
    rig.rest(4);
}

// Power Down: at most 40 percent from a lowered guest, 80 from everybody else.
void power_down(Rig& rig) {
    auto& engine = *rig.engine;
    auto& t = *rig.tables;
    const int enemies = t.rows("enemy", "MAMORI");
    struct Caster {
        int level, cap, grade, most;
    };
    int reached40 = 0, reached80 = 0;
    // (Hosts 20 and 24 with and without the margin, a guest one level above
    // the cap, one at it with the item caps for everybody, two without a cap.)
    for (const auto& c : {Caster{300, 22, 20, 40}, Caster{300, 26, 24, 40}, Caster{300, 20, 20, 40}, Caster{999, 24, 24, 40}, Caster{23, 22, 20, 40},
                          Caster{22, 22, 20, 80}, Caster{300, 0, 0, 80}, Caster{999, 0, 0, 80}})
        for (const auto& [form, family, column] : {std::tuple{2, 85, "MAMORI"}, std::tuple{2, 85, "TSUYOSA"}, std::tuple{1, 70, "SUBAYASA"}}) {
            Build b;
            b.form = form;
            b.level = c.level;
            rig.play(b);
            rig.cap(c.cap, c.grade);
            const auto& p = rig.p();
            bool has = false;
            for (const int row : p.wazalist) has = has || row / 5 * 5 == family;
            check(has, "form " + str(form) + " has the technique");
            for (int record = 0; record < enemies; ++record) {
                const int own = t.number("enemy", record, column);
                if (own <= 0) continue;
                const int down = family == 85 ? fight::player_power_down(engine, p, record, kTechnique + family, column)
                                              : fight::player_attack_down(engine, p, record, kTechnique + family, column);
                const auto at =
                    "level " + str(c.level) + capped(c.cap, c.grade) + ", " + column + " of enemy " + str(record) + ": " + str(own) + " less " + str(down);
                check(down >= 0 && down <= own * c.most / 100, "at most " + str(c.most) + " percent: " + at);
                // (Enemy 213 has a defence of 100: 20 left as before, 60 from a lowered guest.)
                if (record == 213 && std::string_view(column) == "MAMORI") check(own == 100 && down == c.most, "all of them: " + at);
                if (down == own * c.most / 100) ++(c.most == 80 ? reached80 : reached40);
            }
        }
    rig.rest();
    check(reached40 > 0 && reached80 > 0, "both limits were reached");
}

// A Beast Board takes all spirit. The lowered guest has that of a player of
// the level instead: a spell of the area costs him a tenth of his HP at most.
void magic(Rig& rig) {
    auto& engine = *rig.engine;
    auto& t = *rig.tables;
    int enemy = -1, attack = -1, best = 1000000;
    for (int a = 0; a < t.rows("eneatk", "TYPE"); ++a) {
        if (t.number("eneatk", a, "TYPE") != 1) continue;
        bool element = false;
        for (const char* name : {"fire", "ice", "thunder", "dark"}) element = element || t.text("eneatk", a, "ZOKUSEI") == name;
        if (element) continue;
        for (int e = 0; e < t.rows("enemy", "KASHIKOSA"); ++e) {
            const int off = std::abs(t.number("enemy", e, "KASHIKOSA") * t.number("eneatk", a, "TSUYOSA") - 17611); // (the median around host 20)
            if (off >= best) continue;
            best = off;
            enemy = e;
            attack = a;
        }
    }
    check(enemy >= 0 && best < 100, "a spell of the median power");
    Build b;
    b.form = 0;
    b.level = 115;
    b.weapon = 195;
    b.core = 6;
    b.board = 26;
    b.weapon_mods.assign(3, 55);
    for (const int cap : {20, 22}) {
        rig.play(b);
        check(rig.p().stats.seishin == 1, "his own spirit is gone");
        rig.cap(cap, 20);
        const auto& p = rig.p();
        auto drained = p.stats;
        drained.seishin = 1;
        fight::generator().seed(5);
        for (int i = 0; i < 300; ++i) {
            const int damage = fight::enemy_damage(engine, p.stats, p.max_hp, enemy, attack).damage;
            check(damage > 0 && damage * 10 <= p.max_hp, "a spell takes " + str(damage) + " of " + str(p.max_hp) + " HP" + capped(cap, 20));
            check(fight::enemy_damage(engine, drained, p.max_hp, enemy, attack).damage >= p.max_hp, "with his own spirit one would defeat him");
        }
    }
    rig.rest();
}

// The defeat costs what a player of the lowered level risks.
void defeat(Rig& rig) {
    auto& sys = rig.sys();
    auto& p = rig.p();
    auto& chip = sys.bit_chips[0];
    struct Fall {
        int level, cap, grade, over, bits, lost_bits, lost_exp; // over: EXP above the start of the level
    };
    const int step997 = 2 * (GameSystem::level_start_exp(997) - GameSystem::level_start_exp(996)) / 10;
    for (const auto& f : {Fall{300, 30, 30, 100000, 1000000, 100000, 2123}, Fall{300, 33, 30, 100000, 1000000, 110000, 2399},
                          Fall{300, 0, 0, 100000, 1000000, 1000000, 70217}, Fall{31, 30, 30, 5000, 1000000, 967741, 2123},
                          Fall{998, 997, 997, 9000000, 9999999, 9989978, step997},                      // (the Bits' share in 64 bits)
                          Fall{300, 30, 30, 0, 7, 0, 0}, Fall{300, 30, 30, 1000, 0, 0, 1000},           // never below the start of the own level
                          Fall{30, 30, 30, 5000, 1000000, 1000000, 2123}, Fall{30, 0, 0, 5000, 1000000, 1000000, 2123}, // at the cap: as today
                          Fall{999, 30, 30, 5000, 1000000, 30030, 0}, Fall{1, 5, 5, 100, 1000000, 1000000, 0}}) {       // the real 999 and 1 lose no EXP
        Build b;
        b.level = f.level;
        rig.play(b);
        rig.cap(f.cap, f.grade);
        const auto at = "a fall of level " + str(f.level) + capped(f.cap, f.grade);
        const int start = GameSystem::level_start_exp(f.level);
        p.bits = f.bits;
        p.stats.exp = start + f.over;
        chip = {};
        sys.store_bit_chip(0);
        check(chip.bits == f.lost_bits && p.bits == f.bits - f.lost_bits, at + ": " + str(chip.bits) + " Bits in the capsule, " + str(p.bits) + " kept");
        check(chip.exp == f.lost_exp && p.stats.exp == start + f.over - f.lost_exp, at + ": " + str(chip.exp) + " EXP lost, not " + str(f.lost_exp));
        check(p.stats.level == f.level, at + ": the level stays");
    }
    // (Level 1 has no level below it: next to nothing, never the own level's fifth.)
    Build b;
    b.level = 300;
    rig.play(b);
    rig.cap(1, 1);
    p.stats.exp += 100000;
    chip = {};
    sys.store_bit_chip(0);
    check(chip.exp >= 0 && chip.exp <= 100, "at a host of level 1: " + str(chip.exp) + " EXP");
    chip = {};
    rig.rest();
}

// The item caps for every guest: no edge between a guest at the cap and one a
// level above it, and nothing taken from one with ordinary items.
void everyone(Rig& rig) {
    const auto& db = *rig.engine->get<DatabaseManager>();
    Build b;
    b.level = 11;
    b.weapon = 175;
    b.board = 24;
    b.weapon_plus = b.board_plus = 500;
    // (Strength on level 11 with one Mod γ+480, as a player can have it, and with five.)
    for (const auto& [count, own, played] : {std::tuple{1, 2340, 674}, std::tuple{5, 5220, 794}}) {
        b.weapon_mods.assign(std::size_t(count), 59);
        b.level = 11;
        rig.play(b);
        check(rig.p().stats.tsuyosa == own, "found items on level 11: strength " + str(rig.p().stats.tsuyosa));
        for (b.level = 11; b.level <= 12; ++b.level) {
            rig.play(b);
            rig.cap(11, 10);
            check(rig.p().stats.tsuyosa == played, "at and one above the cap: strength " + str(rig.p().stats.tsuyosa));
            check(items_count_less(db, rig.p()), "found items count less");
        }
    }
    // Each of them alone is noticed, and none without a cap.
    {
        Build plain;
        plain.level = 10;
        plain.weapon = 175;
        plain.core = 0;
        plain.board = 24;
        auto less = [&](const Build& build, int cap = 11, int grade = 10) {
            rig.play(build);
            rig.cap(cap, grade);
            return items_count_less(db, rig.p());
        };
        check(!less(plain), "a level's own items count in full");
        auto one = [&](auto change) {
            Build build = plain;
            change(build);
            check(!less(build, 0, 0), "no cap: nothing counts less, " + named(build));
            return less(build);
        };
        check(one([](Build& x) { x.weapon_plus = 13; }) && !one([](Build& x) { x.weapon_plus = 12; }), "the weapon's +N up to one above the cap");
        check(one([](Build& x) { x.core_plus = 13; }) && one([](Build& x) { x.board_plus = 13; }), "+N of Core and Board");
        check(one([](Build& x) { x.weapon = 199; }) && one([](Build& x) { x.core = 1; }) && one([](Build& x) { x.board = 25; }), "a higher grade");
        check(one([](Build& x) { x.boosts[2] = 12; }) && !one([](Build& x) { x.boosts[2] = 11; }), "a boost above the cap");
        check(one([](Build& x) { x.weapon_mods = {59}; }) && !one([](Build& x) { x.weapon_mods = {45}; }), "a trained Mod, not the shop's first one");
        check(!one([](Build& x) { x.weapon_mods = {59}, x.rank = 0; }), "a Mod in a closed slot counts nowhere");
    }
    std::mt19937 rng(12);
    for (int i = 0; i < 200; ++i) {
        const int cap = 3 + int(rng() % 900), grade = std::max(1, cap * 10 / 11);
        b = random_build(rng, i);
        b.board = -1; // (where a Board takes from a value the own one can be the lower, and that one moves with the level)
        b.weapon = rule_weapon(*rig.tables, b.weapon, cap);
        if (b.core >= 0) b.core = rule_core(*rig.tables, b.core, grade);
        b.skills.fill(1);
        std::array<Facts, 2> guests;
        for (int over = 0; over < 2; ++over) {
            b.level = cap + over;
            rig.play(b);
            rig.cap(cap, grade);
            Slot guest = rig.p();
            check(guest.stats.lowered() == (over == 1), "one at the cap, one above it");
            guest.stats.next_exp = guest.stats.real_max_hp = guest.stats.real_max_mp = 0; // (what the own level gives)
            guest.wazalist.clear();
            guest.real_wazalist.clear();
            guests[std::size_t(over)] = fight_values(guest);
        }
        const auto wrong = difference(guests[1], guests[0]);
        check(wrong.empty(), "the same values at and one above " + str(cap) + ", " + named(b) + ": " + wrong);
        if (i % 50 == 49) rig.rest();
    }
    // Shop Mods, a find's +N, boosts and grades of the level.
    for (int i = 0; i < 200; ++i) {
        const int cap = 3 + int(rng() % 600), grade = std::max(1, cap * 10 / 11);
        b = random_build(rng, i);
        b.level = 1 + int(rng() % unsigned(grade));
        b.weapon = rule_weapon(*rig.tables, b.weapon, b.level);
        if (b.core >= 0) b.core = rule_core(*rig.tables, b.core, b.level);
        if (b.board >= 0) b.board = rule_board(*rig.tables, b.board, b.level);
        for (int* plus : {&b.weapon_plus, &b.core_plus, &b.board_plus}) *plus %= b.level + 2;
        for (int& boost : b.boosts) boost %= b.level + 1;
        b.skills.fill(-1);
        const int step = grade < 47 ? 0 : grade < 88 ? 5 : 10; // (the α, β and γ rows without a further +)
        for (auto* pocket : {&b.weapon_mods, &b.core_mods})
            for (int& mod : *pocket) mod = mod >= 180 ? 180 : mod >= 105 && mod < 120 ? mod / 5 * 5 : mod / 15 * 15 + step;
        rig.play(b);
        const Slot own = rig.p();
        rig.cap(cap, grade);
        const auto wrong = difference(fight_values(rig.p()), fight_values(own));
        check(wrong.empty(), "an ordinary guest keeps his values, " + named(b) + capped(cap, grade) + ": " + wrong);
        check(!items_count_less(db, rig.p()), "nothing of an ordinary guest counts less, " + named(b) + capped(cap, grade));
        if (i % 50 == 49) rig.rest();
    }
    rig.rest();
}
} // namespace

int main(int argc, char** argv) {
    try {
        share();
        share_with_power_up();
        slot_facts();
        who();
        without_tables();
        std::filesystem::path data = argc > 1 && argv[1][0] ? argv[1] : "";
        if (data.empty())
            if (const char* env = std::getenv("DW4_TEST_DATA")) data = env;
        if (data.empty() || !std::filesystem::exists(data)) {
            std::cout << "no game data: the rest is skipped\n";
        } else {
            using Part = std::pair<const char*, void (*)(Rig&)>;
            const std::string only = argc > 2 ? argv[2] : "";
            // (Every part runs, also behind a failed one: they start from the stage's own player.)
            auto run = [&](const Part& part, Rig& rig) {
                if (!only.empty() && only != part.first) return;
                std::cout << part.first << std::endl;
                try {
                    part.second(rig);
                } catch (const std::exception& e) {
                    ++failures;
                    std::cerr << "FAIL: " << part.first << ": " << e.what() << std::endl;
                    rig.rest();
                }
            };
            if (only != "shop") {
                auto rig = start(data, "dng101b1");
                for (const auto& part :
                     {Part{"cells", reference}, Part{"forms", forms}, Part{"values", values}, Part{"stronger", stronger}, Part{"items", items}, Part{"mods", mods},
                      Part{"skill", fight_skill}, Part{"techniques", technique_events}, Part{"share", share_in_the_slot},
                      Part{"no one-hits", no_one_hits}, Part{"crates", crates}, Part{"power down", power_down}, Part{"magic", magic},
                      Part{"defeat", defeat}, Part{"everyone", everyone}})
                    run(part, rig);
            }
            if (only.empty() || only == "shop") {
                auto rig = start(data, "stagml13");
                run({"shop", shop}, rig);
            }
        }
        std::cout << checks << " checks, " << failures << " parts failed\n";
        return failures ? 1 : 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << "\n";
        return 1;
    }
}
