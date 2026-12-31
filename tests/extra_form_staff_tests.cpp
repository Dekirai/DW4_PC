// The staff operations that name a form (5 set level, 13 skill, 14 boost) on
// the extra form's row, through Engine::online_staff and one step as the tick
// events bring them. Every member's engine applies them, also that of a member
// with an older build, so what they do is fixed: the same as for one of the
// sixteen, and nothing of the form that is in use changes when it is another.
//   dw4_extra_form_staff_tests DATA [--trace]   --trace prints the net fingerprint after every operation (to hold
//                                               two builds against each other); skipped without the game data
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/save_data.hpp"
#include "../src/engine/playable_forms.hpp"

#include <algorithm>
#include <array>
#include <cinttypes>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using namespace dw4::engine;
constexpr int form = extra_forms::kuzuhamon;
constexpr int slot = 1; // the member who has it; slot 0 has not
constexpr int kHolds = 0, kNow = 1;

int checks{};
void check(bool ok, const std::string& message) {
    ++checks;
    if (!ok) throw std::runtime_error(message);
}

struct Game {
    Engine engine;
    GameSystem& sys;
    GameSystem::PlayerSlot& p;
    bool trace;
    std::uint32_t id = 0;

    Game(const std::filesystem::path& data, bool with_trace)
        : engine(data), sys(*engine.get<GameSystem>()), p(sys.players[slot]), trace(with_trace) {
        engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_extra_form_staff_tests_cards");
        sys.direct_start = true;
        OnlineRules rules;
        rules.enabled = true;
        rules.present = 0b0011;
        for (int s = 0; s < 2; ++s) sys.players[std::size_t(s)].joined = true;
        engine.set_online(rules);
        engine.set_kuzuhamon(slot, true);
        engine.set_split_identity(0);
        engine.request_stage("stag0101");
        while (engine.frame() < 1000 || engine.stage_name() != "stag0101" || !engine.staff_safe(0, true) || !engine.staff_safe(1, true)) {
            if (engine.frame() > 5000) throw std::runtime_error("the two members never became free to act in stag0101");
            (void)step();
        }
    }
    std::vector<StaffDone> step() {
        std::array<dw4::PadSample, 4> pads{};
        pads[0].connected = pads[1].connected = true;
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
        std::vector<StaffDone> out;
        for (const auto& [who, done] : engine.take_staff_results()) out.push_back(done);
        return out;
    }
    StaffDone run(const std::string& what, StaffOpKind op, std::int32_t a, std::int32_t b, std::int32_t c, int who = slot) {
        engine.online_staff({++id, std::uint8_t(who), std::uint8_t(op), a, b, c, 0});
        const auto done = step();
        check(done.size() == 1 && done[0].id == id, what + ": one result in the step after");
        if (trace)
            std::printf("%-44s result %d value %d fingerprint %016" PRIx64 "\n", what.c_str(), int(done[0].result), int(done[0].value),
                        engine.net_fingerprint());
        return done[0];
    }
    // Her row or the running values; the regular form's stay out of it.
    void put(int species, int level, int skill) {
        sys.load_species(engine, slot, species);
        p.stats.level = level;
        p.stats.exp = GameSystem::level_start_exp(level);
        p.stats.skill.fill(skill);
        p.upcnt = {};
        sys.recalc_player(engine, slot);
        sys.store_species(slot);
        p.hp = p.max_hp;
        p.mp = p.max_mp;
    }
};

bool applied(const StaffDone& d, int value) { return d.result == std::uint8_t(StaffResult::applied) && d.value == value; }
bool invalid(const StaffDone& d) { return d.result == std::uint8_t(StaffResult::invalid); }

// Another form is in use: only her row changes, and of a save only its extension.
void not_in_use(Game& g) {
    auto& p = g.p;
    g.put(form, 30, 100);
    g.put(0, 12, 40);
    const auto before = g.sys.make_record(g.engine, slot);
    const auto regular = dw4::save::encode(before);
    const auto own = [&](const std::string& what) {
        const auto now = g.sys.make_record(g.engine, slot);
        check(dw4::save::encode(now) == regular && now.extra && !now.extra->active && !(now.extra == before.extra),
              what + ": the regular record as it was, the extension changed");
    };
    using K = StaffOpKind;
    check(applied(g.run("level 50, the owner's rule", K::set_level, 50, form, kHolds), 30) && p.base_level[form] == 30 &&
              p.base_exp[form] == GameSystem::level_start_exp(50), "higher: only the EXP");
    own("EXP");
    check(applied(g.run("level 60 now", K::set_level, 60, form, kNow), 60) && p.base_level[form] == 60 && p.base_skill[form][0] == 100,
          "now: the level at once");
    check(applied(g.run("skill 3 to 9999", K::skill, form, 3, 9999), GameSystem::skill_limit(60)) &&
              p.base_skill[form][3] == GameSystem::skill_limit(60) && p.base_skill[form][2] == 100, "a skill up to her level's limit");
    check(applied(g.run("level 8", K::set_level, 8, form, kHolds), 8) && p.base_level[form] == 8 &&
              p.base_exp[form] == GameSystem::level_start_exp(8) && p.base_skill[form][3] == GameSystem::skill_limit(8),
          "lower: the level at once and her skills down to its limit");
    check(applied(g.run("boost 4 to 77", K::boost, form, 4, 77), 77) && p.base_upcnt[form][4] == 77, "a boost");
    own("all of it");
    check(p.stats.species == 0 && p.stats.level == 12 && p.stats.skill[3] == 40 && p.upcnt[4] == 0 && p.base_level[0] == 12,
          "the form in use as it was");
}

// She is in use: the running values, then her row; her actor's own row (Agumon) never.
void in_use(Game& g) {
    auto& p = g.p;
    g.put(0, 12, 40);
    g.put(form, 30, 100);
    const int hp = p.max_hp;
    using K = StaffOpKind;
    check(applied(g.run("in use: level 40, the owner's rule", K::set_level, 40, form, kHolds), 30) && p.stats.level == 30 &&
              p.stats.exp == GameSystem::level_start_exp(40) && p.base_exp[form] == p.stats.exp, "higher: only the EXP");
    check(applied(g.run("in use: level 50 now", K::set_level, 50, form, kNow), 50) && p.stats.level == 50 && p.base_level[form] == 50 &&
              p.max_hp > hp && p.hp == p.max_hp, "now: the level-up at once, the status with it");
    check(applied(g.run("in use: skill 6 to 1000", K::skill, form, 6, 1000), 1000) &&
              p.stats.skill[6] == p.base_skill[form][6], "a skill, kept in her row too");
    const int strength = p.stats.tsuyosa;
    check(applied(g.run("in use: boost 2 to 25", K::boost, form, 2, 25), 25) && p.upcnt[2] == 25 && p.base_upcnt[form][2] == 25 &&
              p.stats.tsuyosa > strength, "a boost, and the status with it");
    check(applied(g.run("in use: level 20", K::set_level, 20, form, kHolds), 20) && p.stats.level == 20 && p.base_level[form] == 20 &&
              p.stats.skill[6] == GameSystem::skill_limit(20) && p.stats.skill[6] < 1000 && p.hp <= p.max_hp, "lower: at once, her skills down to its limit");
    check(p.base_level[0] == 12 && p.base_skill[0][6] == 40 && p.base_upcnt[0][2] == 0, "her actor's own row as it was");
    // Form 0 while she is in use: Agumon's own row, never hers.
    check(applied(g.run("in use: form 0 to level 25", K::set_level, 25, 0, kNow), 25) && p.base_level[0] == 25 && p.stats.level == 20 &&
              p.stats.species == form, "form 0 is Agumon's row");
    check(applied(g.run("in use: form 0 boost 1 to 9", K::boost, 0, 1, 9), 9) && p.base_upcnt[0][1] == 9 && p.upcnt[1] == 0, "and its boosts");
    p.base_isuse.erase(0);
    check(invalid(g.run("in use: form 0 not reached", K::set_level, 30, 0, kNow)) && p.base_level[0] == 25 && p.stats.level == 20,
          "a form nobody reached is not changed, whoever wears its figure");
    p.base_isuse[0] = 1;
    const auto saved = g.sys.make_record(g.engine, slot);
    check(saved.extra && saved.extra->active && saved.extra->level == 20 && saved.extra->upcnt[2] == 25 && saved.base_level[0] == 25,
          "the save holds what was changed");
}

// /settech uses the ordinary skill operation. The learned and playable MP
// lists must change at the same tick as the saved form, in both directions.
void tech_ranks(Game& g) {
    auto& p = g.p;
    const auto has = [&](int row) {
        return std::ranges::find(p.wazalist, row) != p.wazalist.end() &&
               std::ranges::find(p.real_wazalist, row) != p.real_wazalist.end();
    };
    constexpr int dorumon = 3, blast = 6;
    p.base_isuse[dorumon] = 1;
    g.put(dorumon, 61, 1);
    check(has(5), "Dorumon starts with Petty Ice");
    check(applied(g.run("Dorumon blast max", StaffOpKind::skill, dorumon, blast, 1580), 1580) &&
              has(8) && !has(5) && g.sys.make_record(g.engine, slot).base_skill[dorumon][blast] == 1580,
          "level 61 Blast advances Ice and saves the skill");
    g.put(form, 113, 1);
    const auto before = p.wazalist;
    check(applied(g.run("Kuzuhamon blast max", StaffOpKind::skill, form, blast, 2560), 2560) && has(29),
          "level 113 Blast learns the last Impact rank");
    const auto saved = g.sys.make_record(g.engine, slot);
    check(saved.extra && saved.extra->skill[blast] == 2560 && saved.base_skill[dorumon][blast] == 1580,
          "the two forms keep separate skill values");
    check(applied(g.run("Kuzuhamon blast down", StaffOpKind::skill, form, blast, 1), 1) &&
              p.wazalist == before && p.real_wazalist == before,
          "lowering Blast also removes the higher ranks immediately");
}

void refused(Game& g) {
    using K = StaffOpKind;
    auto& other = g.sys.players[0];
    const auto level = other.base_level[form];
    check(invalid(g.run("without the grant: level", K::set_level, 50, form, kNow, 0)) && invalid(g.run("without the grant: skill", K::skill, form, 1, 50, 0)) &&
              invalid(g.run("without the grant: boost", K::boost, form, 1, 50, 0)) && other.base_level[form] == level && !other.base_isuse.contains(form),
          "a member without the form has nothing to change");
    check(invalid(g.run("form 16 reached", K::form, form, 0, 0, 0)) && !other.base_isuse.contains(form), "no operation gives the form");
    check(invalid(g.run("form 17", K::set_level, 50, extra_forms::count, kNow)), "no form behind it");
    check(invalid(g.run("skill 0", K::skill, form, 1, 0)) && invalid(g.run("skill row 9", K::skill, form, 9, 5)) &&
              invalid(g.run("boost row 11", K::boost, form, 11, 5)) && invalid(g.run("level 1000", K::set_level, 1000, form, kNow)),
          "the limits of the others");
}
} // namespace

int main(int argc, char** argv) {
    try {
        const std::filesystem::path data = argc > 1 ? argv[1] : "";
        if (data.empty() || !std::filesystem::exists(data)) {
            std::cout << "extra_form_staff: skipped (no game data: DW4_TEST_DATA)\n";
            return 0;
        }
        Game game(data, argc > 2 && std::string(argv[2]) == "--trace");
        not_in_use(game);
        in_use(game);
        refused(game);
        tech_ranks(game);
        game.engine.set_online(OnlineRules{});
        std::cout << "extra_form_staff: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAILED: " << error.what() << '\n';
        return 1;
    }
}
