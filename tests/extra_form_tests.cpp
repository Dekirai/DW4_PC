// The extra form shares an actor with Agumon, never its progression. With
// game data, walk the actual Digi-Lab with pads and reload a card in memory.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/loot_box.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online_membership.hpp"
#include "dw4/engine/tick_state.hpp"
#include "dw4/lua4.hpp"
#include "dw4/save_data.hpp"
#include "../src/engine/subwnd_windows.hpp"
#include "../src/game/form_notice.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
using namespace dw4::engine;
namespace b = dw4::pad_button;
constexpr int form = extra_forms::kuzuhamon;

int checks{};
void check(bool ok, const std::string& message) {
    ++checks;
    if (!ok) throw std::runtime_error(message);
}

bool refused(auto action) {
    try { action(); } catch (const std::runtime_error&) { return true; }
    return false;
}

void independent_slots() {
    Engine engine{dw4::MountedResources{}};
    auto& sys = *engine.get<GameSystem>();
    auto& p = sys.players[0];
    p.base_isuse[0] = 1;
    p.stats.level = 8;
    p.stats.exp = GameSystem::level_start_exp(8);
    p.stats.skill[1] = 28;
    p.upcnt[4] = 9;
    sys.store_species(0);
    sys.load_species(engine, 0, form);
    check(p.stats.species == 0 && p.stats.level == 8 && !p.base_isuse.contains(form) && !playable_forms::reached(engine, 0, p, form) &&
          !sys.make_record(engine, 0).extra, "nobody has her without a finished story");
    check(sys.cheat_form(0, form) == -1 && !p.base_isuse.contains(form), "regular unlocks exclude private forms");
    p.base_isuse[form] = 0;
    p.base_level[form] = 99;
    sys.load_species(engine, 0, form);
    check(p.stats.species == 0 && loot_level(p, true) == 8, "a zero grant and stray progress confer no access");
    p.base_level[form] = 1;
    p.base_isuse[form] = 1; // (granted offline: story_form_tests.cpp)
    OnlineRules rules;
    rules.enabled = true;
    engine.set_online(rules);
    sys.load_species(engine, 0, form);
    check(!engine.extra_forms_enabled() && p.stats.species == 0 && !p.base_isuse.contains(form),
          "an offline grant conveys no online permission");
    engine.set_online({});
    p.base_isuse[form] = 1;
    check(playable_forms::reached(engine, 0, p, form) && sys.make_record(engine, 0).extra,
          "private grant persists even before the first change");
    sys.load_species(engine, 0, form);
    check(p.stats.species == form && p.digimon == extra_forms::actor && p.stats.level == 1 &&
          p.stats.exp == 0 && p.stats.skill[1] == 1 && p.upcnt[4] == 0, "new form starts independently");
    std::array args{dw4::Lua4Value::number(0)};
    std::vector<dw4::Lua4Value> out;
    check(sys.script_call(engine, "SYSgetPlayerDigimon", args, out) && out.size() == 1 &&
          out[0].as_number() == extra_forms::actor_source, "boot script gets a real actor row");
    p.stats.level = 17;
    p.stats.exp = GameSystem::level_start_exp(17) + 600;
    p.stats.skill[1] = 62;
    p.upcnt[4] = 25;
    sys.store_bit_chip(0);
    const int exp = p.stats.exp;
    check(sys.bit_chips[0].exp > 0 && sys.bit_chips[0].digimon == playable_forms::capsule_key(p), "capsule belongs to Kuzuhamon");
    sys.store_species(0);
    sys.load_species(engine, 0, 0);
    check(p.stats.level == 8 && p.stats.skill[1] == 28 && p.upcnt[4] == 9 &&
          sys.bit_chips[0].digimon != playable_forms::capsule_key(p), "same actor, separate stats and EXP capsule");
    check(loot_level(p, true) == 17 && loot_level(p, false) == 8, "best enabled form sets loot level");
    sys.load_species(engine, 0, form);
    check(p.stats.level == 17 && p.stats.exp == exp && p.stats.skill[1] == 62 && p.upcnt[4] == 25,
          "progress restored on the next change");
    sys.load_species(engine, 1, form);
    check(sys.players[1].stats.species == 0 && !sys.players[1].base_isuse.contains(form),
          "a grant is local to one character");
    sys.players[1].base_isuse[form] = 1;
    sys.load_species(engine, 1, form);
    check(sys.players[1].stats.species == form && sys.players[1].stats.level == 1 && sys.players[1].stats.skill[1] == 1,
          "other local player starts independently");
    sys.load_species(engine, 0, extra_forms::count);
    check(p.stats.species == form && p.stats.level == 17, "invalid form leaves player intact");
    check(subwnd::form_pages(16) == 2 && subwnd::form_pages(17) == 3 &&
          subwnd::form_lines(17, 1) == 8 && subwnd::form_lines(17, 2) == 1, "eight entries per page");
}

void online_grants() {
    std::vector<std::uint8_t> bytes;
    {
        Engine engine{dw4::MountedResources{}};
        auto& sys = *engine.get<GameSystem>();
        auto& p = sys.players[0];
        p.joined = p.stats.ready = true;
        p.digimon = extra_forms::actor;
        p.base_isuse[0] = 1;
        p.stats.level = 8;
        p.stats.exp = GameSystem::level_start_exp(8);
        const auto ordinary = sys.make_record(engine, 0);
        OnlineRules rules;
        rules.enabled = true;
        rules.present = 1;
        rules.equip_any = 1;
        engine.set_online(rules);
        engine.set_kuzuhamon(2, true);
        check(!engine.extra_forms_enabled() && !p.base_isuse.contains(form),
              "equipment permissions and absent slots cannot grant a form");
        engine.set_kuzuhamon(0, true);
        check(engine.extra_forms_enabled(0) && !engine.extra_forms_enabled(1) && playable_forms::granted(p),
              "the relay enables one character without relying on local assets");
        sys.apply_record(engine, 0, ordinary, false);
        check(playable_forms::granted(p) && p.stats.species != form, "the title grants a row on legacy records without selecting it");
        sys.load_species(engine, 0, form);
        p.stats.level = 15;
        p.stats.exp = GameSystem::level_start_exp(15);
        p.stats.skill[1] = 46;
        p.upcnt[4] = 12;
        const auto active = sys.make_record(engine, 0);
        check(active.extra && active.extra->active && active.extra->level == 15, "online record holds the trained form");
        sys.apply_record(engine, 0, active, false);
        check(p.stats.species == form && p.stats.skill[1] == 46, "authorized title reload before the database");
        const auto carry_bytes = encode_carry(engine.carry_player(0));
        auto carry = decode_carry(carry_bytes);
        check(carry.slot.base_level[form] == 15 && carry.slot.base_skill[form][1] == 46 &&
              carry.slot.base_upcnt[form][4] == 12 && encode_carry(carry) == carry_bytes,
              "the extended carry keeps independent progression");
        auto broken = carry_bytes;
        broken[7] &= 0x7f;
        check(refused([&] { (void)decode_carry(broken); }), "a carry must identify its extended layout");
        broken = carry_bytes;
        broken.push_back(1);
        check(refused([&] { (void)decode_carry(broken); }), "extended carries reject trailing bytes");
        auto mismatch = carry;
        mismatch.slot.digimon = "p_dorumon";
        check(!engine.online_join_player(2, mismatch, 0, kJoinSpawnEntrance, true) &&
              !engine.online_join_player(2, carry, 0) && engine.online().present == 1,
              "reject a mismatched actor and an unapproved carry before spawning");
        engine.set_kuzuhamon(0, false);
        check(!engine.extra_forms_enabled() && p.stats.species == 0 && p.stats.level == 8 &&
              !p.base_isuse.contains(form) && p.base_level[form] == 1 && !sys.make_record(engine, 0).extra,
              "revocation removes current and dormant progression without crediting Agumon");
        sys.apply_record(engine, 0, active, false);
        check(p.stats.species == 0 && p.stats.level == 8, "a saved private form cannot bypass revocation");
        auto travel = [&](std::string stage, const BarrierResult& barrier) {
            engine.request_stage(std::move(stage));
            engine.set_barrier(decode_barrier(encode_barrier(barrier)));
            for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step({});
            check(!engine.barrier_set(), "the barrier applied");
        };
        BarrierResult arrival;
        arrival.slot_map = {0, -1, -1, -1};
        arrival.co_arrivals.emplace_back(1, carry); // unauthorized copy of the same character
        arrival.co_arrivals.emplace_back(2, carry);
        arrival.rules.enabled = true;
        arrival.rules.kuzuhamon = 4;
        arrival.rules.equip_any = 1;
        travel("stagxx01", arrival);
        check(engine.online().present == 5 && engine.online().kuzuhamon == 4 && engine.online().equip_any == 1 &&
              !sys.players[1].joined && sys.players[2].stats.species == form && sys.players[2].stats.level == 15,
              "only the relay-approved co-arrival enters, with separate equipment and form permissions");
        p.base_isuse[form] = 1; // a stale or forged player row
        sys.load_species(engine, 0, form);
        check(p.stats.species == 0 && !sys.make_record(engine, 0).extra && !playable_forms::reached(engine, 0, p, form),
              "one member's form grant cannot authorize a different member");
        p.base_isuse.erase(form);
        bytes = engine.snapshot_bytes(SnapshotForm::raw);
        const auto state = decode_snapshot(bytes);
        check(state.extra_forms_enabled && state.online.kuzuhamon == 4 && state.online.equip_any == 1 &&
              encode_snapshot(state) == bytes, "the snapshot keeps both independent permission masks");
        BarrierResult home;
        home.decision = Decision::dissolve;
        home.own_slot = 2;
        home.rules.enabled = true;
        home.rules.kuzuhamon = 1;
        travel("stagml11", home);
        check(engine.online().present == 1 && engine.online().kuzuhamon == 1 && p.stats.species == form &&
              p.base_level[form] == 15 && !playable_forms::granted(sys.players[2]),
              "dissolve remaps both permission and personal progress to slot zero");
    }
    Engine restored{dw4::MountedResources{}};
    auto state = decode_snapshot(bytes);
    check(refused([&] { restored.restore(state); }) && refused([&] { restored.restore(state, 1); }),
          "a peer snapshot cannot authorize itself or a different slot");
    state.online.kuzuhamon = 1;
    check(refused([&] { restored.restore(state, 1); }), "a forged mask cannot hide another slot's active form");
    restored.restore(decode_snapshot(bytes), 4);
    const auto& guest = restored.get<GameSystem>()->players[2];
    check(guest.stats.species == form && guest.stats.level == 15 && guest.stats.skill[1] == 46 &&
          restored.extra_forms_enabled(2) && !restored.extra_forms_enabled(0), "trusted snapshot restores the authorized player");
    restored.online_remove_player(2);
    check(!restored.extra_forms_enabled() && !playable_forms::granted(guest) && guest.base_level[form] == 1,
          "a departed member leaves no permission or private progression");
}

// Verify the status screen and the real list used to cast a technique.
// The test has its own slot so it cannot change the lab player's gear.
void growth_and_techniques(Engine& engine, GameSystem& sys) {
    auto& p = sys.players[1];
    const auto previous = p;
    p.base_isuse[form] = 1;
    sys.load_species(engine, 1, form);
    const std::array<int, 7> initial{180, 110, 70, 120, 100, 90, 80};
    check(sys.form_stats(engine, 1, form) == initial, "Kuzuhamon starts with Cl-Angemon's mage profile");
    p.base_level[form] = 50;
    check(sys.form_stats(engine, 1, form) == std::array<int, 7>{4020, 5102, 425, 546, 561, 516, 470},
          "Kuzuhamon's level 50 growth without gear or boosts");
    struct Spell { int base, level, skill, points, last; };
    // Aura, Ice, Cure, Bolt, Impact, Cutter. Blast = 6, Heal = 7.
    for (const Spell spell : {Spell{45, 1, 7, 1, 1751}, {5, 12, 6, 1, 1971}, {60, 12, 7, 331, 1971},
                              {10, 23, 6, 661, 2191}, {25, 23, 6, 661, 2191}, {30, 34, 6, 991, 2411}}) {
        auto learned = [&](int level, int points, int rank = 0) {
            p.stats.skill.fill(1);
            p.stats.level = level;
            p.stats.skill[spell.skill] = points;
            sys.recalc_player(engine, 1);
            return std::find(p.wazalist.begin(), p.wazalist.end(), spell.base + rank) != p.wazalist.end();
        };
        if (spell.level > 1) check(!learned(spell.level - 1, spell.points), "level gate");
        check(!learned(spell.level, spell.points - 1), "skill gate");
        check(learned(spell.level, spell.points), "technique available at both thresholds");
        check(learned(100, spell.last, 4), "last technique rank");
    }
    p.stats.skill.fill(2191);
    sys.recalc_player(engine, 1);
    const auto knows = [&](int id) { return std::find(p.wazalist.begin(), p.wazalist.end(), id) != p.wazalist.end(); };
    check(knows(29) && !knows(54), "a trained Kuzuhamon has Impact and no Raise");
    p.stats.species = extra_forms::stat_source;
    sys.recalc_player(engine, 1);
    check(knows(54) && !knows(29), "Cl-Angemon still has Raise");
    p = previous;
}

void digi_lab(const std::filesystem::path& data) {
    auto game = std::make_unique<Engine>(data);
    auto& engine = *game;
    engine.set_card_setting(0, {CardSetting::Mode::none});
    engine.set_card_setting(1, {CardSetting::Mode::none});
    engine.cheats().fast_loading = true;
    auto& sys = *engine.get<GameSystem>();
    auto& p = sys.players[0];
    sys.direct_start = true;
    sys.ninzu = 1;
    p.joined = true;
    p.digimon = extra_forms::actor;
    engine.request_stage("stagml12");
    auto step = [&](std::uint32_t buttons = 0) {
        std::array<dw4::PadSample, 4> pads{};
        pads[0].connected = true;
        pads[0].buttons = buttons;
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
    };
    auto press = [&](std::uint32_t button, int wait = 50) {
        for (int i = 0; i < 3; ++i) step(button);
        for (int i = 0; i < wait; ++i) step();
    };
    auto cursor = [&](std::string_view name, int count) {
        for (const auto& menu : engine.get<SelectCtrlManager>()->open_selects())
            if (menu.name == name && menu.taking_input && menu.items == count) return menu.cursor;
        return -1;
    };
    auto confirm = [&] {
        press(b::a); // choose this form
        press(b::a); // first confirmation
        press(b::a); // message
        press(b::a); // second confirmation
    };
    auto decline_equipment = [&] {
        press(b::a, 90); // dismiss the result
        press(b::a);     // equip now?
        press(b::down);
        press(b::a, 90); // no
        check(cursor("i_messcr", 3) == 0, "lab returns to Digivolve");
    };
    auto entered = [&](std::string_view stage, std::uint64_t after) {
        for (int i = 0; i < 6000; ++i) {
            step();
            if (engine.loading() || !engine.stage_active() || engine.stage_name() != stage) continue;
            const auto* snapshot = engine.stage_snapshot();
            const auto* actor = engine.get<ModelCtrlManager>()->player(0);
            if (snapshot && snapshot->frame > after && actor && actor->generated) return true;
        }
        return false;
    };
    check(entered("stagml12", 0), "player entered stagml12");
    for (int i = 0; i < 240; ++i) step();
    check(engine.main_lobby() && !engine.demo().running() && engine.messenger().count("MODELCTRL", "i_messwn", 0) &&
          engine.messenger().count("SELECTCTRL", "i_messky", 0), "the lobby has the native message window");
    dw4::game::FormNotices::show(engine, 5);
    for (int i = 0; i < 90; ++i) step();
    const auto menus = engine.get<SelectCtrlManager>()->open_selects();
    check(engine.demo().running() == 1 && std::any_of(menus.begin(), menus.end(), [](const auto& menu) {
        return menu.name == "i_messky" && menu.taking_input;
    }), "the unlock dialog waits for the game's own confirm key");
    press(b::a, 90);
    check(!engine.demo().running() && engine.get<ModelCtrlManager>()->player(0)->control_enabled,
          "dismiss the unlock and return to the lobby");
    auto& db = *engine.get<DatabaseManager>();
    check(db.rows("shinka") == 16 && db.find_row("shinka", "MODEL_NAME", p.digimon) == 0, "retail table remains unmodified");
    growth_and_techniques(engine, sys);
    const auto description = subwnd::form_description(db, form);
    check(subwnd::form_name(db, form) == extra_forms::short_name &&
          description.starts_with("Stab Skills Specialist") && description.find("Impact") != std::string::npos &&
          description.find("Raise") == std::string::npos && db.number("shinka", extra_forms::stat_source, "STAB_GROW") == 130,
          "show the actual Stab specialty and the new technique");
    check(!sys.weapon_usable(engine, 0, form) && sys.form_stats(engine, 0, form) == std::array<int, 7>{},
          "ungranted forms have no equipment checks or stat preview");
    for (int f = 0; f < extra_forms::first; ++f) sys.cheat_form(0, f);
    Packet lab;
    lab.strings = {"LABO"};
    lab.ints = {0};
    engine.messenger().send(engine, "SUBWND", std::nullopt, -1, "GENERATE", lab);
    for (int i = 0; i < 150; ++i) step();
    check(cursor("i_messcr", 3) == 0, "the Digi-Lab opens");
    press(b::a, 90);
    press(b::right);
    press(b::right);
    check(cursor("i_stcursor01", 8) == 0 && !p.base_isuse.contains(form) && !sys.make_record(engine, 0).extra,
          "all retail unlocks leave only two pages and no private grant");
    press(b::b, 90);
    check(cursor("i_messcr", 3) == 0, "leave the original form list");
    p.base_isuse[form] = 1;
    engine.flags()[extra_forms::normal_finished_flag] = 1; // player 1's story
    const auto stats = sys.form_stats(engine, 0, form);
    check(stats == sys.form_stats(engine, 0, extra_forms::stat_source) && stats[1] > 0, "lab previews the mage's growth");
    check(sys.weapon_usable(engine, 0, form), "the starting weapon works at skill 1");
    press(b::a, 90);
    press(b::right);
    check(cursor("i_stcursor01", 8) == 0, "page two has eight entries");
    press(b::right);
    check(cursor("i_stcursor01", 1) == 0, "page three contains just the new form");
    press(b::a);
    press(b::b);
    check(cursor("i_stcursor01", 1) == 0 && p.stats.species == 0 && p.base_isuse.at(form) == 1,
          "cancel returns to page three without changing form");
    confirm();
    check(p.stats.species == form && p.digimon == extra_forms::actor && p.stats.level == 1,
          "confirmed the new form through the Digi-Lab");
    check(p.max_hp == stats[0] && p.max_mp == stats[1] && !p.wazalist.empty() &&
          p.wazalist.front() == db.number("shinka", extra_forms::stat_source, "TECH1"), "live stats and initial technique match");
    const auto* hand = p.device(p.power_socket[0]);
    check(hand && !p.stats.weapon_model.empty() && sys.weapon_equippable(engine, 0, p.power_socket[0]) &&
          subwnd::meets_equipment_requirements(engine, p, *hand), "auto-equip and the pause menu agree");
    check(!sys.device_equippable(engine, 0, ItemDevice{0, 276}), "unidentified weapon rejected");
    // A trained character for the save and the next two changes. Exercise
    // the actual level-up effect below, in a dungeon that has its models.
    p.stats.level = 2;
    p.stats.exp = GameSystem::level_start_exp(2);
    p.upcnt[4] = 2;
    p.stats.skill[1] = 9;
    sys.recalc_player(engine, 0);
    const auto record = sys.make_record(engine, 0);
    const auto file = dw4::save::write_file({}, std::span(&record, 1));
    const auto boxes = dw4::save::read_file(file);
    check(boxes && boxes->at(0).extra && boxes->at(0).extra->active, "active form persisted");
    sys.apply_record(engine, 1, boxes->at(0), false);
    const auto& restored = sys.players[1];
    check(restored.stats.species == form && restored.stats.level == 2 && restored.stats.skill[1] == 9 &&
          restored.upcnt[4] == 2 && restored.wazalist == p.wazalist && restored.max_mp == p.max_mp,
          "card load with the database present preserves the form");
    decline_equipment();
    press(b::a, 90);
    press(b::down); // Dorumon comes first, Agumon second
    confirm();
    check(p.stats.species == 0 && p.digimon == extra_forms::actor && p.stats.level == 1 && p.stats.skill[1] == 1,
          "Digi-Lab can return to Agumon despite sharing the actor");
    const auto dormant = sys.make_record(engine, 0);
    check(dormant.extra && !dormant.extra->active && dormant.extra->level == 2 && dormant.extra->upcnt[4] == 2,
          "Kuzuhamon progress persists after switching back");
    decline_equipment();
    press(b::a, 90);
    press(b::right);
    press(b::right);
    confirm();
    check(p.stats.species == form && p.stats.level == 2 && p.stats.skill[1] == 9, "choose the trained form again");
    decline_equipment();
    const auto departure = engine.frame();
    press(b::b); // exit
    press(b::a); // message
    press(b::a); // confirm departure
    check(entered("stagml12", departure) && p.stats.species == form && p.stats.level == 2 && !p.wazalist.empty() &&
          !p.stats.weapon_model.empty(), "the evolution scene returns the trained form to the lobby");
    engine.request_stage("dng101b1");
    check(entered("dng101b1", engine.frame()) && p.stats.species == form, "stage change preserves the form");
    p.stats.exp = p.stats.next_exp;
    check(sys.apply_level_ups(engine, 0) && p.base_level[form] == 3 && p.base_level[0] == 1 &&
          p.base_level[extra_forms::stat_source] == 1, "XP raises only this form");
    const auto skill = std::size_t(p.stats.weapon_skill_no);
    const int before = p.stats.skill.at(skill);
    for (int i = 0; i < 6000 && p.stats.skill[skill] == before; ++i) fight::skill_up(engine, 0, 0, 1, 1);
    check(p.base_skill[form][skill] == before + 1 && p.base_skill[0][skill] == 1, "weapon skill grows independently");

    OnlineRules rules;
    rules.enabled = true;
    rules.present = rules.kuzuhamon = 1;
    engine.set_online(rules);
    for (int n = 0; n < 600 && (!engine.state_safe() || !engine.membership_safe()); ++n) step();
    check(engine.state_safe(), "the online simulation reached a safe checkpoint");
    const auto tick = engine.save_tick_state();
    const auto hash = engine.tick_state_hash();
    engine.online_staff({1, 0, std::uint8_t(StaffOpKind::boost), -1, 4, 17});
    for (int n = 0; n < 600 && p.upcnt[4] != 17; ++n) step();
    check(p.upcnt[4] == 17 && p.base_upcnt[form][4] == 17 && p.base_upcnt[0][4] == 0,
          "a current-form staff op changes only the authorized progression row");
    engine.apply_tick_state(tick);
    check(engine.tick_state_hash() == hash && p.stats.species == form && p.upcnt[4] == 2,
          "the tick state restores the form, skills and progression deterministically");
    engine.set_kuzuhamon(0, false);
    check(refused([&] { engine.apply_tick_state(tick); }) && !engine.extra_forms_enabled(),
          "a captured checkpoint cannot regrant a revoked form");
    engine.apply_tick_state(tick, 1);
    const auto join = decode_carry(encode_carry(engine.carry_player(0)));
    check(!engine.online_join_player(1, join, 0) && engine.online_join_player(1, join, 0, kJoinSpawnEntrance, true) &&
          sys.players[1].stats.species == form && sys.players[1].stats.level == 3 && engine.online().kuzuhamon == 3,
          "an authorized JOIN spawns with the grant already applied");
    engine.online_remove_player(1);
    check(!engine.extra_forms_enabled(1) && engine.extra_forms_enabled(0), "removing a guest preserves only the host grant");
}
} // namespace

int main(int argc, char** argv) {
    try {
        independent_slots();
        online_grants();
        const char* data = argc > 1 && argv[1][0] ? argv[1] : std::getenv("DW4_TEST_DATA");
        if (data && *data) digi_lab(data);
        else std::cout << "extra forms: no game data, Digi-Lab walk skipped\n";
        std::cout << "extra forms: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "extra forms check " << checks << " failed: " << e.what() << '\n';
        return 1;
    }
}
