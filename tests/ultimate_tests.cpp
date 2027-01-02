// No card is read. With DW4_TEST_DATA, run the game's actual combat calculations
// in each arena, using a fixed attack profile so that regions can be compared.
#include "dw4/engine/difficulty.hpp"
#include "dw4/engine/boost_price.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/extra_forms.hpp"
#include "dw4/engine/gear.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online_story.hpp"
#include "dw4/engine/play_rule.hpp"
#include "dw4/engine/random.hpp"
#include "dw4/engine/ultimate_combat.hpp"
#include "dw4/pad.hpp"
#include "dw4/save_data.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace dw4::engine;
void check(bool ok, const std::string& reason) {
    if (!ok) throw std::runtime_error(reason);
}

void rules() {
    check(ultimate_available(true) && !ultimate_available(false), "every character needs its own Very Hard clear");
    check(content_difficulty(3) == 2 && content_difficulty(4) == 4 && story::key_copy(3) != story::key_copy(2), "story index");
    for (int d = 0; d < 3; ++d)
        check(content_difficulty(d) == d && enemy_factors(d, "stagbs06") == EnemyFactors{} && attribute_limit(d) == 9999, "legacy mode");
    check(attribute_limit(3) == 99999 && attribute_limit(3, 85) == 9999 && attribute_limit(3, 0, true) == 9999, "cap");
    check(!ultimate::active(2, 0, false) && !ultimate::active(3, 85, false) && !ultimate::active(3, 0, true) &&
          ultimate::active(3, 0, false), "only uncapped Ultimate builds use the extended range");
    for (int grow : {90, 100, 110, 120, 130, 140}) {
        int previous = 0;
        for (int level = 1; level <= 999; ++level) {
            const int bonus = ultimate::growth_bonus(level, grow);
            check(level <= 113 ? bonus == 0 : bonus > previous, "Ultimate growth starts after level 113");
            previous = bonus;
        }
        check(previous == (8344 * grow + 50) / 100 && ultimate::growth_bonus(1000, grow) == previous, "maximum growth");
    }
    check(ultimate::growth_bonus(114, 110) == 8 && ultimate::growth_bonus(150, 100) == 266 &&
          ultimate::growth_bonus(287, 95) == 1839 && ultimate::growth_bonus(412, 123) == 4112 &&
          ultimate::growth_bonus(571, 140) == 6817 && ultimate::growth_bonus(998, 90) == 7502, "growth interpolation and rounding");
    int last = 10000;
    for (int n = 1; n <= 99999; ++n) {
        check(ultimate::offense(n) >= ultimate::offense(n - 1) && (n > 9999 || ultimate::offense(n) == n), "offense curve");
        check(ultimate::defense(n) >= ultimate::defense(n - 1) && (n > 6000 || ultimate::defense(n) == n), "defense curve");
        check(ultimate::dodge(n) >= ultimate::dodge(n - 1) && (n > 5000 || ultimate::dodge(n) == n), "dodge curve");
        if (n >= 5000) {
            const int chance = ultimate::physical_chance(n, 0, 100, 500);
            check(chance > 500 && chance <= last, "late DEX keeps a measurable hit chance");
            last = chance;
        }
    }
    check(ultimate::physical_chance(99999, 50, 100, 500) < last && ultimate::physical_chance(99999, 0, 0, 500) == 0,
          "evasion buffs and explicit misses remain effective");
    for (auto curve : {ultimate::offense, ultimate::defense, ultimate::dodge})
        check(curve(10001) < curve(50000) && curve(50000) < curve(99999), "late investments matter");
    RoomStory vh;
    vh.flags[408] = vh.flags[70] = vh.flags[86] = vh.flags[std::size_t(story::training_flag())] = vh.folder[5] = 1;
    story::derive_copies(vh, 2);
    auto u = vh;
    story::rebase(u, 3);
    check(story::phase(u) == 0 && !u.folder[5] && !u.flags[70] && u.flags[408] && !u.flags[story::kUltimateClear],
          "no Very Hard progress on first entry");
    u.flags[2] = u.flags[67] = u.folder[4] = 1;
    story::derive_copies(u, 3);
    auto back = u;
    story::rebase(back, 2);
    check(story::phase(back) == 7 && back.folder[5] && !back.folder[4] && back.flags[70] && !back.flags[67], "Very Hard remains intact");
    story::rebase(back, 3);
    check(back == u, "Ultimate resumes at its own checkpoint");
    for (int f = 0; f < story::kFlags; ++f) {
        const int to = story::ultimate_script_flag(f);
        if (to == f) continue;
        check((story::is_copy(f) && story::is_copy(to)) || (story::is_persistent(f) && story::is_persistent(to) && to >= 875 && to <= 893), "remap only story storage");
        check(story::ultimate_script_flag(to) == to, "no double remapping");
    }
    for (int i = 0; i < story::kPhases; ++i)
        check(story::ultimate_script_flag(story::phase_copies(2)[i]) == story::phase_copies(3)[i], "phase script mapping");
    for (const auto& g : story::working_groups())
        for (int i = 0; i < g.count; ++i) check(story::ultimate_script_flag(g.copies[2] + i) == g.copies[3] + i, "gate script mapping");
    for (int k = 0; k < story::kFolder; ++k)
        check(story::ultimate_script_flag(story::key_copy(2) + k) == story::key_copy(3) + k, "key script mapping");
    int target = 876;
    for (int source : {440, 441, 442, 443, 444, 445, 446, 451, 452, 473, 474, 479, 512, 513, 556, 561, 570, 588})
        check(story::ultimate_script_flag(source) == target++, "independent quest and reward");
    check(story::ultimate_script_flag(408) == story::kUltimateClear && story::is_persistent(story::kUltimateClear), "Daemon clear");
    constexpr EnemyFactors valley{150, 200, 125, 250}, dry{175, 250, 140, 250}, jungle{200, 300, 150, 300}, pit{250, 350, 175, 350};
    for (const char* stage : {"stag0101", "dng101b1", "stagbs01"}) check(enemy_factors(3, stage) == valley, stage);
    for (const char* stage : {"stag0202", "dng204b1", "stagbs02"}) check(enemy_factors(3, stage) == dry, stage);
    for (const char* stage : {"stag0302", "dng307b1", "stagbs03", "dngq8b3v"}) check(enemy_factors(3, stage) == jungle, stage);
    for (const char* stage : {"stag0404", "dng411b2"}) check(enemy_factors(3, stage) == pit, stage);
    constexpr EnemyFactors daemon{200, 350, 175, 350};
    for (const char* stage : {"stagbs04", "stagbs05", "stagbs06"}) check(enemy_factors(3, stage) == daemon, stage);
    const auto goblin = ultimate::encounter(3, "stag0101", "e_goburi", 8);
    check(enemy_value(2400, goblin.hp) == 7200 && enemy_exp_rate(goblin, 8, 100) * 6 == 1500, "Goblin Pass budget");
    for (int d : {0, 1, 2}) check(ultimate::encounter(d, "stag0101", "e_goburi", 8) == EnemyFactors{}, "lower tiers");
    check(ultimate::encounter(3, "stag0201", "e_tyrano", 156).hp == 300 &&
          ultimate::encounter(3, "dngq8b3v", "e_goburi", 8).hp == 360 &&
          ultimate::encounter(3, "dng412b4", "e_mecha5", 347).hp == 420, "HP follows the regional EXP rate");
    check(ultimate::encounter(3, "dng411b3", "e_mecha5", 345) == pit &&
          ultimate::encounter(3, "dng308b3", "e_mecha4", 250) == jungle &&
          ultimate::encounter(3, "dng205b3", "e_anomalo", 202) == dry &&
          ultimate::encounter(3, "stagbs06", "f_devl3", 368) == daemon, "boss encounters keep their current factors");
    check(ultimate::encounter(3, "stag0101", "g_box", 0) == valley &&
          ultimate::encounter(3, "stag0203", "e_mecha1", 54) == dry &&
          ultimate::encounter(3, "dngq8b3v", "e_nume", 637) == jungle, "special records");
    check(ultimate::boss_spell(0, 99999) == 0 && ultimate::boss_spell(100, 20000) == 300 &&
          ultimate::boss_spell(800, 20000) == 900 && ultimate::boss_spell(1000, 20000) == 1000 &&
          ultimate::boss_spell(32000, 20000) == 32000, "final spell only lifts small hits");
    for (int hp : {1, 20000, 99999}) for (int n = 1; n <= 99999; ++n)
        check(ultimate::boss_spell(n, hp) >= ultimate::boss_spell(n - 1, hp) &&
              ultimate::boss_spell(n, hp) <= n + hp / 100, "final spell taper");
    check(ultimate::specialist(100) == 110 && ultimate::specialist(99999) == 99999, "specialist equipment");
    check(ultimate::spell_damage(0, 20000) == 0 && ultimate::spell_damage(2700, 20000) == 4050 &&
          ultimate::spell_damage(5000, 18000) == 5500 && ultimate::spell_damage(7000, 20000) == 7000, "spell taper");
    for (int hp : {1, 100, 15392, 20000, 30000, 99999}) {
        for (int d = 1; d <= hp; ++d) {
            const int adjusted = ultimate::spell_damage(d, hp);
            check(adjusted >= d && adjusted <= d + d / 2 && adjusted >= ultimate::spell_damage(d - 1, hp) &&
                  (d < hp / 3 || adjusted == d), "magic mitigation remains monotone");
        }
    }
    check(enemy_value(27376, daemon.hp) == 54752 && enemy_value(99, dry.hp) == 173, "HP and rounding");
    check(scripted_enemy_hp(ultimate::encounter(3, "stag0201", "e_mummy", 124), "e_mummy", 124, 2738) == 8214 &&
          scripted_enemy_hp(ultimate::encounter(3, "stag0201", "e_mummy", 124), "e_mummy", 124, 2737) == 2737, "mummy");
    check(scripted_enemy_hp(daemon, "f_devl1", 362, 26620) == 53240 && scripted_enemy_hp(daemon, "f_devl1", 362, 53240) == 53240, "Daemon");
    check(enemy_exp_rate(pit, 313, 200) == 700 && enemy_exp_rate(pit, 313, 400) == 1000, "combined event cap");
    for (int row : {54, 636, 637}) check(enemy_exp_rate(pit, row, 200) == 200, "EXP exception");
}

struct Arena {
    const char* stage;
    int ordinary;
    const char* boss;
};
// Same regional samples as online_spawn. Stage bosses use their VH body,
// never a shield, projectile or arm. Daemon 1 is also generated from Lua.
constexpr Arena arenas[]{
    {"stag0101", -1, "e_goburi"},
    {"dng101b1", 21, ""}, {"dng204b1", 123, ""}, {"dng307b1", 222, ""}, {"dng411b2", 313, ""},
    {"stagbs01", -1, "f_apocaly"}, {"stagbs02", -1, "f_belvam"}, {"stagbs03", -1, "f_luce"},
    {"stagbs04", -1, "f_devl1"}, {"stagbs05", -1, "f_devl22"}, {"stagbs06", -1, "f_devl3"},
};

int attack(const DatabaseManager& db, int type) {
    int best = -1, distance = 100000;
    for (int row = 0; row < db.rows("eneatk"); ++row) {
        if (db.number("eneatk", row, "TYPE") != type) continue;
        const int power = db.number("eneatk", row, "TSUYOSA").value_or(0);
        if (power < 1 || (type == 0 && db.number("eneatk", row, "MEICHURITSU").value_or(0) == 0)) continue;
        if (std::abs(power - 130) < distance) {
            distance = std::abs(power - 130);
            best = row;
        }
    }
    check(best >= 0, "missing reference attack");
    return best;
}

int enemy(const Engine& engine, const DatabaseManager& db, Arena arena) {
    if (arena.ordinary >= 0) return arena.ordinary;
    if (std::string_view(arena.stage) == "stag0101") {
        int best = -1, hp = 0;
        for (const int row : engine.get<GeneraterManager>()->enemy_rows()) {
            if (db.text("enemy", row, "MODEL") != arena.boss || db.number("enemy", row, "RARITY").value_or(0)) continue;
            const int next = db.number("enemy", row, "HPMAX").value_or(0);
            std::cout << "regular Goburimon row " << row << " HP " << next << '\n';
            if (next > hp) {
                hp = next;
                best = row;
            }
        }
        check(best >= 0, "missing regular Goburimon");
        return best;
    }
    int best = -1, hp = 0;
    for (int row = 0; row < db.rows("enemy"); ++row) {
        if (db.text("enemy", row, "MODEL") != arena.boss) continue;
        int next = db.number("enemy", row, "HPMAX").value_or(0);
        if (next > hp) {
            hp = next;
            best = row;
        }
    }
    check(best >= 0, std::string("missing boss ") + arena.boss);
    return best;
}

auto attributes(const GameSystem::Stats& s) { return std::array{s.tsuyosa, s.mamori, s.kashikosa, s.seishin, s.subayasa}; }

void choose_form(GameSystem::PlayerSlot& p, int level, int form) {
    p = GameSystem::PlayerSlot{};
    p.joined = true;
    const bool extra = form == extra_forms::kuzuhamon;
    p.digimon = extra ? extra_forms::actor : extra_forms::original_models.at(std::size_t(form));
    p.base_isuse[form] = 1;
    p.stats.species = form;
    p.stats.level = level;
    p.stats.exp = GameSystem::level_start_exp(level);
    p.stats.ready = true;
}

void growth(Engine& engine) {
    auto& sys = *engine.get<GameSystem>();
    auto& p = sys.players[0];
    const auto& db = *engine.get<DatabaseManager>();
    constexpr const char* rates[]{"STR_GROW", "AC_GROW", "INT_GROW", "MND_GROW", "DEX_GROW"};
    struct Sample { int level, extra, dorumon_strength; };
    constexpr Sample samples[]{{113, 0, 7305}, {200, 625, 9000}, {300, 2132, 11000},
                               {500, 4295, 14000}, {750, 6318, 17000}, {999, 8344, 20000}};
    for (int form = 0; form < extra_forms::count; ++form) {
        const int row = form == extra_forms::kuzuhamon ? extra_forms::stat_source : form;
        for (const auto [level, extra, strength] : samples) {
            const auto context = " form " + std::to_string(form) + " level " + std::to_string(level);
            choose_form(p, level, form);
            sys.store_species(0);
            sys.difficulty = 2;
            sys.recalc_player(engine, 0);
            const auto base = attributes(p.stats);
            const auto resist = p.stats.resist;
            const int hp = p.max_hp, mp = p.max_mp;
            for (int d : {0, 1, 3}) {
                sys.difficulty = d;
                sys.recalc_player(engine, 0);
                const auto actual = attributes(p.stats);
                const auto preview = sys.form_stats(engine, 0, form);
                for (std::size_t i = 0; i < base.size(); ++i) {
                    const int rate = db.number("shinka", row, rates[i]).value();
                    const int bonus = d == 3 ? (extra * rate + 50) / 100 : 0;
                    const int expected = base[i] + (i == 1 || i == 3 ? (bonus + 1) / 2 : bonus);
                    check(actual[i] == expected && preview[i + 2] == expected, rates[i] + context);
                }
                check(preview[0] == hp && preview[1] == mp && p.max_hp == hp && p.max_mp == mp && p.stats.resist == resist,
                      "unchanged HP, MP and resistances" + context);
            }
            if (level == 999) {
                const auto full = attributes(p.stats);
                sys.set_level_cap(engine, 0, 125, 125);
                const auto synced = attributes(p.stats);
                sys.difficulty = 2;
                sys.recalc_player(engine, 0);
                check(synced == attributes(p.stats) && synced != full, "no growth during level sync" + context);
                sys.difficulty = 3;
                sys.set_level_cap(engine, 0, 0, 0);
                check(attributes(p.stats) == full, "restore growth after sync" + context);
            }
            check(gear::best_equip(engine, 0, -1) == StaffResult::applied, "/bestequip" + context);
            const auto equipped = attributes(p.stats);
            if (form == 3) check(p.stats.tsuyosa == strength, "Dorumon /bestequip STR " + std::to_string(p.stats.tsuyosa) + context);
            if (level != 999) continue;
            std::cout << "bestequip" << context;
            for (const int v : equipped) std::cout << ' ' << v;
            std::cout << '\n';
            const auto skills = p.stats.skill;
            for (std::size_t i = 0; i < equipped.size(); ++i) p.upcnt[i + 2] = 313;
            sys.store_species(0);
            const auto invested = p.upcnt;
            sys.recalc_player(engine, 0);
            sys.recalc_player(engine, 0);
            for (std::size_t i = 0; i < equipped.size(); ++i)
                check(attributes(p.stats)[i] == equipped[i] + 313, "one additive X-Data purchase" + context);
            check(p.stats.skill == skills && p.upcnt == invested && p.base_upcnt[std::size_t(form)] == invested,
                  "growth preserves skills and investments" + context);
        }
    }
}

// Standard WarGreymon, best affordable light Slash and Brave Core, no
// passive Board. Calculate the permanent boosts from the geared totals.
void equip(Engine& engine, int level, int target, bool geared = false, int percent = 70, bool ranged = false, int form = 6) {
    auto& sys = *engine.get<GameSystem>();
    auto& p = sys.players[0];
    auto& db = *engine.get<DatabaseManager>();
    choose_form(p, level, form);
    const bool extra = form == extra_forms::kuzuhamon;
    const int skill = GameSystem::skill_limit(level) * (geared ? 100 : percent) / 100;
    int weapon = 25, core = 0;
    for (int r = 25; r < 50; ++r)
        if (db.number("weapon", r, "SKILLPOINT").value_or(99999) <= skill) weapon = r;
    if (geared) {
        for (int r = 125; r < 150; ++r)
            if (db.number("weapon", r, "SKILLPOINT").value_or(99999) <= skill) weapon = r;
    }
    if (ranged) {
        weapon = 275; // starting pistol
        for (int r = 200; r < 225; ++r)
            if (db.number("weapon", r, "SKILLPOINT").value_or(99999) <= skill) weapon = r;
    }
    for (int r = 0; r < 9; ++r)
        if (db.number("armor1", r, "LVPOINT").value_or(99999) <= level) core = r;
    // Choose the next allowed weapon family if this form cannot use
    // the same one as WarGreymon.
    const auto allowed = [&](int row) {
        return (unsigned(db.number("weapon", row, "SOUBI").value_or(0)) & (1u << (extra ? extra_forms::weapon_source : form))) != 0;
    };
    if (!allowed(weapon)) {
        for (int first = 0; first < 275 && !allowed(weapon); first += 25)
            for (int r = first; r < first + 25; ++r)
                if (allowed(r) && db.number("weapon", r, "SKILLPOINT").value_or(99999) <= skill) weapon = r;
    }
    // Invest in one weapon class and an attack Tech. Leave every
    // unrelated Skill untouched.
    p.stats.skill.fill(1);
    p.stats.skill.at(std::size_t(db.number("weapon", weapon, "SKILL").value())) = std::max(1, skill);
    const int source = extra ? extra_forms::stat_source : form;
    for (int n = 1; n <= 6; ++n) {
        const auto key = "TECH" + std::to_string(n);
        const int base = db.number("shinka", source, key).value_or(-1);
        if (base < 0 || db.number("shinka", source, key + "_LEVEL").value_or(1000) > level ||
            db.number("pcTech", base, "HP").value_or(0) >= 0) continue;
        p.stats.skill.at(std::size_t(db.number("pcTech", base, "SKILL").value())) = std::max(1, skill);
        break;
    }
    p.devices = {{0, weapon, true}, {1, core, true}};
    p.power_socket[0] = 0;
    p.main_slot[0] = 1;
    if (geared || percent == 55) {
        p.devices[0].rank = geared ? 3 : 2;
        p.devices[0].value = p.devices[1].value = geared ? level / 2 : 10;
        // A weapon cannot equip three copies of the same effect.
        // Use Fire PWR Medal, Assault RAM and Drain RAM of shop grade.
        const int grade = level < 88 ? 1 : level < 128 ? 2 : level < 198 ? 3 : 4;
        for (const int mod : {45 + std::min(grade, 2) * 5, 115 + grade, 105 + grade}) {
            if (int(p.devices.size()) == p.devices[0].rank + 2) break;
            p.power_pocket[p.devices.size() - 2] = int(p.devices.size());
            p.devices.push_back({3, mod, true});
        }
    }
    const auto error = gear::check(engine, p, gear::current(p));
    check(error.empty(), "test equipment at Lv " + std::to_string(level) + ", weapon " + std::to_string(weapon) + ": " + error);
    sys.recalc_player(engine, 0);
    if (target > 0) {
        const auto initial = attributes(p.stats);
        for (std::size_t n = 0; n < initial.size(); ++n) p.upcnt[n + 2] = std::max(0, target - initial[n]);
        sys.recalc_player(engine, 0);
        for (const int v : attributes(p.stats)) check(v == std::min(target, attribute_limit(sys.difficulty)), "geared X-Data limit");
    }
    p.hp = p.max_hp;
    p.mp = p.max_mp;
}

void save_and_cap(Engine& engine) {
    auto& sys = *engine.get<GameSystem>();
    auto& p = sys.players[0];
    equip(engine, 200, 99999);
    const int hp = p.max_hp, mp = p.max_mp;
    const auto resist = p.stats.resist;
    const auto skill = p.stats.skill;
    const auto invested = p.upcnt;
    for (int d : {0, 1, 2, 3}) {
        sys.difficulty = d;
        sys.recalc_player(engine, 0);
        for (int v : attributes(p.stats)) check(v == attribute_limit(d), "switching difficulties");
        check(p.max_hp == hp && p.max_mp == mp && p.stats.resist == resist && p.stats.skill == skill, "unrelated stats");
        const auto r = dw4::save::decode(dw4::save::encode(sys.make_record(engine, 0)));
        check(r.base_upcnt[6] == invested && p.upcnt == invested, "the card keeps all boosts");
    }
    sys.set_level_cap(engine, 0, 85, 85);
    for (int v : attributes(p.stats)) check(v > 0 && v <= 9999, "level sync");
    sys.set_level_cap(engine, 0, 0, 0);
    check(p.upcnt == invested, "level sync keeps investments");
    for (int v : attributes(p.stats)) check(v == 99999, "restore after sync");
}

// Expected contacts and attacks per health bar, including misses, variance
// and critical hits. Zero means no damage in the sample.
struct Trial {
    static constexpr int samples = 512;
    int hits{};
    std::int64_t damage{};
    void add(int amount) {
        check(amount >= 0, "negative damage");
        ++hits;
        damage += amount;
    }
    double contacts(int hp) const { return damage ? double(hp) * hits / double(damage) : 0; }
    double attempts(int hp) const { return damage ? double(hp) * samples / double(damage) : 0; }
};

void battle(Engine& engine, int row, int physical, int magic, int level, int target, bool geared = false) {
    auto& sys = *engine.get<GameSystem>();
    auto& db = *engine.get<DatabaseManager>();
    equip(engine, level, target, geared);
    const auto& p = sys.players[0];
    const auto& s = p.stats;
    const auto factors = ultimate::encounter(sys.difficulty, engine.stage_name(), db.text("enemy", row, "MODEL"), row);
    const int hp = enemy_value(db.number("enemy", row, "HPMAX").value_or(0), factors.hp);
    check(hp > 0 && p.max_hp > 0 && s.tsuyosa > 0, "empty combatant");
    fight::generator().seed(0x600D0000u + std::uint32_t(row));
    Trial strike, blow, spell;
    int landed = 0;
    for (int n = 0; n < Trial::samples; ++n) {
        if (fight::player_hits(engine, s, row, 0, 0))
            strike.add(fight::player_damage(engine, p, row, 0, fight::player_critical(engine, p, row, 0), 0).damage);
        // Force contact for the damage sample even on a miss. High DEX can
        // leave us with too few actual hits to estimate damage per contact.
        landed += fight::enemy_hits(engine, s, row, physical) ? 1 : 0;
        blow.add(fight::enemy_damage(engine, s, p.max_hp, row, physical).damage);
        if (fight::enemy_hits(engine, s, row, magic))
            spell.add(fight::enemy_damage(engine, s, p.max_hp, row, magic).damage);
    }
    const int xp = enemy_exp_rate(factors, row, 100) * db.number("enemy", row, "EXP").value_or(0) / 100;
    const int scripted = row == 362 ? scripted_enemy_hp(factors, "f_devl1", row, 26620) : hp;
    std::cout << (geared ? "geared " : "battle ") << engine.stage_name() << ' ' << db.text("enemy", row, "MODEL") << ' ' << row << ' ' << sys.difficulty << ' '
              << level << ' ' << target << ' ' << s.tsuyosa << ' ' << s.mamori << ' ' << s.seishin << ' ' << s.subayasa << ' ' << p.max_hp
              << ' ' << hp << ' ' << strike.contacts(hp) << ' ' << strike.attempts(hp) << ' ' << blow.contacts(p.max_hp) << ' '
              << (landed ? blow.contacts(p.max_hp) * Trial::samples / landed : 0) << ' ' << spell.contacts(p.max_hp) << ' '
              << s.weapon_record << ' ' << xp << ' ' << scripted << ' ' << strike.contacts(scripted) << '\n';
}

void status_and_rewards(Engine& engine, int row, int physical) {
    auto& sys = *engine.get<GameSystem>();
    auto& p = sys.players[0];
    auto& db = *engine.get<DatabaseManager>();
    equip(engine, 100, 0);
    const auto status = [&](int difficulty) {
        sys.difficulty = difficulty;
        fight::generator().seed(711);
        std::array<int, 4> found{};
        for (int id = 0; id < db.rows("eneatk"); ++id) {
            found[0] += fight::enemy_sleep_time(engine, p.stats, row, id);
            found[1] += fight::enemy_bind_time(engine, p.stats, row, id);
            found[2] += fight::enemy_attack_down(engine, 0, row, id, "TIME");
            found[3] += fight::enemy_power_down(engine, 0, row, id, "TIME");
        }
        return found;
    };
    const auto ordinary = status(2);
    check(status(3) == ordinary, "Ultimate wisdom must not extend status effects");
    const int strength = db.number("enemy", row, "TSUYOSA").value_or(0);
    if (strength > 0) {
        // Cancel out attack power and defense, remove element and critical
        // bonuses. For small odd values a 50% reduction and a second integer
        // division can move the ratio well away from 1/2.
        auto stats = p.stats;
        stats.mamori = db.number("eneatk", physical, "TSUYOSA").value();
        stats.resist.fill(0);
        const int residual = std::min(strength, 13);
        const int expected = residual * enemy_factors(3, engine.stage_name()).strength / 100;
        for (int n = 0; n < 64; ++n) {
            const int down = fight::enemy_damage(engine, stats, p.max_hp, row, physical, strength - residual, 1000).damage;
            check(down >= expected * 95 / 100 && down <= expected * 105 / 100, "Power Down applies before regional strength");
        }
    }
    for (int record : {row, 54, 636, 637}) {
        p.stats.exp = 0;
        p.stats.next_exp = std::numeric_limits<int>::max();
        const int paid = sys.experience_up(engine, 0, record);
        const auto factor = enemy_factors(3, engine.stage_name());
        const int expected = db.number("enemy", record, "EXP").value_or(0) * enemy_exp_rate(factor, record, 100) / 100;
        check(paid == expected && p.stats.exp == paid, "actual EXP of enemy " + std::to_string(record));
    }
}

// A single build with an optional investment in just one attribute.
// Compare ranged accuracy at normal and close distance. For techniques
// use only damaging attacks the form actually learned and can pay for.
void options(Engine& engine, int row, int physical, int magic, int level, int skill, bool ranged,
             int boost = 0, int target = 0, int form = 6) {
    auto& sys = *engine.get<GameSystem>();
    auto& db = *engine.get<DatabaseManager>();
    equip(engine, level, 0, level == 999, skill, ranged, form);
    auto& p = sys.players[0];
    auto& s = p.stats;
    int paid = 0;
    if (boost) {
        const auto initial = attributes(s);
        // A high-level Ultimate build can already exceed a benchmark.
        const int addition = target ? std::max(0, target - initial[std::size_t(boost - 2)]) : 313; // one wallet
        p.upcnt[std::size_t(boost)] = addition;
        paid = boost_total(BoostStat(boost), 0, addition);
        sys.recalc_player(engine, 0);
        const auto after = attributes(s);
        for (int i = 0; i < 5; ++i) {
            const int expected = initial[std::size_t(i)] + (i == boost - 2 ? addition : 0);
            check(after[std::size_t(i)] == std::min(expected, attribute_limit(sys.difficulty)), "one attribute at a time");
        }
    }
    const int hp = enemy_value(db.number("enemy", row, "HPMAX").value_or(0),
                               ultimate::encounter(sys.difficulty, engine.stage_name(), db.text("enemy", row, "MODEL"), row).hp);
    fight::generator().seed(0x600D0000u + std::uint32_t(row));
    Trial strike, near_shot, charged, incoming, fire;
    int strikes = 0, one_hit = 0;
    for (int n = 0; n < Trial::samples; ++n) {
        const auto before = fight::generator();
        const bool normal = fight::player_hits(engine, s, row, 0, 0);
        fight::generator() = before;
        const bool near = fight::player_hits(engine, s, row, 0, 0, ranged ? 10.f : -1.f);
        const bool crit = fight::player_critical(engine, p, row, 0);
        const auto variance = fight::generator();
        const int amount = fight::player_damage(engine, p, row, 0, crit, 0).damage;
        fight::generator() = variance;
        const int power = fight::player_damage(engine, p, row, 20000, crit, 0).damage;
        if (normal) strike.add(amount);
        if (normal) charged.add(power);
        if (near) near_shot.add(amount);
        if (fight::enemy_hits(engine, s, row, physical)) ++strikes;
        const int received = fight::enemy_damage(engine, s, p.max_hp, row, physical).damage;
        incoming.add(received);
        if (received >= p.max_hp) ++one_hit;
        fire.add(fight::enemy_damage(engine, s, p.max_hp, row, magic).damage);
    }
    Trial best;
    int best_id = -1, mp = 0;
    for (const int id : p.wazalist) {
        const int cost = db.number("pcTech", id, "MP").value_or(0);
        if (cost > p.max_mp || db.number("pcTech", id, "HP").value_or(0) >= 0) continue;
        Trial spell;
        const int kind = 40000 + id / 5 * 5;
        for (int n = 0; n < Trial::samples; ++n)
            spell.add(fight::player_damage(engine, p, row, kind, fight::player_critical(engine, p, row, kind), 0).damage);
        if (spell.damage > best.damage) {
            best = spell;
            best_id = id;
            mp = cost;
        }
    }
    if (form == 6) check(best_id >= 0 && mp > 0 && best.damage > 0, "an affordable learned attack");
    check(near_shot.damage >= strike.damage && charged.damage > strike.damage && strike.damage > 0, "shot and charge balance");
    if (form == 6 && sys.difficulty == 3 && level == 85 && (engine.stage_name() == "stag0101" || engine.stage_name() == "stagbs01"))
        check(one_hit == 0 && incoming.contacts(p.max_hp) >= 3 && fire.contacts(p.max_hp) >= 3, "entry profile survives multiple hits");
    if (form == 6) std::cout << "build ";
    else std::cout << "form " << form << ' ';
    std::cout << engine.stage_name() << ' ' << sys.difficulty << ' ' << level << ' ' << skill << ' ' << s.weapon_record
              << ' ' << boost << ' ' << target << ' ' << paid << ' ' << strike.attempts(hp) << ' ' << near_shot.attempts(hp)
              << ' ' << best_id << ' ' << best.contacts(hp) << ' ' << mp << ' ' << p.max_mp
              << ' ' << incoming.contacts(p.max_hp) << ' ' << strikes << ' ' << one_hit << ' ' << fire.contacts(p.max_hp)
              << ' ' << charged.attempts(hp) << ' ' << (best_id < 0 ? "-" : db.text("pcTech", best_id, "LABEL")) << '\n';
}

// Exercise the live stage generator too. A table-only measurement cannot
// catch a disagreement between the actor's current and maximum health.
void field_wave(Engine& engine, std::array<dw4::PadSample, 4>& pads) {
    auto* models = engine.get<ModelCtrlManager>();
    auto* waves = engine.get<GeneraterManager>();
    const auto* db = engine.get<DatabaseManager>();
    pads[0].buttons = 0;
    for (int i = 0; i < 180; ++i) {
        if (i % 30 == 0) {
            Packet packet;
            packet.strings.emplace_back("GENE-14");
            engine.messenger().send(engine, "GENERATER", std::nullopt, -1, "RESTART", packet);
        }
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
        for (const auto& wave : waves->waves()) {
            if (wave.name != "GENE-14") continue;
            for (const int member : wave.members) {
                auto* enemy = models->find(wave.enemy, member);
                if (!enemy || !enemy->generated || enemy->hp <= 0) continue;
                const int raw = db->number("enemy", enemy->record, "HPMAX").value();
                std::cout << "live " << wave.enemy << " row " << enemy->record << " HP " << enemy->hp << '/' << enemy->max_hp << '\n';
                check(raw > 0 && enemy->hp == enemy->max_hp && enemy->hp == raw * 3, "Ultimate field wave HP");
                return;
            }
        }
    }
    throw std::runtime_error("missing field wave");
}

// Tyrannomon fire (Dry Land), using a fixed resistance for apples-to-apples
// comparisons. The original report did not include equipment resistances.
void tyrannomon(Engine& engine) {
    auto& sys = *engine.get<GameSystem>();
    const auto& db = *engine.get<DatabaseManager>();
    check(db.text("enemy", 156, "MODEL") == "e_tyrano" && db.number("eneatk", 20, "TYPE") == 1 &&
          db.number("eneatk", 20, "TSUYOSA") == 145, "Tyrannomon fire row");
    auto stats = sys.players[0].stats;
    stats.resist.fill(0);
    for (int resistance : {0, 2290}) {
        stats.resist[0] = resistance;
        for (int hp : {20000, 30000}) {
            int previous = 100000;
            for (int spirit : {400, 900, 2200}) {
                stats.seishin = spirit;
                fight::generator().seed(113);
                int sum = 0;
                for (int i = 0; i < Trial::samples; ++i) {
                    const int hit = fight::enemy_damage(engine, stats, hp, 156, 70020).damage;
                    check(hit > 0 && hit < hp, "fire remains survivable with the test boards");
                    sum += hit;
                }
                const int mean = sum / Trial::samples;
                check(mean < previous, "Spirit reduces actual fire damage");
                if (resistance == 2290) {
                    const int expected = spirit == 400 ? 4047 : spirit == 900 ? 1798 : 735;
                    check(mean >= expected * 97 / 100 && mean <= expected * 103 / 100, "Tyrannomon fire with resistance");
                }
                previous = mean;
                std::cout << "tyrannomon hp " << hp << " res " << resistance << " spirit " << spirit << " mean " << mean << '\n';
            }
        }
    }
}

void simulate(const std::filesystem::path& data, Arena arena) {
    auto game = std::make_unique<Engine>(data);
    auto& engine = *game;
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_ultimate_tests_cards");
    auto& sys = *engine.get<GameSystem>();
    std::array<dw4::PadSample, 4> pads{};
    pads[0].connected = sys.players[0].joined = sys.direct_start = true;
    sys.difficulty = 3;
    engine.cheats().fast_loading = true;
    engine.cheats().play_rules = play_rule::kOnline;
    if (std::string_view(arena.stage) == "stagml11")
        for (int f : {4, 67, 406, 501, 502, 610}) engine.flags()[f] = 1;
    engine.request_stage(arena.stage);
    // The database is ready at the end of the load. A save-safe frame
    // may never occur in an arena until the player has left it again.
    for (int i = 0; i < 6000 && !engine.load_end_frame(); ++i) {
        pads[0].buttons = i > 1500 && i % 40 < 3 ? dw4::pad_button::a : 0;
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
    }
    check(engine.load_end_frame() && engine.stage_name() == arena.stage && sys.difficulty == 3, std::string("loading ") + arena.stage);
    if (engine.stage_name() == "stagml11") {
        sys.difficulty = 2;
        equip(engine, 125, 0);
        const auto regular = attributes(sys.players[0].stats);
        sys.difficulty = 3;
        sys.recalc_player(engine, 0);
        check(attributes(sys.players[0].stats) != regular, "growth above the entry level");
        engine.flags()[408] = 1;
        check(engine.begin_timed_run({timed::Kind::finals, 1, 3, 125, 1}), "start Ultimate Boss Rush");
        sys.recalc_player(engine, 0);
        check(attributes(sys.players[0].stats) == regular, "no growth in timed runs");
        return;
    }
    if (engine.stage_name() == "stag0101") {
        field_wave(engine, pads);
        growth(engine);
    }
    const auto& db = *engine.get<DatabaseManager>();
    const int physical = attack(db, 0), magic = attack(db, 1), row = enemy(engine, db, arena);
    std::cout << "attacks " << arena.stage << ' ' << physical << ' ' << db.number("eneatk", physical, "TSUYOSA").value_or(0)
              << ' ' << magic << ' ' << db.number("eneatk", magic, "TSUYOSA").value_or(0) << '\n';
    save_and_cap(engine);
    auto blocked = sys.players[0].stats;
    blocked.bougyoritsu = 100;
    for (int i = 0; i < 256; ++i) check(!fight::enemy_hits(engine, blocked, row, physical), "guaranteed block at maximum DEX");
    const int chance = ultimate::physical_chance(99999, 0, db.number("eneatk", physical, "MEICHURITSU").value_or(0),
                                                 db.number("enemy", row, "SUBAYASA").value_or(0));
    std::cout << "max-dex-bp " << arena.stage << ' ' << chance << '\n';
    check(chance >= 500 && chance <= 1000, "reference attack remains relevant at maximum DEX");
    status_and_rewards(engine, row, physical);
    if (engine.stage_name() == "dng204b1") tyrannomon(engine);
    if (engine.stage_name() == "stagbs06") {
        auto& p = sys.players[0];
        choose_form(p, 999, 2);
        p.stats.skill.fill(GameSystem::skill_limit(999));
        sys.recalc_player(engine, 0);
        constexpr int final_form = 368;
        check(db.text("enemy", final_form, "MODEL") == "f_devl3", "final form data");
        const auto down = [&] { return fight::player_power_down(engine, p, final_form, 40085, "MAMORI"); };
        check(down() == 57, "boss Power Down leaves 173 DEF");
        const int strength = fight::player_power_down(engine, p, final_form, 40085, "TSUYOSA");
        check(strength == 9600 + GameSystem::skill_limit(999) / 20, "Power Down still reduces attack");
        sys.difficulty = 2;
        check(down() == 184, "Very Hard still reduces defense by 80 percent");
        sys.difficulty = 3;
        p.stats.level_cap = 113;
        check(down() == 92, "synced character uses the established 40 percent cap");
        p.stats.level_cap = 0;
        p.stats.subayasa = 99999;
        p.stats.bougyoritsu = 0;
        p.stats.kaihiritsu = 0;
        fight::generator().seed(0x70090001u);
        int landed = 0;
        for (int i=0; i<10000; ++i) landed += fight::enemy_hits(engine,p.stats,final_form,70003);
        check(landed > 1800 && landed < 2200, "boss accuracy floor applies after a missed block");
        choose_form(p,999,6);
        p.stats.skill.fill(GameSystem::skill_limit(999));
        sys.recalc_player(engine,0);
        p.devices = {{1,17,true},{2,26,true}};
        // Hold the sheet and the damage roll constant. Change just the
        // equipped item, so stat modifiers cannot mask a misapplied bonus.
        const auto damage = [&](int kind) {
            fight::generator().seed(42);
            return fight::player_damage(engine,p,final_form,kind,false,0).damage;
        };
        const int spell = damage(40025), weapon = damage(0);
        p.main_slot[0] = 0;
        check(damage(40025) > spell && damage(0) == weapon, "Wizard Core affects attacking techniques only");
        p.main_slot[0] = -1;
        p.sub_slot[0] = 1;
        check(damage(40025) == spell && damage(0) > weapon, "Beast Board affects melee only");
        p.stats.weapon_skill_no = 4;
        const int shot = damage(0);
        p.sub_slot[0] = -1;
        check(damage(0) == shot, "Beast Board leaves shots unchanged");
    }
    if (engine.stage_name() == "stag0101") {
        check(row == 8 && db.number("enemy", row, "HPMAX") == 2400 && db.number("enemy", row, "EXP") == 600, "Goburimon VH row");
    }
    for (int d : {2, 3}) {
        sys.difficulty = d;
        for (int level : {85, 87, 100, 113, 120, 150, 160, 200, 300, 500, 750, 999}) {
            battle(engine, row, physical, magic, level, 0);
            battle(engine, row, physical, magic, level, 0, true);
        }
        for (int target : {10001, 50000, 99999}) battle(engine, row, physical, magic, 200, target);
        for (int skill : {35, 55, 70}) {
            options(engine, row, physical, magic, 85, skill, false);
            options(engine, row, physical, magic, 85, skill, true);
        }
        options(engine, row, physical, magic, 85, 0, true);
        options(engine, row, physical, magic, 999, 100, false);
        for (int boost = 2; boost <= 6; ++boost) {
            if (d == 3) options(engine, row, physical, magic, 200, 100, false, boost, 10001);
            for (int target : {0, 10001, 99999}) options(engine, row, physical, magic, 999, 100, false, boost, target);
        }
        if (engine.stage_name() == "stag0101" || engine.stage_name() == "stagbs01" || engine.stage_name() == "stagbs06")
            for (int form = 0; form < extra_forms::count; ++form)
                if (form != 6) options(engine, row, physical, magic, engine.stage_name() == "stagbs06" ? 200 : 85, 55, false, 0, 0, form);
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        rules();
        if (argc > 1 && *argv[1] && std::filesystem::exists(argv[1])) {
            std::cout << "battle stage model row difficulty level target STR DEF SPI DEX HP enemyHP hits swings blows physicalAttempts spells weapon exp scriptedHP scriptedHits\n";
            std::cout << "build stage difficulty level skillPercent weapon attribute target cost attacks close tech techContacts useMP maxMP blows hitsIn512 fatalIn512 spells charged label\n";
            for (const auto& arena : arenas) simulate(argv[1], arena);
            simulate(argv[1], {"stagml11", -1, ""});
        } else std::cout << "Ultimate battle samples skipped (DW4_TEST_DATA missing)\n";
        std::cout << "Ultimate checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Ultimate tests failed: " << e.what() << '\n';
        return 1;
    }
}
