#include "dw4/engine/battle_variant.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/play_rule.hpp"
#include "dw4/engine/tick_state.hpp"

#include <array>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
using namespace dw4::engine;
using namespace dw4::engine::battle;
using Model = ModelCtrlManager::ModelRam;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void rules() {
    for (int d = 0; d < 4; ++d) {
        int count = 0;
        std::array<int, 64> seen{};
        for (std::uint64_t roll = 0; roll < 28800; ++roll) {
            const auto v = elite_roll(roll, d, 600, true);
            check(v.valid(), "valid generated state");
            check(!elite_roll(roll, d, 600, false).has(summon), "caller excluded on quest stages");
            if (!v.flags) continue;
            ++count;
            ++seen[v.flags];
            check(std::popcount(v.flags) == 1 + (d == 3), "distinct traits");
            check(v.reward() == (d == 3 ? 150 : 125), "bonus per trait");
            check(!label(v, 600, 600).empty(), "readable trait names");
        }
        check(count == std::array{900, 1200, 1800, 2400}[std::size_t(d)], "expected rare encounters");
        check(std::count_if(seen.begin(), seen.end(), [](int n) { return n > 0; }) == (d == 3 ? 15 : 6), "all trait combinations");
    }
    State bad;
    bad.flags = echo;
    check(!bad.valid() && !elite_roll(0, -1, 200, true).flags, "bad owner and difficulty");
    auto v = elite_roll(0, 0, 100, true);
    check(drain_hit(v, 1, 100, 4) == 1 && drain_hit(v, 90, 100, 100) == 10 &&
          drain_hit(v, 1, 100, 80) == 9 && drain_hit(v, 1, 100, 100) == 0, "bounded healing");
    auto shield = elite_roll(64, 0, 600, true);
    check(absorb(shield, 600, 600, 80, true, -1) == 40 && absorb(shield, 560, 600, 200, false, -1) == 140 &&
          absorb(shield, 420, 600, 10, true, -1) == 10, "shield is depleted once");
    const auto rage = elite_roll(96, 0, 600, true);
    check(!enraged(rage, 201, 600) && enraged(rage, 200, 600) && !enraged(rage, 0, 600), "berserk threshold");
    auto b = boss_state(1000, 1, 0);
    check(b.left == 40 && b.right == 40 && boss_state(1000, 4, 0).left == 70, "co-op guard durability");
    check(b.reward() == 100 && !danger(b, 5, 0, 0), "no premature alarm or bonus");
    b.clock = 30;
    check(danger(b, 10, 0, 10) == 30 && !danger(b, 33, 0, 0), "pulse");
    check(absorb(b, 900, 1000, 100, false, -1) == 60 && !b.left && b.right == 40 && b.clock == 180, "breaking a guard cancels");
    check(absorb(b, 800, 1000, 100, false, 0) == 125 && absorb(b, 400, 1000, 100, false, 0) == 100 &&
          absorb(b, 400, 1000, 100, false, 1) == 125, "weakness changes");
    b.pattern = 1;
    b.clock = kTell;
    check(!danger(b, 9, 0, 0) && danger(b, 45, 0, 0) && !danger(b, 70, 0, 0), "ring");
    b.pattern = 2;
    check(danger(b, 0, 0, 55) && !danger(b, 20, 0, 20) && !danger(b, 0, 22, 10), "cross");
    const Burst burst{10, 5, 80};
    check(danger(burst, 11, 5, 80) == kFuse && !danger(burst, 30, 5, 80), "delayed blast in world space");
}

void field(const std::filesystem::path& data) {
    auto game = std::make_unique<Engine>(data);
    auto& e = *game;
    e.set_card_root(std::filesystem::temp_directory_path() / "dw4_battle_variant_test_cards");
    auto& sys = *e.get<GameSystem>();
    auto& models = *e.get<ModelCtrlManager>();
    auto& p = sys.players[0];
    std::array<dw4::PadSample, 4> pads{};
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 1;
    e.set_online(rules);
    e.set_split_identity(0);
    e.cheats().fast_loading = true;
    e.cheats().play_rules = play_rule::kOnline;
    sys.direct_start = p.joined = pads[0].connected = true;
    sys.difficulty = 3;
    e.set_port_events(true);
    e.request_stage("stag0101");
    auto step = [&] {
        e.step(pads);
        if (!e.held()) e.traverse_scene();
    };
    for (int i = 0; i < 6000; ++i) {
        if (e.load_end_frame() && e.state_safe() && e.join_spawn_ready(0) && e.staff_safe(0, true)) break;
        pads[0].buttons = i > 300 && i % 40 < 3 ? dw4::pad_button::a : 0;
        step();
    }
    pads[0].buttons = 0;
    check(e.state_safe() && models.player(0), "field ready");
    Packet reset;
    e.messenger().send(e, "GENERATER", std::nullopt, -1, "RESET", reset);
    for (const auto& m : models.rams())
        if (m->category == "ENEMY") m->generated = false;
    auto* player = models.find(p.digimon, 0);
    auto* enemy = models.find("e_goburi", 0);
    check(player && player->node && enemy && enemy->node, "actors in field");
    const auto& db = *e.get<DatabaseManager>();
    int record = -1;
    for (int r = 0; r < db.rows("enemy"); ++r)
        if (db.text("enemy", r, "MODEL") == "e_goburi" && !db.number("enemy", r, "RARITY").value_or(0) &&
            db.number("enemy", r, "EXP").value_or(0) > 0) {
            record = r;
            break;
        }
    check(record >= 0, "ordinary Goburimon");
    auto generate = [&] {
        Packet enter;
        enter.matrices.push_back(player->node->matrix);
        enter.strings.emplace_back("SQ_ENTR");
        enter.ints = {record, 250};
        e.messenger().send(e, "MODELCTRL", enemy->info_name, enemy->index, "GENERATE", enter);
        check(enemy->generated && !enemy->battle.flags, "fresh work, no stale traits");
        enemy->seq_name = "SQ_WAIT";
        enemy->muteki = 0;
        enemy->control_enabled = true;
    };
    generate();
    const auto random = fight::generator();
    models.start_variant(e, *enemy, true);
    const auto variant = enemy->battle.flags;
    enemy->battle = {};
    models.start_variant(e, *enemy, true);
    check(variant == enemy->battle.flags && fight::generator() == random, "repeatable roll preserves RNG");
    bool found = false;
    for (unsigned seed = 0; seed < 256 && !found; ++seed) {
        enemy->battle = {};
        fight::generator().seed(seed);
        models.start_variant(e, *enemy, true);
        found = enemy->battle.elite();
    }
    fight::generator() = random;
    check(found && std::popcount(enemy->battle.flags) == 2, "live Ultimate Goburimon can roll two different traits");
    player->muteki = 0;
    p.hp = player->hp = p.max_hp;
    enemy->battle = elite_roll(128, 0, 250, true);
    const int hp = p.hp;
    check(models.variant_hit(e, *enemy, 0, 40, -1, false) == 40 && hp == p.hp, "melee not reflected");
    check(models.variant_hit(e, *enemy, 0, 40, -1, true) == 20 && p.hp < hp &&
          models.variant_hit(e, *enemy, 0, 40, -1, true) == 40, "projectile reflection and cooldown");
    auto strike = [&](Model& target) {
        p.stats.meichuritsu = 10000;
        p.stats.tsuyosa = 1000000;
        p.stats.chimeiritsu = 1000;
        const auto& at = target.node->matrix;
        Packet hit;
        hit.ints = {10001, 0};
        hit.vectors = {{at(3, 0) - 50, at(3, 1) - 50, at(3, 2) - 50}, {at(3, 0) + 50, at(3, 1) + 50, at(3, 2) + 50}};
        hit.matrices.push_back(player->node->matrix);
        hit.strings.emplace_back(player->info_name);
        e.messenger().send(e, "MODELCTRL", target.info_name, target.index, "CHKBULLET", hit);
    };
    enemy->battle = elite_roll(32, 0, 250, true);
    const int before = p.stats.exp;
    strike(*enemy);
    check(enemy->hp == 0 && models.bursts().size() == 1, "enemy hit script schedules blast");
    check(p.stats.exp - before == db.number("enemy", record, "EXP").value() * 312 / 100, "actual elite kill pays after Ultimate scaling");
    const auto hp_before = p.hp;
    const auto checkpoint = e.save_tick_state();
    const auto hash = e.net_fingerprint();
    auto run = [&] {
        for (int i = 0; i < kFuse; ++i) step();
        check(models.bursts().empty() && p.hp < hp_before && p.hp >= 1, "delayed chip damage");
        return e.net_fingerprint();
    };
    const auto after = run();
    e.apply_tick_state(checkpoint);
    e.set_port_events(false);
    check(e.net_fingerprint() == hash && models.bursts().size() == 1 && run() == after, "burst rollback replays exactly without observers");
    e.set_port_events(true);
    generate();
    enemy->battle = elite_roll(160, 0, 250, true);
    enemy->battle.clock = 1;
    models.update_slot(e, 9);
    Model* ally = nullptr;
    for (const auto& m : models.rams())
        if (m->generated && m->battle.has(echo)) ally = m.get();
    check(ally && ally->hp == 83 && ally->battle.parent == 1, "caller borrows a spare on a safe tile");
    const int exp = p.stats.exp;
    (void)e.take_port_events();
    ally->muteki = 0;
    ally->control_enabled = true;
    strike(*ally);
    check(ally->hp == 0 && p.stats.exp == exp, "echo gives no EXP");
    for (const auto& event : e.take_port_events())
        check(event.kind != PortEvent::Kind::enemy_defeated && event.kind != PortEvent::Kind::critical_hit &&
              event.kind != PortEvent::Kind::damage_dealt, "echo gives no combat credit");
    e.set_online({});
}

void story(const std::filesystem::path& data) {
    auto game = std::make_unique<Engine>(data);
    auto& e = *game;
    e.set_card_root(std::filesystem::temp_directory_path() / "dw4_battle_variant_test_cards");
    auto& sys = *e.get<GameSystem>();
    auto& models = *e.get<ModelCtrlManager>();
    std::array<dw4::PadSample, 4> pads{};
    sys.direct_start = sys.players[0].joined = pads[0].connected = true;
    sys.difficulty = 3;
    e.cheats().fast_loading = true;
    e.request_stage("dng101b2");
    for (int i = 0; i < 6000 && !e.load_end_frame(); ++i) {
        e.step(pads);
        if (!e.held()) e.traverse_scene();
    }
    auto* body = models.find("e_blosso", 0);
    check(e.load_end_frame() && body, "Blossomon arena");
    auto generate = [&] {
        Packet enter;
        enter.strings.emplace_back("SQ_ENTR");
        enter.ints = {1, 2000};
        e.messenger().send(e, "MODELCTRL", body->info_name, body->index, "GENERATE", enter);
    };
    generate();
    check(body->generated && body->battle.has(boss) && body->battle.left == 80, "solo Ultimate variant");
    sys.players[1].joined = true;
    generate();
    check(body->battle.left == 100 && body->battle.right == 100, "additional player strengthens guards");
    body->hp = body->max_hp - 1;
    body->battle.clock = 1;
    body->muteki = 0;
    body->frozen = false;
    body->control_enabled = true;
    models.update_slot(e, 9);
    check(body->battle.pattern == 1 && body->battle.clock == 315, "phase one repeats with co-op delay");
    body->hp = body->max_hp / 2;
    body->battle.clock = 1;
    body->muteki = 0;
    models.update_slot(e, 9);
    check(body->battle.pattern == 0 && body->battle.clock == 255, "phase two reverses rotation and speeds up");
    body->hp = body->max_hp / 4;
    body->battle.clock = 1;
    body->muteki = 0;
    models.update_slot(e, 9);
    check(body->battle.pattern == 1 && body->battle.clock == 195, "final phase");
    sys.difficulty = 2;
    generate();
    check(!body->battle.flags, "Very Hard remains unchanged");
}
} // namespace

int main(int argc, char** argv) {
    try {
        rules();
        if (argc > 1 && *argv[1]) {
            field(argv[1]);
            story(argv[1]);
        }
        std::cout << "battle variants: ok\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "battle variants: " << e.what() << '\n';
        return 1;
    }
}
