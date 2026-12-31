// What is counted of the enemies, with the game data: the hits' own port
// event (damage_dealt, engine/port_events.hpp) through the original's hit
// scripts, and the Digimon Lexicon's look at the picture
// (src/game/lexicon_sight.hpp). Neither changes the simulation.
// Usage: dw4_enemy_counts_tests DATA_ROOT (skipped without).
#include "lexicon_data.hpp"
#include "lexicon_sight.hpp"
#include "map_markers.hpp"
#include "run_tracker.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/extra_forms.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::game::LexiconSight;
using dw4::game::LocalSlots;
using ModelRam = ModelCtrlManager::ModelRam;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

constexpr int kGoburimon = 1; // the lexicon's number

// Abyss of Grief with two players on one screen, no wave running and one Goburimon where the test puts it.
struct World {
    Engine engine;
    GameSystem* sys{};
    ModelCtrlManager* models{};
    ModelRam* enemy{};
    std::array<dw4::PadSample, 4> pads{};
    std::vector<PortEvent> events;

    World(const std::filesystem::path& data, bool collecting) : engine(data) {
        engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_enemy_counts_test_cards");
        CardSetting none;
        none.mode = CardSetting::Mode::none;
        engine.set_card_setting(0, none);
        engine.set_card_setting(1, none);
        engine.cheats().fast_loading = true;
        sys = engine.get<GameSystem>();
        models = engine.get<ModelCtrlManager>();
        sys->direct_start = true;
        sys->players[0].joined = sys->players[1].joined = true;
        sys->ninzu = 2;
        pads[0].connected = pads[1].connected = true;
        engine.set_port_events(collecting);
        engine.request_stage("stag0102");
        for (int i = 0; i < 2000 && !(engine.stage_active() && !engine.loading() && models->player(0) && models->player(1)); ++i) step();
        step(240);
        check(engine.stage_active() && models->player(0) && models->player(1), "two players in Abyss of Grief");
        send("GENERATER", std::nullopt, -1, "RESET", {});
        for (const auto& ram : models->rams())
            if (ram->category == "ENEMY") ram->generated = false;
        enemy = models->find("e_goburi", 0);
        check(enemy != nullptr, "it has a Goburimon");
    }
    void step(int count = 1) {
        for (int i = 0; i < count; ++i) {
            engine.step(pads);
            if (!engine.held()) engine.traverse_scene();
            for (auto& event : engine.take_port_events()) events.push_back(std::move(event));
        }
    }
    void send(const char* category, std::optional<std::string_view> name, int index, const char* command, Packet packet) {
        const Messenger::PortOnly scope(engine.messenger());
        engine.messenger().send(engine, category, name, index, command, packet);
    }
    void make(int hp, float beside = 20.0f) {
        Packet packet;
        auto at = models->player(0)->node->matrix;
        at(3, 0) += beside;
        packet.matrices.push_back(at);
        packet.strings.emplace_back("SQ_ENTR");
        packet.ints = {1, hp};
        send("MODELCTRL", "e_goburi", 0, "GENERATE", std::move(packet));
        check(enemy->generated && enemy->hp == hp, "a Goburimon stands there");
    }
    // A player's weapon meets it (or something else) where it stands, for `strength`.
    void strike(int slot, int strength, const ModelRam* other = nullptr) {
        const ModelRam* target = other ? other : enemy;
        auto& stats = sys->players[std::size_t(slot)].stats;
        stats.meichuritsu = 100000;
        stats.tsuyosa = strength;
        const auto* player = models->player(slot);
        const auto& at = target->node->matrix;
        Packet packet;
        packet.ints = {10001, slot};
        packet.vectors = {Vec3f{at(3, 0) - 50, at(3, 1) - 50, at(3, 2) - 50}, Vec3f{at(3, 0) + 50, at(3, 1) + 50, at(3, 2) + 50}};
        packet.matrices.push_back(player->node->matrix);
        packet.strings.emplace_back(player->info_name);
        send("MODELCTRL", target->info_name, target->index, "CHKBULLET", std::move(packet));
        for (auto& event : engine.take_port_events()) events.push_back(std::move(event));
    }
    std::vector<PortEvent> hits() {
        std::vector<PortEvent> out;
        for (const auto& event : events)
            if (event.kind == PortEvent::Kind::damage_dealt) out.push_back(event);
        events.clear();
        return out;
    }
};

void hits(const std::filesystem::path& data) {
    World world(data, true);
    auto& enemy = *world.enemy;
    world.hits();
    world.make(400);
    int lost = 0, last = 0, strikes = 0;
    std::int64_t taken = 0;
    for (int i = 0; i < 4000 && enemy.hp > 0; ++i) {
        if (enemy.muteki == 0.0f) {
            const int before = enemy.hp, slot = strikes % 2;
            world.strike(slot, 60);
            const auto now = world.hits();
            if (enemy.hp != before) {
                ++strikes;
                check(now.size() == 1, "one event for a hit");
                const auto& e = now.front();
                check(e.slot == slot && e.text == "e_goburi" && e.value == before - enemy.hp && e.extra >= e.value, "who hit, what it took, what was shown");
                check(e.last == (enemy.hp == 0), "only the last one is the last");
                if (!e.last) check(e.extra == e.value, "what is shown is what was taken while enough is left");
                lost += before - enemy.hp;
                last += e.last ? 1 : 0;
                taken += e.value;
            }
        }
        world.step();
        check(world.hits().empty(), "nothing between the hits");
    }
    check(enemy.hp == 0 && strikes > 2 && last == 1 && lost == 400 && taken == 400, "the hits together are its HP: " + std::to_string(taken) + " in " +
                                                                                        std::to_string(strikes));
    // Hit again while it falls: nothing more is taken, and it does not fall twice.
    for (int i = 0; i < 20 && enemy.generated; ++i) {
        world.strike(0, 60);
        world.step();
    }
    for (const auto& e : world.hits()) check(e.value == 0 && !e.last, "a falling one loses nothing");
    // A structure is no enemy, also not one of the category ENEMY as the turrets are (a crate stands for them here).
    auto* crate = world.models->find("g_woodencasez01", 0);
    check(crate && crate->generated, "a crate stands there");
    crate->category = "ENEMY";
    const int whole = crate->hp;
    world.strike(0, 60, crate);
    check(crate->hp < whole && world.hits().empty(), "a structure gives no event");
    // One that /spawn made counts only for a local practice reading.
    for (int i = 0; i < 1200 && enemy.generated; ++i) world.step();
    check(!enemy.generated, "it is gone");
    world.make(400);
    enemy.staff_spawned = 1;
    for (int i = 0; i < 600 && enemy.hp == 400; ++i) {
        if (enemy.muteki == 0.0f) world.strike(0, 60);
        world.step();
    }
    int practice = 0;
    for (const auto& event : world.events)
        if (event.kind == PortEvent::Kind::practice_damage && event.slot == 0) practice += event.value;
    check(enemy.hp < 400 && practice == 400 - enemy.hp && world.hits().empty(), "practice HP loss never reaches the boss results");
}

// The form beside the original's sixteen fights with an original actor's scripts: its hits and its defeats count as anybody's,
// also in the results after a boss, which know the player and no form.
void extra_form(const std::filesystem::path& data) {
    World world(data, true);
    auto& player = world.sys->players[0];
    player.base_isuse[extra_forms::kuzuhamon] = 1;
    world.sys->load_species(world.engine, 0, extra_forms::kuzuhamon);
    check(player.stats.species == extra_forms::kuzuhamon && player.digimon == extra_forms::actor, "the first player has the extra form");
    world.step(60);
    world.events.clear();
    world.make(400);
    dw4::game::RunTracker tracker;
    dw4::game::RunStep step{.stage = "dng101b1", .visit = 1, .live = true, .clean = true};
    step.members[0] = {true, 1, "Kim", true, true};
    step.members[1] = {true, 2, "Lee", true, true};
    std::int64_t taken = 0, best = 0;
    int last = 0, fell = 0;
    for (int i = 0; i < 4000 && fell == 0; ++i) {
        if (world.enemy->muteki == 0.0f && world.enemy->hp > 0) world.strike(0, 60);
        world.step();
        for (const auto& e : world.events) {
            if (e.kind == PortEvent::Kind::damage_dealt) {
                check(e.slot == 0 && e.text == "e_goburi", "the hit is the extra form's");
                taken += e.value;
                best = std::max<std::int64_t>(best, e.extra);
                last += e.last ? 1 : 0;
            } else if (e.kind == PortEvent::Kind::enemy_defeated) {
                check(e.slot == 0 && e.text == "e_goburi", "the defeat is the extra form's");
                ++fell;
            }
        }
        ++step.tick;
        check(!tracker.observe(step, world.events), "the run goes on");
        world.events.clear();
    }
    check(taken == 400 && last == 1 && fell == 1 && player.stats.species == extra_forms::kuzuhamon, "all its HP, one last hit, one defeat: " +
                                                                                                        std::to_string(taken));
    // (Its last blow was the boss's end.)
    const PortEvent end{PortEvent::Kind::boss_defeated, 0, 0, 0, "goburi", false};
    ++step.tick;
    const auto result = tracker.observe(step, std::span(&end, 1));
    check(result && result->rows.size() == 2, "the results have both players");
    const auto &hers = result->rows[0], &other = result->rows[1];
    check(hers.name == "Kim" && hers.counted && hers.damage == 400 && hers.defeated == 1 && hers.best_hit == best && best > 0, "the extra form's row: its damage, its defeat, its best hit");
    check(other.counted && other.damage == 0 && other.defeated == 0 && dw4::game::run_best(*result).damage == 1, "the other one's row stays empty, the gold is the extra form's");
}

void same_game(const std::filesystem::path& data) {
    // One after the other: the fights' random numbers are the process's, and every new engine starts them again.
    struct End {
        std::uint64_t exact, net;
        std::size_t hits, events;
    };
    const auto play = [&](bool collecting) {
        World world(data, collecting);
        world.make(400);
        for (int i = 0; i < 600; ++i) {
            if (i % 60 == 0 && world.enemy->hp > 0) world.strike(i / 60 % 2, 60);
            world.step();
        }
        const std::size_t events = world.events.size();
        return End{world.engine.fingerprint(), world.engine.net_fingerprint(), world.hits().size(), events};
    };
    const auto quiet = play(false), collecting = play(true);
    check(quiet.events == 0 && collecting.hits > 5, "one collects: " + std::to_string(collecting.hits));
    check(quiet.exact == collecting.exact && quiet.net == collecting.net, "the same game either way");
}

void sight(const std::filesystem::path& data) {
    World world(data, true);
    auto& engine = world.engine;
    auto& enemy = *world.enemy;
    LexiconSight sight;
    LocalSlots slots;
    // A second of live steps of one visit, the engine standing still: the look at its end.
    const auto look = [&](bool live = true) {
        std::vector<int> seen;
        for (int i = 0; i < 60; ++i) {
            check(seen.empty(), "one look a second");
            seen = sight.look(engine, slots, live, 1);
        }
        return seen;
    };
    const std::vector<int> found{kGoburimon}, nothing;
    // The stage's opening scene first.
    for (int i = 0; i < 3000 && dw4::game::map_scene(engine); ++i) world.step();
    check(!dw4::game::map_scene(engine), "the opening scene ends");
    check(look() == nothing, "nobody there");
    world.make(400);
    world.step(2);
    const auto before = engine.net_fingerprint();
    const auto exact = engine.fingerprint();
    check(look() == found, "a Goburimon beside the player");
    check(engine.net_fingerprint() == before && engine.fingerprint() == exact, "looking changes nothing");
    check(look(false) == nothing, "not while a stage loads");
    check(look() == found, "the seconds count live steps");
    for (int i = 0; i < 30; ++i) check(sight.look(engine, slots, true, 2).empty(), "a new visit starts a new second");
    check(look() == found, "back again: a second of its own");

    const auto hidden = [&](const char* why, auto change, auto back) {
        change();
        check(look() == nothing, why);
        back();
        check(look() == found, std::string(why) + ": over");
    };
    auto& m = enemy.node->matrix;
    const float x = m(3, 0);
    const auto sequence = enemy.seq_name;
    hidden("just outside the picture", [&] { m(3, 0) = x + 60.0f; }, [&] { m(3, 0) = x; });
    // Its feet below the picture, its body in it: it is in the picture.
    const float feet = m(3, 1);
    check(enemy.hit && !enemy.hit->boxes.empty(), "it has a body");
    float lowest = feet;
    while (look() == found) m(3, 1) = lowest -= 1.0f;
    const auto keep = enemy.hit;
    enemy.hit = nullptr;
    float feet_only = feet;
    for (m(3, 1) = feet; look() == found;) m(3, 1) = feet_only -= 1.0f;
    enemy.hit = keep;
    m(3, 1) = feet;
    check(lowest < feet_only - 3.0f && look() == found, "its body counts, not only its feet");
    hidden("far outside the picture", [&] { m(3, 0) = x + 5000.0f; }, [&] { m(3, 0) = x; });
    hidden("behind the camera", [&] { m(3, 1) += 20000.0f; }, [&] { m(3, 1) -= 20000.0f; });
    hidden("no HP", [&] { enemy.hp = 0; }, [&] { enemy.hp = 400; });
    for (const char* gone : {"SQ_DEAD", "SQ_DDMG", "SQ_HIDE", "SQ_SILENT"}) hidden(gone, [&] { enemy.seq_name = gone; }, [&] { enemy.seq_name = sequence; });
    hidden("not made", [&] { enemy.generated = false; }, [&] { enemy.generated = true; });
    hidden("made by /spawn", [&] { enemy.staff_spawned = 1; }, [&] { enemy.staff_spawned = 0; });
    hidden("no own player in it", [&] { slots = {LocalSlots::Mode::online, 3}; }, [&] { slots = {}; });
    // A talk or a window takes the picture's own layers away.
    const auto layer = [&](const char* how) {
        Packet packet;
        packet.strings = {"WN00", how};
        world.send("LAYERCTL", std::nullopt, -1, "SWITCH", std::move(packet));
    };
    hidden("a window is open", [&] { layer("CLR"); }, [&] { layer("SET"); });
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 2 || !std::filesystem::exists(argv[1])) {
            std::cout << "enemy_counts: skipped (no game data)\n";
            return 0;
        }
        hits(argv[1]);
        extra_form(argv[1]);
        same_game(argv[1]);
        sight(argv[1]);
        std::cout << "enemy_counts: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "enemy_counts: " << error.what() << '\n';
        return 1;
    }
}
