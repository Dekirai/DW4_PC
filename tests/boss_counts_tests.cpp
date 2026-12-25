// Every boss of the game once, with the game data: its own wave, its own hit
// and death scripts, and what the Digimon Lexicon (src/game/lexicon.hpp) and
// the results after a boss (src/game/run_tracker.hpp) count of it. A win
// counts, and once; the damage of the hits is the HP the boss lost; the
// results come once and name the place.
// Usage: dw4_boss_counts_tests DATA_ROOT [STAGE] (skipped without).
#include "lexicon.hpp"
#include "lexicon_data.hpp"
#include "run_tracker.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace dw4::engine;
using namespace dw4::game;
using ModelRam = ModelCtrlManager::ModelRam;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

struct Boss {
    const char* stage;
    const char* wave;  // the generator that makes it, or the mat that opens the fight; null: the stage's first scene does
    const char* model; // whose fall ends it
    int number;        // how many of it
    const char* ended; // boss_defeated's text; null: none ever comes
    const char* title; // of the results; null: none
    RunMoment moment = RunMoment::cheer;
};

constexpr Boss kBosses[] = {
    {"dng101b2", "GENE-08", "e_blosso", 1, "blosso", "Humid Cave"},
    {"dng102b3", "GENE-12", "e_mammos", 1, "mammos", "Cliff Dungeon"},
    {"stagbs01", nullptr, "f_apocaly", 1, "apocaly", "Apokarimon Space"},
    {"dng204b2", "GENE-13", "e_skulgrey", 1, "skulgrey", "Sand Labyrinth"},
    {"stag0202", "GENE-66", "e_arachne", 1, nullptr, nullptr},
    {"dng205b3", "GENE-15", "e_anomalo", 1, "anomalo", "Ancient Ruins"},
    {"stagbs02", nullptr, "f_belvam", 1, "belvam", "Demon Shift"},
    {"dng307b2", "GENE-11", "e_tonogeko", 1, "tonogeko", "Geko Path"},
    {"dng308b3", "matg19", "e_mecha4", 3, "mecha4", "Vine Tunnel"},
    {"dng309b4", "GENE-24", "e_diabolo", 1, "diabolo", "Vein"},
    {"stagbs03", nullptr, "f_luce", 1, "luce", "Hades Obelisk"},
    {"dng411b3", "GENE-23", "e_mecha5", 1, "mecha5", "Mecha Nest"},
    {"dng412b4", "GENE-21", "e_ldknight", 1, "ldknight", "Electro Mine"},
    {"stag0404", "GENE-17", "e_impdra", 1, nullptr, nullptr},
    {"stagbs06", nullptr, "f_devl3", 1, "devl3", "Zone X"},
    {"dngq1b2e", "GENE-06", "e_mammos", 1, "mammos", "Barbarian Cave", RunMoment::after_message},
    {"dngq4b2e", "GENE-11", "e_anomalo", 1, "anomalo", "Captive Dungeon", RunMoment::after_message},
    {"dngq7b2e", "GENE-22", "e_tonogeko", 1, "tonogeko", "Item Road", RunMoment::after_message},
    {"dngq8b3e", "GENE-22", "e_ldknight", 1, "ldknight", "Cursed Dungeon", RunMoment::after_message},
};

struct Fight {
    Engine engine;
    GameSystem* sys{};
    ModelCtrlManager* models{};
    std::array<dw4::PadSample, 4> pads{};
    LexiconCounter counter;
    RunTracker tracker;
    std::map<std::string, std::int64_t> book; // the lexicon's changes added up
    std::vector<RunResult> results;
    std::map<std::string, std::int64_t> dealt; // damage_dealt by model
    std::vector<std::string> defeated, ended;

    Fight(const std::filesystem::path& data, const char* stage) : engine(data) {
        engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_boss_counts_test_cards");
        CardSetting none;
        none.mode = CardSetting::Mode::none;
        engine.set_card_setting(0, none);
        engine.set_card_setting(1, none);
        engine.cheats().fast_loading = true;
        engine.cheats().god = true;
        sys = engine.get<GameSystem>();
        models = engine.get<ModelCtrlManager>();
        sys->direct_start = true;
        sys->players[0].joined = true;
        pads[0].connected = true;
        engine.set_port_events(true);
        engine.request_stage(stage);
        for (int i = 0; i < 2000 && !(engine.stage_active() && !engine.loading() && models->player(0)); ++i) step();
        check(engine.stage_active() && models->player(0), std::string(stage) + ": a player stands there");
    }
    void step() {
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
        count(engine.take_port_events());
    }
    // As the game does after every step (game_main.cpp), the gate open.
    void count(const std::vector<PortEvent>& events) {
        const bool live = !engine.loading() && engine.presenting() && engine.stage_active();
        const std::string stage(engine.stage_name());
        const std::uint64_t visit = engine.stage_snapshot() ? engine.stage_snapshot()->serial : 0;
        LexiconStep facts;
        facts.stage = stage;
        facts.visit = visit;
        facts.live = live;
        facts.local[0] = true;
        facts.now_unix = 1'766'000'000;
        for (const auto& change : counter.observe(facts, events, {})) book[change.key] += change.value;
        RunStep run;
        run.stage = stage;
        run.visit = visit;
        run.tick = engine.frame();
        run.live = live;
        run.clean = true;
        run.members[0] = {.present = true, .id = 1, .name = "Kim", .own = true, .here = true};
        if (stage.starts_with("dngq1")) run.quest_seconds = engine.counter(0);
        if (auto result = tracker.observe(run, events)) results.push_back(std::move(*result));
        for (const auto& event : events) {
            if (event.kind == PortEvent::Kind::damage_dealt) dealt[event.text] += event.value;
            if (event.kind == PortEvent::Kind::enemy_defeated) defeated.push_back(event.text);
            if (event.kind == PortEvent::Kind::boss_defeated) ended.push_back(event.text);
        }
    }
    void send(const char* category, std::optional<std::string_view> name, int index, const char* command, Packet packet) {
        const Messenger::PortOnly scope(engine.messenger());
        engine.messenger().send(engine, category, name, index, command, packet);
    }
    // The player's weapon meets the middle of each of its body boxes.
    void strike(const ModelRam& target) {
        auto& stats = sys->players[0].stats;
        stats.meichuritsu = 100000;
        stats.tsuyosa = 100000;
        const auto* player = models->player(0);
        const auto& m = target.node->matrix;
        std::vector<Vec3f> middles;
        if (target.hit)
            for (const auto& [lo, hi] : target.hit->boxes) {
                const float x = (lo.x + hi.x) * 0.5f, y = (lo.y + hi.y) * 0.5f, z = (lo.z + hi.z) * 0.5f;
                const auto world = [&](int j) { return x * m(0, j) + y * m(1, j) + z * m(2, j) + m(3, j); };
                middles.push_back({world(0), world(1), world(2)});
            }
        if (middles.empty()) middles.push_back({m(3, 0), m(3, 1), m(3, 2)});
        const int hp = target.hp;
        for (const auto& at : middles) {
            Packet packet;
            packet.ints = {10001, 0};
            packet.vectors = {Vec3f{at.x - 2, at.y - 2, at.z - 2}, Vec3f{at.x + 2, at.y + 2, at.z + 2}};
            packet.matrices.push_back(player->node->matrix);
            packet.strings.emplace_back(player->info_name);
            send("MODELCTRL", target.info_name, target.index, "CHKBULLET", std::move(packet));
            if (target.hp != hp) return;
        }
    }
};

void defeat(const std::filesystem::path& data, const Boss& boss) {
    Fight f(data, boss.stage);
    const std::string where = std::string(boss.stage) + " " + boss.model;
    // The stage's own opening first, so that its fades and scenes are over.
    for (int i = 0; i < 600; ++i) f.step();
    if (boss.wave && std::string_view(boss.wave).starts_with("mat")) {
        const auto middle = f.engine.get<MatCtrlManager>()->mat_centre(boss.wave);
        check(middle.has_value(), where + ": its mat");
        const auto stands = [&] {
            return std::any_of(f.models->rams().begin(), f.models->rams().end(), [&](const auto& ram) { return ram->generated && ram->info_name == boss.model; });
        };
        for (int i = 0; i < 3000 && !stands(); ++i) {
            auto& m = f.models->player(0)->node->matrix;
            m(3, 0) = middle->x, m(3, 1) = middle->y, m(3, 2) = middle->z;
            f.step();
        }
    } else if (boss.wave) {
        Packet packet;
        packet.strings.emplace_back(boss.wave);
        f.send("GENERATER", std::nullopt, -1, "START", std::move(packet));
    }
    std::int64_t lost = 0;
    const auto fallen = [&] { return std::count(f.defeated.begin(), f.defeated.end(), boss.model); };
    int steps = 0;
    // Whatever stands there and is of the enemies is struck, the boss's helpers too, until it is over.
    const auto over = [&] { return boss.ended ? !f.ended.empty() : fallen() >= boss.number; };
    for (; steps < 60000 && !over(); ++steps) {
        for (const auto& ram : f.models->rams()) {
            if (!ram->generated || !ram->node || ram->category != "ENEMY" || ram->hp <= 0 || ram->muteki != 0.0f) continue;
            if (ram->info_name != boss.model && std::string_view(ram->info_name).substr(0, 2) != "f_") continue;
            const int before = ram->hp;
            f.strike(*ram);
            if (ram->info_name == boss.model) lost += before - ram->hp;
        }
        f.step();
    }
    check(over(), where + ": it falls");
    check(fallen() == boss.number, where + ": it falls once, not " + std::to_string(fallen()) + " times");
    // Its end: message windows, the cheer, the chest.
    for (int i = 0; i < 1200; ++i) f.step();
    check(f.dealt[boss.model] == lost && lost > 0, where + ": the hits' damage is the HP it lost, " + std::to_string(f.dealt[boss.model]) + " and " +
                                                       std::to_string(lost));
    const auto* kind = lexicon_kind_of_model(boss.model);
    check(kind != nullptr, where + ": in the lexicon");
    const auto stat = [&](LexiconStat what) { return f.book[lexicon_key(what, kind->id)]; };
    check(stat(LexiconStat::wins) == 1, where + ": won once, not " + std::to_string(stat(LexiconStat::wins)) + " times");
    check(stat(LexiconStat::kills) == boss.number && stat(LexiconStat::fell) == boss.number, where + ": defeated " + std::to_string(stat(LexiconStat::kills)));
    check(stat(LexiconStat::first) > 0 && stat(LexiconStat::at_normal) == std::int64_t(1) << lexicon_place_of_stage(boss.stage), where + ": met here");
    if (boss.ended) check(f.ended == std::vector<std::string>{boss.ended}, where + ": one boss_defeated");
    else check(f.ended.empty(), where + ": it has no death script");
    if (!boss.title) {
        check(f.results.empty(), where + ": the field has no results");
    } else {
        check(f.results.size() == 1, where + ": one result, not " + std::to_string(f.results.size()));
        const auto& result = f.results.front();
        check(result.title == boss.title && result.moment == boss.moment && result.rows.size() == 1 && result.rows[0].counted,
              where + ": the results of " + result.title);
        check(result.rows[0].damage >= lost && result.rows[0].defeated >= boss.number && result.rows[0].best_hit > 0 && result.milliseconds > 0,
              where + ": they count it");
    }
    std::cout << "boss " << where << ": " << lost << " HP in " << steps << " steps, " << stat(LexiconStat::wins) << " win"
              << (f.results.empty() ? std::string() : ", results of " + f.results.front().title + " " + run_time_text(f.results.front().milliseconds)) << '\n';
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 2 || !std::filesystem::exists(argv[1])) {
            std::cout << "boss_counts: skipped (no game data)\n";
            return 0;
        }
        int failed = 0;
        for (const auto& boss : kBosses) {
            if (argc > 2 && std::string_view(argv[2]) != boss.stage) continue;
            try {
                defeat(argv[1], boss);
            } catch (const std::exception& error) {
                std::cerr << "boss_counts: " << error.what() << '\n';
                ++failed;
            }
        }
        if (failed) return 1;
        std::cout << "boss_counts: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "boss_counts: " << error.what() << '\n';
        return 1;
    }
}
