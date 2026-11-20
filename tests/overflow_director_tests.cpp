// Data Overflow, round O1a lane C: T7 of docs/SURVIVAL.md 14.1 (the
// director's unit tests). One program, one ctest entry per part:
//   offers   (no data)  eligibility, weights, never an empty window or the
//                       same offer twice, the Train caps, the plug points,
//                       Train waiting for its group's first technique, the
//                       resistance plugs' smaller weight, the test bot's
//                       priority
//   rng      (no data)  the director's own generator: a seed gives one
//                       stream, the system generator is not drawn by it;
//                       the story's generator survives a run engine
//   spawn    (data)     the Violet Ring's walkable cells, spawn points on
//                       them at the ring's distance (one in the picture at
//                       least visible_min away), the living count topped
//                       up to A(t), an encirclement that reuses the RAMs of
//                       the 16 farthest enemies and keeps their HP, the
//                       followers a walking player leaves behind brought
//                       back on its way
//   gap      (data)     a spawn point never closes the player's last way
//                       out (Tuning::keep_gap_until)
//   human    (data)     the human bot (bot=human): one seed, one run; it
//                       walks, stops at times, its Art defeats enemies
//   poison   (data)     4.8: a poison tick never takes the last HP and never
//                       ends the run; MRβ02's poison through the run's rule
//                       takes at most 10 % of MaxHP a poisoning
//   balance  (data)     14.3: no one-hit enemies (the worst hit of every
//                       family, its poison included, at its phase's
//                       expected levels, Corrupted included, measured with
//                       the run's damage-taken rule, at most 35 % of MaxHP),
//                       no wall at a phase change (a new phase's families
//                       hit at its start about as the phase before hit at
//                       its end), quick early kills of the start Art and
//                       TECH1, enough RAMs per phase, no Guardian family in
//                       the pools
//   finale   (data)     round O1b lane E (4.4, 6.5): a Guardian by
//                       guardian_first (the boss bar, the camera shake, A(t)
//                       halved, its clamp counted as guardian_clamps, its
//                       defeat and drops, the separate packages' scripts),
//                       the finale's quest timer and TIME UP, A(t)'s share
//                       and the HP factor per Guardian stage, the Awakening
//                       by a set skill (never under Tuning::awaken_level)
//                       with its burst, the Drain Ram through
//                       BLTgetDamageValue, the clear and the return gate
//   guardians (no data) also the late run of round DO balance: the soft
//                       defence (OverflowRules::soften), beta by the run
//                       time, hp_factor as main's until 9:00
// balance also checks the soft defence's floor: a geared form's worst hit
// under the full soft defence is at least 10^-(1 - beta) x the bare form's (a form geared to ten times
// its own DEF; beta 0.4: 0.25).
// `report` prints the balance table without failing (the tuning pass).
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/overflow.hpp"
#include "dw4/engine/overflow_director.hpp"
#include "../src/game/overflow_profile.hpp" // (the host's Plug Lab, give_plug_lab)

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4::engine;
using namespace dw4::engine::overflow;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

// ---------------------------------------------------------------------------
// offers
// ---------------------------------------------------------------------------
void offers() {
    check(train_cap(0) == 300 && train_cap(1) == 750 && train_cap(2) == 1250 && train_cap(3) == 1750 && train_cap(4) == 2500 && train_cap(9) == 2500,
          "the Train caps 300 > 750 > 1250 > 1750 > 2500");
    check(plug_points(1) == 12 && plug_points(20) == 50, "a Plug: 10 + 2 x run level");
    OfferState state;
    state.groups = {true, true, false}; // Agumon / Veemon in O1a: Blast and Heal
    auto eligible = eligible_offers(state);
    check(std::count_if(eligible.begin(), eligible.end(), [](const Offer& o) { return o.kind == OfferKind::forge && o.value == 2; }) == 1,
          "Forge 2 is open after Forge 1");
    check(std::count_if(eligible.begin(), eligible.end(), [](const Offer& o) { return o.kind == OfferKind::train; }) == 2,
          "Train for the form's two groups only");
    check(std::count_if(eligible.begin(), eligible.end(), [](const Offer& o) { return o.kind == OfferKind::plug; }) == 11, "every plug stat");
    std::uint64_t random = 12345;
    // The sure first Forge (the forge round of 05.11): the first line of each
    // of the first kForgeSure offers while Forge 1 is all the form has, the
    // other two lines by weight; not after them, not once a Forge is taken,
    // never for a form whose class has a single family.
    {
        OfferState sure = state;
        std::map<OfferKind, int> second;
        for (int i = 0; i < 3000; ++i) {
            sure.drawn = i % kForgeSure;
            const auto window = draw_offers(sure, random);
            check(window.size() == 3 && window[0] == Offer{OfferKind::forge, 2}, "the first Forge on the first line of the first offers");
            check(std::count_if(window.begin(), window.end(), [](const Offer& o) { return o.kind == OfferKind::forge; }) == 1, "one Forge line");
            ++second[window[1].kind];
        }
        check(second[OfferKind::train] > 0 && second[OfferKind::plug] > 0, "the other lines by weight");
        int forge_lines = 0;
        sure.drawn = kForgeSure;
        for (int i = 0; i < 2000; ++i) forge_lines += draw_offers(sure, random)[0].kind == OfferKind::forge ? 1 : 0;
        std::cout << "  offers: the first Forge on line 1 after the sure offers: " << forge_lines / 20.0 << " %\n";
        check(forge_lines > 500 && forge_lines < 1000, "after the first offers the Forge line is drawn by weight again (25 of 70)");
        sure.drawn = 0;
        sure.forge = 2;
        forge_lines = 0;
        for (int i = 0; i < 2000; ++i) forge_lines += draw_offers(sure, random)[0].kind == OfferKind::forge ? 1 : 0;
        check(forge_lines < 1000, "Forge 3 is not sure");
        sure.forge = 1;
        sure.forge_families = 1;
        for (int i = 0; i < 200; ++i) {
            const auto window = draw_offers(sure, random);
            check(std::none_of(window.begin(), window.end(), [](const Offer& o) { return o.kind == OfferKind::forge; }),
                  "no Forge for a class with one family");
        }
        sure.forge_families = 5;
        sure.forge_sure = 0;
        forge_lines = 0;
        for (int i = 0; i < 2000; ++i) forge_lines += draw_offers(sure, random)[0].kind == OfferKind::forge ? 1 : 0;
        check(forge_lines < 1000, "forge_sure 0: the balance round's draws");
    }
    // Draws: three different offers, by the weights (after the sure Forge).
    state.drawn = kForgeSure;
    std::map<OfferKind, int> lines;
    for (int i = 0; i < 4000; ++i) {
        const auto window = draw_offers(state, random);
        check(window.size() == 3, "a window has three lines");
        for (std::size_t a = 0; a < window.size(); ++a)
            for (std::size_t b = a + 1; b < window.size(); ++b) check(!(window[a] == window[b]), "never the same offer twice");
        for (const auto& offer : window) ++lines[offer.kind];
    }
    const double forge = double(lines[OfferKind::forge]) / 4000.0, train = double(lines[OfferKind::train]) / 4000.0;
    std::cout << "  offers: Forge in " << forge * 100 << " % of the windows, Train lines " << train << " a window, Plug lines "
              << double(lines[OfferKind::plug]) / 4000.0 << " a window\n";
    check(forge > 0.55 && forge < 0.85, "Forge comes often (25 of 70 by weight, first of three draws)");
    check(lines[OfferKind::plug] > 4000, "plugs take lines by their weight");
    // Spent: Forge 5, both groups at Train 4: only plugs, still three lines.
    OfferState spent = state;
    spent.forge = 5;
    spent.train = {4, 4, 0};
    for (int i = 0; i < 200; ++i) {
        const auto window = draw_offers(spent, random);
        check(window.size() == 3 && std::all_of(window.begin(), window.end(), [](const Offer& o) { return o.kind == OfferKind::plug; }),
              "no empty window: the plugs fill it");
    }
    // Train waits for its group's first technique (two levels ahead): Heal Lt
    // at run level 15 (Agumon's and Veemon's TECH3) shows no Train Heal at 2.
    OfferState early = state;
    early.unlock_level = {1, 15, 0};
    early.level = 2;
    auto none = eligible_offers(early);
    check(std::none_of(none.begin(), none.end(), [](const Offer& o) { return o.kind == OfferKind::train && o.value == kHealSkill; }) &&
              std::any_of(none.begin(), none.end(), [](const Offer& o) { return o.kind == OfferKind::train && o.value == kBlastSkill; }),
          "no Train Heal at level 2 for a Heal Lt of level 15, Train Blast for Fire");
    early.level = 13;
    none = eligible_offers(early);
    check(std::any_of(none.begin(), none.end(), [](const Offer& o) { return o.kind == OfferKind::train && o.value == kHealSkill; }),
          "Train Heal from two levels before Heal Lt");
    // A resistance plug weighs a quarter of a stat plug.
    {
        std::map<int, int> by_stat;
        std::uint64_t r = 99;
        for (int i = 0; i < 6000; ++i)
            for (const auto& offer : draw_offers(spent, r)) ++by_stat[offer.value];
        std::cout << "  offers: plug lines Strength " << by_stat[2] << ", Fire RES " << by_stat[7] << '\n';
        check(by_stat[7] * 2 < by_stat[2], "a resistance plug comes less often than a stat plug");
    }
    // The bot's priority: Forge, Train Blast, Train Heal, then Strength first.
    check(offer_priority({OfferKind::forge, 3}) < offer_priority({OfferKind::train, kBlastSkill}) &&
              offer_priority({OfferKind::train, kBlastSkill}) < offer_priority({OfferKind::train, kHealSkill}) &&
              offer_priority({OfferKind::train, kHealSkill}) < offer_priority({OfferKind::plug, 2}) &&
              offer_priority({OfferKind::plug, 2}) < offer_priority({OfferKind::plug, 0}),
          "the priority list");
    // The tables: the phase pools and their weights.
    for (int phase = 1; phase <= 4; ++phase) {
        const auto pool = phase_pool(phase);
        for (const auto& entry : pool)
            check(entry.row->phase <= phase && entry.weight == (entry.row->phase == phase ? 3.0f : 0.5f) * entry.row->weight, "pool weights");
    }
    check(phase_pool(4).size() == 21 && phase_pool(1).size() == 6, "21 families, six in phase 1");
}

// ---------------------------------------------------------------------------
// rng
// ---------------------------------------------------------------------------
void rng() {
    std::uint64_t a = 77, b = 77, c = 78;
    bool differ = false;
    for (int i = 0; i < 100; ++i) {
        const auto x = next_random(a), y = next_random(b), z = next_random(c);
        check(x == y, "one seed, one stream");
        differ = differ || x != z;
    }
    check(differ, "another seed, another stream");
    for (int i = 0; i < 1000; ++i) {
        const double u = next_unit(a);
        check(u >= 0.0 && u < 1.0, "next_unit in [0, 1)");
    }
    // The director's draws leave the system generator alone.
    auto& system = fight::generator();
    system.seed(SystemRandom::kBootSeed);
    const SystemRandom before = system;
    OverflowDirector director(RunConfig{});
    OfferState state;
    state.groups = {true, false, false};
    std::uint64_t random = 9;
    for (int i = 0; i < 100; ++i) (void)draw_offers(state, random);
    check(system == before, "offers and the director's own draws never touch fight::generator");
    // The story's generator across a run engine's construction: the host's
    // StoryRandomGuard (overflow_host tests it); here the reseed it guards against.
    {
        for (int i = 0; i < 99; ++i) (void)system();
        const SystemRandom story = system;
        {
            Engine run{dw4::MountedResources{}};
            check(!(system == story), "an Engine's construction reseeds the process-wide generator");
        }
        system = story; // (what the guard does)
        check(system == story, "and the story's state can be put back");
    }
}

// ---------------------------------------------------------------------------
// A headless run as the host makes it (overflow_run.cpp prepare_run_engine)
// ---------------------------------------------------------------------------
struct TestRun {
    std::unique_ptr<Engine> engine;
    std::shared_ptr<OverflowRules> rules;
    std::unique_ptr<OverflowDirector> director;
};

std::filesystem::path card_dir() {
    auto dir = std::filesystem::temp_directory_path() / "dw4_overflow_director_tests_cards";
    std::filesystem::create_directories(dir / "Card A");
    std::filesystem::create_directories(dir / "Card B");
    return dir;
}

TestRun start_run(const std::filesystem::path& data, RunConfig config, bool god) {
    TestRun run;
    run.engine = std::make_unique<Engine>(data);
    auto& engine = *run.engine;
    engine.set_card_root(card_dir());
    CardSetting none;
    none.mode = CardSetting::Mode::none;
    engine.set_card_setting(0, none);
    engine.set_card_setting(1, none);
    engine.cheats() = Cheats{};
    engine.cheats().fast_loading = true;
    engine.cheats().god = god;
    engine.set_port_events(false);
    run.rules = std::make_shared<OverflowRules>(RuleSet::run);
    const std::string form = config.form;
    const auto seed = config.seed;
    run.director = std::make_unique<OverflowDirector>(std::move(config));
    run.director->attach(engine, *run.rules);
    engine.set_overflow_rules(run.rules);
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    sys->players[0].digimon = form;
    sys->players[0].joined = true;
    for (std::size_t slot = 1; slot < sys->players.size(); ++slot) sys->players[slot].joined = false;
    sys->ninzu = 1;
    fight::generator().seed(seed);
    engine.request_stage("stagbs02");
    return run;
}

void run_step(TestRun& run, bool bot) {
    std::array<PadSample, 4> pads{};
    pads[0] = bot ? run.director->bot_pad(*run.engine) : run.director->filter_pad(*run.engine, dw4::host_pad_sample({}));
    run.engine->step(pads);
    if (!run.engine->held()) run.engine->traverse_scene();
}

void until_started(TestRun& run) {
    for (int i = 0; i < 4000 && run.director->run_steps() < 2; ++i) run_step(run, false);
    check(run.director->run_steps() >= 2, "the run started on the Violet Ring");
}

Vec3f position(const ModelCtrlManager::ModelRam& ram) {
    return ram.node ? Vec3f{ram.node->matrix(3, 0), ram.node->matrix(3, 1), ram.node->matrix(3, 2)} : Vec3f{};
}
float flat(const Vec3f& a, const Vec3f& b) { return std::hypot(a.x - b.x, a.z - b.z); }

bool living(const ModelCtrlManager::ModelRam& ram) {
    return ram.generated && ram.category == "ENEMY" && ram.hp > 0 && ram.seq_name != "SQ_ERAS" && ram.info_name.starts_with("e_");
}

// ---------------------------------------------------------------------------
// spawn
// ---------------------------------------------------------------------------
void spawn(const std::filesystem::path& data) {
    RunConfig config;
    config.seed = 3;
    config.offers = "priority";
    config.tuning.abilities = false; // (nothing dies: the living count is the spawner's)
    // (The mechanisms with the review round's crowd: A(t) = 14 + 3.2 a
    // minute, the refill unlimited, no way out kept; `gap` tests that rule.)
    config.tuning.alive_at = {14.0f, 30.0f, 46.0f, 62.0f, 78.0f};
    config.tuning.refill_at = {12.0f, 12.0f, 12.0f, 12.0f, 12.0f};
    config.tuning.keep_gap_until = 0;
    auto run = start_run(data, config, true);
    until_started(run);
    auto& engine = *run.engine;
    auto& director = *run.director;
    auto* models = engine.get<ModelCtrlManager>();
    const Vec3f centre = director.arena_centre();
    std::cout << "  spawn: arena centre (" << centre.x << ", " << centre.z << "), radius " << director.arena_radius() << '\n';
    check(director.arena_radius() > 95.0f && director.arena_radius() < 125.0f, "the Violet Ring: a circle of r about 115");
    check(director.walkable(centre.x, centre.z) && !director.walkable(centre.x + 140.0f, centre.z), "inside walkable, past the wall not");
    // Spawn points: on walkable cells, 40-60 units from the player.
    const Vec3f me = position(*models->player(0));
    int points = 0;
    for (int i = 0; i < 300; ++i) {
        Vec3f at;
        if (!director.sample_spawn_point(engine, 40.0f, 60.0f, i % 3 != 0, at)) continue;
        ++points;
        const float d = flat(at, me);
        check(d >= 39.0f && d <= 61.0f, "a ring point 40-60 units away (" + std::to_string(d) + ")");
        check(director.walkable(at.x, at.z), "a ring point on a walkable cell");
    }
    check(points >= 280, "the ring has room on the Violet Ring");
    // A point in the picture comes at least visible_min away (the review of
    // O1a: enemies entered next to the player): the slow walkers' 26-36 ring.
    int visible = 0, hidden = 0;
    for (int i = 0; i < 300; ++i) {
        Vec3f at;
        if (!director.sample_spawn_point(engine, 26.0f, 36.0f, i % 3 != 0, at, 40.0f)) continue;
        const float d = flat(at, me);
        if (on_screen(engine, {at.x, at.y + 5.0f, at.z})) {
            ++visible;
            check(d >= 39.0f, "a spawn in the picture is not next to the player (" + std::to_string(d) + ")");
        } else {
            ++hidden;
            check(d >= 25.0f && d <= 37.0f, "a hidden spawn keeps its ring (" + std::to_string(d) + ")");
        }
    }
    std::cout << "  spawn: 26-36 ring with visible_min 40: " << visible << " in the picture, " << hidden << " out of it\n";
    check(visible + hidden >= 280, "the near ring has room");
    // A(t): 14 + 3.2 a minute, two spawns every ten steps.
    for (int i = 0; i < 600; ++i) run_step(run, false);
    int alive = 0;
    for (const auto& ram : models->rams()) alive += living(*ram) ? 1 : 0;
    std::cout << "  spawn: after 10 s " << alive << " enemies (A = " << int(14 + 3.2 * 10.0 / 60.0) << ")\n";
    check(alive >= 13 && alive <= 15, "the living count tops up to A(t)");
    // An encirclement reuses the RAMs of the 16 farthest: the same RAMs live
    // after it, 16 of them about 45 units round the player.
    for (int i = 0; i < 1200; ++i) run_step(run, false);
    std::set<std::pair<std::string, int>> before, after;
    ModelCtrlManager::ModelRam* farthest = nullptr;
    {
        const Vec3f at = position(*models->player(0));
        for (const auto& ram : models->rams())
            if (living(*ram)) {
                before.insert({ram->info_name, ram->index});
                if (!farthest || flat(position(*ram), at) > flat(position(*farthest), at)) farthest = ram.get();
            }
    }
    // (A hurt enemy keeps its HP when it comes again: the farthest at half.)
    check(farthest != nullptr, "a living enemy");
    const std::pair<std::string, int> hurt{farthest->info_name, farthest->index};
    {
        const Messenger::PortOnly scope(engine.messenger());
        Packet half;
        half.ints.push_back(std::max(1, farthest->max_hp / 2));
        engine.messenger().send(engine, "MODELCTRL", farthest->info_name, farthest->index, "SETHP", half);
    }
    director.encircle_now(engine);
    // (Four a step: the 16 are placed within four steps, T8.)
    for (int i = 0; i < 5; ++i) run_step(run, false);
    const Vec3f here = position(*models->player(0));
    int ring = 0;
    double hurt_share = -1;
    for (const auto& ram : models->rams())
        if (living(*ram)) {
            after.insert({ram->info_name, ram->index});
            if (std::fabs(flat(position(*ram), here) - 45.0f) < 6.0f) ++ring;
            if (ram->info_name == hurt.first && ram->index == hurt.second) hurt_share = double(ram->hp) / double(std::max(1, ram->max_hp));
        }
    std::cout << "  spawn: encirclement: " << before.size() << " living before, " << after.size() << " after, " << ring
              << " on the 45-unit ring; the hurt one at " << hurt_share * 100.0 << " % of its HP\n";
    check(before.size() >= 14, "enough enemies for an encirclement");
    check(std::includes(before.begin(), before.end(), after.begin(), after.end()) && after.size() + 2 >= before.size(),
          "the encirclement made no new RAM");
    check(ring >= int(std::min<std::size_t>(before.size(), 16)) - 3, "the encircled enemies stand round the player");
    check(hurt_share > 0.4 && hurt_share < 0.6, "an encircled enemy keeps the HP it had (not healed)");
    // Left behind (4.3): a player who walks on leaves its followers behind;
    // they come again on its way. A standing player's followers come
    // closer and stay.
    const auto recycled_before = director.recycled();
    for (int i = 0; i < 900; ++i) run_step(run, false);
    const auto standing = director.recycled() - recycled_before;
    for (int i = 0; i < 900; ++i) {
        std::array<PadSample, 4> pads{};
        const float angle = float(i) * 0.01f;
        pads[0] = director.filter_pad(engine, dw4::host_pad_sample({0, 0, 0, {std::sin(angle), std::cos(angle)}, {}}));
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
    }
    const auto walking = director.recycled() - recycled_before - standing;
    std::cout << "  spawn: brought back in 15 s standing " << standing << ", walking " << walking << '\n';
    check(walking >= 8 && walking > 2 * standing, "a walking player's followers come again on its way");
}

// ---------------------------------------------------------------------------
// gap (the balance round of 05.11): a spawn never closes the last way out
// ---------------------------------------------------------------------------
void set_level(Engine& engine, int level);
int spawn_around(Engine& engine, const FamilyRow& row, int count, float ring);

// The sector (of eight, Tuning::keep_gap_until) of a point round `me`.
int sector_of(const Vec3f& me, const Vec3f& at) {
    const float angle = std::atan2(at.x - me.x, at.z - me.z) + 3.14159265f;
    return std::clamp(int(angle / (3.14159265f / 4.0f)), 0, 7);
}

void gap(const std::filesystem::path& data) {
    RunConfig config;
    config.seed = 6;
    config.offers = "priority";
    config.tuning.abilities = false;
    config.tuning.spawning = false;
    config.tuning.keep_gap_until = 1200 * 60;
    auto run = start_run(data, config, true);
    until_started(run);
    auto& engine = *run.engine;
    auto& director = *run.director;
    auto* models = engine.get<ModelCtrlManager>();
    const Vec3f me = position(*models->player(0));
    // Six of the eight sectors closed: a Goblimon in the middle of each at 25 units.
    const auto* row = family_row("e_goburi");
    check(row != nullptr, "Goblimon in the table");
    {
        const Messenger::PortOnly scope(engine.messenger());
        for (int k = 0; k < 6; ++k) {
            Packet find;
            engine.messenger().send(engine, "MODELCTRL", row->family, -1, "FIND_SPACE", find);
            check(!find.ints.empty(), "a free Goblimon RAM");
            const float a = -3.14159265f + (float(k) + 0.5f) * 3.14159265f / 4.0f;
            Packet generate;
            generate.vectors = {Vec3f{me.x + 25.0f * std::sin(a), me.y, me.z + 25.0f * std::cos(a)}, Vec3f{}};
            generate.strings.emplace_back(std::string("SQ_ENTR"));
            generate.ints = {row->record, 99999};
            engine.messenger().send(engine, "MODELCTRL", row->family, find.ints[0], "GENERATE", generate);
        }
    }
    for (int i = 0; i < 2; ++i) run_step(run, false);
    int points = 0, in_gap = 0;
    std::array<int, 8> by_sector{};
    for (int i = 0; i < 300; ++i) {
        Vec3f at;
        if (!director.sample_spawn_point(engine, 26.0f, 38.0f, false, at)) continue;
        ++points;
        const int s = sector_of(me, at);
        ++by_sector[std::size_t(s)];
        in_gap += s >= 6 ? 1 : 0;
    }
    std::cout << "  gap: six sectors closed, " << points << " spawn points, " << in_gap << " in the last way out (sectors 6-7)\n";
    check(points >= 250, "the spawner still finds points");
    check(in_gap == 0, "no spawn point closes the last way out");
    for (int k = 0; k < 6; ++k) check(by_sector[std::size_t(k)] > 0, "the closed sectors take the spawns");
}

// ---------------------------------------------------------------------------
// human (the balance round of 05.11): the human bot plays the same run for
// the same seed, walks, and flees from a near enemy late
// ---------------------------------------------------------------------------
void human(const std::filesystem::path& data) {
    std::vector<std::string> trails;
    for (int pass = 0; pass < 2; ++pass) {
        RunConfig config;
        config.seed = 7;
        config.bot = "human";
        config.offers = "newcomer";
        auto run = start_run(data, config, true);
        until_started(run);
        auto& engine = *run.engine;
        auto* models = engine.get<ModelCtrlManager>();
        std::string trail;
        float walked = 0.0f;
        Vec3f last = position(*models->player(0));
        int moving = 0;
        for (int i = 0; i < 2400; ++i) {
            std::array<PadSample, 4> pads{};
            pads[0] = run.director->human_pad(engine);
            moving += (std::fabs(pads[0].left.x) + std::fabs(pads[0].left.y)) > 0.05f ? 1 : 0;
            engine.step(pads);
            if (!engine.held()) engine.traverse_scene();
            const Vec3f at = position(*models->player(0));
            walked += flat(at, last);
            last = at;
            if (i % 60 == 59) {
                char text[64];
                std::snprintf(text, sizeof text, "%.2f,%.2f;", double(at.x), double(at.z));
                trail += text;
            }
        }
        std::cout << "  human: pass " << pass + 1 << ": walked " << walked << " units in 40 s, the stick moved in " << moving
                  << " of 2400 steps, level " << run.director->level(engine) << ", " << run.director->defeats() << " defeats\n";
        check(walked > 300.0f, "the human bot walks");
        check(moving > 1200 && moving < 2400, "it walks most of the time and stops at times");
        check(run.director->defeats() > 0, "its Art defeats enemies");
        trails.push_back(trail);
    }
    check(trails[0] == trails[1], "one seed, one run of the human bot");
}

// ---------------------------------------------------------------------------
// poison (4.8): the run's poison rule on the run's engine
// ---------------------------------------------------------------------------

void poison(const std::filesystem::path& data) {
    RunConfig config;
    config.seed = 4;
    config.offers = "priority";
    config.tuning.abilities = false;
    config.tuning.spawning = false;
    config.tuning.time_scaling = false;
    auto run = start_run(data, config, false);
    until_started(run);
    auto& engine = *run.engine;
    auto* sys = engine.get<GameSystem>();
    auto* models = engine.get<ModelCtrlManager>();
    // A tick never takes the last HP: 5 HP, a poison of 50 a tick, 8 ticks.
    auto& player = sys->players[0];
    auto* self = models->find(player.digimon, 0);
    check(self != nullptr, "the run's player");
    self->hp = player.hp = 5;
    {
        const Messenger::PortOnly scope(engine.messenger());
        Packet poison;
        poison.ints = {7 * 120, 50};
        engine.messenger().send(engine, "MODELCTRL", player.digimon, 0, "SETPOISON", poison);
    }
    for (int i = 0; i < 1200; ++i) run_step(run, false);
    std::cout << "  poison: 5 HP and 8 ticks of 50: " << self->hp << " HP left, outcome " << int(run.director->outcome()) << '\n';
    check(self->hp == 1 && player.hp == 1, "poison never takes the last HP in a run");
    check(run.director->outcome() == Outcome::none, "and never ends the run");
    // MRβ02's poison (eneatk 29, KOUKARANK 3, 2700 frames) through the hit
    // rule: level 25 at 10:00's damage factor, six of them round the player
    // (the player healed every second so it lives on).
    set_level(engine, 25);
    run.rules->damage.taken_factor = run.director->damage_factor(10.0);
    const auto* row = family_row("e_mecha2");
    check(row != nullptr, "MRβ02 in the table");
    // (Its poison is a shot from range: half of them near, half farther.)
    spawn_around(engine, *row, 5, 12.0f);
    spawn_around(engine, *row, 5, 28.0f);
    for (int i = 0; i < 3600; ++i) {
        if (i % 60 == 0) self->hp = player.hp = player.max_hp;
        run_step(run, false);
    }
    std::cout << "  poison: MRβ02 x10 for 60 s: " << run.director->poisonings() << " poisonings, the largest "
              << run.director->highest_poison() * 100.0 << " % of MaxHP\n";
    check(run.director->poisonings() > 0, "MRβ02 poisons");
    check(run.director->highest_poison() <= 0.1001, "one poisoning takes at most 10 % of MaxHP");
}

// ---------------------------------------------------------------------------
// balance (14.3)
// ---------------------------------------------------------------------------
// The expected levels at the phases' starts and at the run's end (14.3):
// the medians of the kite bot's T6 runs (the forge round of 05.11, Agumon
// and Veemon: 15-16 at 5:00, 23-25 at 10:00, 31 at 15:00, 35 at 20:00 and
// 38 at the run's end, 25:00; the balance round of 05.11 15 / 24 / 31 and 36
// at its end, 20:00; the review round's 15 / 25 / 32 / 40, 4.5's estimate 12
// / 22 / 32 / 40). A slow run meets a phase a few levels lower, where a
// Corrupted enemy's critical hit can pass 35 %: the run's clamp takes it.
constexpr int kLevelAt[5] = {1, 15, 24, 31, 38};
// No wall at a phase change (the review of O1a): see balance().
constexpr double kWallStep = 3.0, kStartShare = 0.16;

void set_level(Engine& engine, int level) {
    auto* sys = engine.get<GameSystem>();
    auto& player = sys->players[0];
    player.stats.level = level;
    sys->recalc_player(engine, 0);
    player.hp = player.max_hp;
    // (The model keeps its own MaxHP, as apply_level_ups sets it: the hit script reads it.)
    if (auto* self = engine.get<ModelCtrlManager>()->find(player.digimon, 0)) {
        self->max_hp = player.max_hp;
        self->hp = player.hp;
    }
}

int spawn_around(Engine& engine, const FamilyRow& row, int count, float ring) {
    auto* models = engine.get<ModelCtrlManager>();
    const Vec3f me = position(*models->player(0));
    int made = 0;
    const Messenger::PortOnly scope(engine.messenger());
    for (int k = 0; k < count; ++k) {
        Packet find;
        engine.messenger().send(engine, "MODELCTRL", row.family, -1, "FIND_SPACE", find);
        if (find.ints.empty()) break;
        const float a = 6.2831853f * float(k) / float(count);
        Packet generate;
        generate.vectors = {Vec3f{me.x + ring * std::sin(a), me.y, me.z + ring * std::cos(a)}, Vec3f{}};
        generate.strings.emplace_back(std::string("SQ_ENTR"));
        generate.ints = {row.record, 99999};
        engine.messenger().send(engine, "MODELCTRL", row.family, find.ints[0], "GENERATE", generate);
        Packet on;
        engine.messenger().send(engine, "MODELCTRL", row.family, find.ints[0], "ONCTRL", on);
        ++made;
    }
    return made;
}

void remove_enemies(Engine& engine) {
    auto* models = engine.get<ModelCtrlManager>();
    const Messenger::PortOnly scope(engine.messenger());
    for (const auto& ram : models->rams())
        if (ram->generated && ram->category == "ENEMY" && ram->info_name.starts_with("e_")) {
            Packet p;
            engine.messenger().send(engine, "MODELCTRL", ram->info_name, ram->index, "REMOVE", p);
        }
}

void balance(const std::filesystem::path& data, bool report) {
    // Static: no Guardian family in a pool (4.2), enough RAMs per phase (measured below).
    for (const char* guardian : {"e_blosso", "e_mammos", "e_skulgrey", "e_anomalo", "e_tonogeko", "e_diabolo", "e_ldknight"})
        check(!family_row(guardian), std::string("no Guardian family in the pools: ") + guardian);
    bool failed = false;
    std::string first_failure;
    for (const char* form : {"p_agumon", "p_vmon", "p_girumon", "p_dorumon"}) {
        RunConfig config;
        config.form = form;
        config.seed = 5;
        config.offers = "priority";
        config.tuning.spawning = false;
        config.tuning.abilities = false;
        config.tuning.time_scaling = false;
        auto run = start_run(data, config, true);
        until_started(run);
        auto& engine = *run.engine;
        auto& rules = *run.rules;
        auto* db = engine.get<DatabaseManager>();
        auto* sys = engine.get<GameSystem>();
        auto* models = engine.get<ModelCtrlManager>();
        rules.damage.hit_clamp = 100.0f; // (measure the raw hits: the clamp must never be needed)
        // Enough RAMs: every phase's pool >= its highest A(t) + 28 (a surge and an encirclement).
        if (std::string(form) == "p_agumon") {
            std::map<std::string, int> rams;
            for (const auto& ram : models->rams()) ++rams[ram->info_name];
            // (A phase's highest A(t): its end's knot, at most the cap.)
            const Tuning tuning;
            int highest[5] = {0, 0, 0, 0, 0};
            for (int p = 1; p <= 4; ++p) highest[p] = std::min(tuning.alive_cap, int(OverflowDirector::knots(tuning.alive_at, 5.0 * p)));
            for (int phase = 1; phase <= 4; ++phase) {
                int total = 0;
                for (const auto& entry : phase_pool(phase)) total += rams[entry.row->family];
                std::cout << "  balance: phase " << phase << " pool " << total << " RAMs (needs " << highest[phase] + 28 << ")\n";
                check(total >= highest[phase] + 28, "enough RAMs for phase " + std::to_string(phase));
            }
        }
        // Quick early kills (the median roll): the start Art (x 2.5) and TECH1 Petty at levels 1 and 12.
        for (const int level : {1, 12}) {
            set_level(engine, level);
            const auto& stats = sys->players[0].stats;
            const int skill = level == 1 ? 1 : 150;
            const int tech_skill = level == 1 ? 1 : 150;
            const double minutes = level == 1 ? 0.0 : 4.0; // (the warm-up HP: x 0.6 until 4:00, then rising to x 1 at 6:00)
            const int tech = db->number("shinka", stats.species, "TECH1").value_or(0);
            for (const auto& row : family_table()) {
                if (row.phase != 1) continue;
                const double hp = double(db->number("enemy", row.record, "HPMAX").value_or(1)) * run.director->hp_factor(minutes);
                const int mamori = db->number("enemy", row.record, "MAMORI").value_or(1);
                const double art = double(stats.tsuyosa * 6 + skill * 4) / double(mamori) * 2.5 * double(art_class_factor(form));
                const int spirit = db->number("enemy", row.record, "SEISHIN").value_or(1);
                static const char* resist[] = {"RES_FIRE", "RES_ICE", "RES_THUNDER", "RES_DARK"};
                const std::string f(form);
                const int element = f == "p_agumon" ? 0 : f == "p_vmon" ? 2 : f == "p_girumon" ? 3 : 1; // (fire, thunder, dark, ice)
                const int res = db->number("enemy", row.record, resist[element]).value_or(0);
                const double technique =
                    double(stats.kashikosa * 10 + tech_skill * 5 + 160 * 20) / double(spirit) * double(1000 - res) / 1000.0 * 1.15;
                const int art_hits = int(std::ceil(hp / std::max(1.0, art))), tech_hits = int(std::ceil(hp / std::max(1.0, technique)));
                if (report)
                    std::printf("  kills %s L%d %-11s HP %5.0f Art %5.1f (%d hits) TECH1 %5.1f (%d)\n", form, level, row.family, hp, art, art_hits,
                                technique, tech_hits);
                // (A family that resists the form's element by half or more
                // stays the element's own rule: Sukamon against Fire.)
                if (art_hits > 2 || (tech_hits > 2 && res < 500)) {
                    failed = true;
                    if (first_failure.empty()) first_failure = std::string(form) + " needs more than two hits for " + row.family;
                }
                (void)tech;
            }
        }
        // No one-hit enemies: each family at its phase's start and end level
        // with the time factor there, Corrupted x 1.5 on top. (A hit's share
        // includes the whole of the poison it left.) And no wall at a phase
        // change: a new phase's families hit at its start at most
        // kWallStep times what the phase before hit at its end, and no
        // walking family of phase 2-4 more than kStartShare at its start
        // (the review of O1a: phase 2 ended near 3 %, phase 3 began at
        // 16-21 %, and every run ended in its first two minutes).
        std::array<std::array<double, 2>, 5> phase_worst{};
        for (int phase = 1; phase <= 4; ++phase)
            for (int end = 0; end < 2; ++end) {
                const int level = kLevelAt[phase - 1 + end];
                // (Phase 4 ends with the run: 25:00 since the forge round.)
                const double minutes =
                    phase == 4 && end ? double(Tuning{}.end_steps) / 3600.0 - 0.01 : 5.0 * double(phase - 1 + end) - (end ? 0.01 : 0.0);
                set_level(engine, level);
                rules.damage.taken_factor = run.director->damage_factor(minutes);
                {
                    // (The near and far factors of that time: the larger of the two for
                    // every hit, the ranged families shoot from 12 units here.)
                    const Tuning tuning;
                    const float range = std::max(OverflowDirector::knots(tuning.contact_at, minutes), OverflowDirector::knots(tuning.shot_at, minutes));
                    rules.damage.near_factor = rules.damage.far_factor = range;
                }
                for (const auto& row : family_table()) {
                    if (row.phase != phase) continue;
                    const int made = spawn_around(engine, row, 6, 12.0f);
                    for (int i = 0; i < 1500; ++i) run_step(run, false);
                    remove_enemies(engine);
                    for (int i = 0; i < 4; ++i) run_step(run, false);
                    const auto& by = run.director->hits_by_family();
                    const auto found = by.find(row.family);
                    const double share = found == by.end() ? 0.0 : found->second.second;
                    const int hits = found == by.end() ? 0 : found->second.first;
                    const double corrupted = share * double(OverflowRules{}.damage.corrupted_factor);
                    if (report || corrupted > 0.35)
                        std::printf("  hits %s phase %d %s L%2d x%.2f %-11s %2d spawned, %3d hits so far, worst %4.1f %% (Corrupted %4.1f %%)\n", form,
                                    phase, end ? "end  " : "start", level, double(rules.damage.taken_factor), row.family, made, hits, share * 100.0,
                                    corrupted * 100.0);
                    if (corrupted > 0.35) {
                        failed = true;
                        if (first_failure.empty()) first_failure = std::string(form) + ": " + row.family + " hits for more than 35 % of MaxHP";
                    }
                    if (!row.ranged) {
                        auto& worst = phase_worst[std::size_t(phase)][std::size_t(end)];
                        worst = std::max(worst, share);
                        if (phase >= 2 && end == 0 && share > kStartShare) {
                            failed = true;
                            if (first_failure.empty())
                                first_failure = std::string(form) + ": " + row.family + " hits for more than " + std::to_string(int(kStartShare * 100)) +
                                                " % at its phase's start";
                        }
                    }
                    // (Start over per family and level: the table keeps the worst.)
                    run.director->reset_hits_by_family();
                }
            }
        // The soft defence's floor (round DO balance, SURVIVAL.md 4.8): the
        // expected geared form at kLevelAt 24 / 31 / 38 (Brave Core beta from
        // Lv 22, gamma from 37; Armor Board +450, +930 from Lv 31; Pwr Up by
        // rank for Agumon and Guilmon) under the full soft defence takes at
        // least 10^-(1 - beta) x the bare form's worst hit (physical: DEF, magic: SPI): the hit of
        // a form at ten times its own DEF (revision 2, beta 0.4: 0.25; revision 1, 0.5: 0.3).
        {
            const Tuning tuning;
            auto& player = sys->players[0];
            const auto saved_devices = player.devices;
            const auto saved_main = player.main_slot, saved_sub = player.sub_slot;
            const auto saved_up = player.updata;
            for (const int level : {kLevelAt[2], kLevelAt[3], kLevelAt[4]}) {
                player.devices = saved_devices;
                player.main_slot = saved_main;
                player.sub_slot = saved_sub;
                player.updata = saved_up;
                set_level(engine, level);
                const auto bare = player.stats;
                ItemDevice core;
                core.type = 1;
                core.record = level >= 37 ? 2 : 1;
                core.flag = true;
                ItemDevice board;
                board.type = 2;
                board.record = 21;
                board.flag = true;
                board.value = level >= 31 ? 930 : 450;
                player.devices.push_back(core);
                player.main_slot[0] = int(player.devices.size()) - 1;
                player.devices.push_back(board);
                player.sub_slot[0] = int(player.devices.size()) - 1;
                const std::string f(form);
                if (f == "p_agumon" || f == "p_girumon") {
                    const int rank = level >= 38 ? 3 : level >= 31 ? 2 : 1;
                    const int force = level >= 38 ? 1750 : level >= 31 ? 1250 : 750; // (Train Force's caps by then)
                    player.updata[5] = force / 5 + db->number("pcTech", 80 + rank, "MAMORI").value_or(0);
                }
                sys->recalc_player(engine, 0);
                const auto geared = player.stats;
                const auto own = GameSystem::grown_stats(engine, geared.species, level, std::array<int, 11>{});
                rules.damage.soft = tuning.soft_beta;
                rules.damage.soft_def = own[3];
                rules.damage.soft_spi = own[5];
                rules.damage.soft_dex = own[6] * 101 / 100;
                ModelScriptContext hit;
                hit.name = player.digimon;
                hit.index = 0;
                hit.shooter_name = "e_ogre";
                hit.shooter = 0;
                const auto& soft = rules.soften(hit, geared);
                const double physical = double(bare.mamori) / double(soft.mamori), magic = double(bare.seishin) / double(soft.seishin);
                const double plain = double(bare.mamori) / double(geared.mamori);
                std::printf("  soft %s L%d: DEF bare %d geared %d soft %d (the hit x %.2f of the bare form's, x %.2f without the soft "
                            "defence), SPI %d / %d\n",
                            form, level, bare.mamori, geared.mamori, soft.mamori, physical, plain, bare.seishin, soft.seishin);
                const double soft_floor = std::pow(10.0, -(1.0 - double(tuning.soft_beta)));
                if (std::min(physical, magic) < soft_floor) {
                    failed = true;
                    if (first_failure.empty()) first_failure = std::string(form) + ": a geared form's hit under the soft defence is below 10^-(1 - beta) x the bare form's";
                }
                rules.damage.soft = 0.0f;
            }
            player.devices = saved_devices;
            player.main_slot = saved_main;
            player.sub_slot = saved_sub;
            player.updata = saved_up;
            sys->recalc_player(engine, 0);
        }
        for (int phase = 2; phase <= 4; ++phase) {
            const double before = phase_worst[std::size_t(phase - 1)][1], after = phase_worst[std::size_t(phase)][0];
            std::printf("  wall %s phase %d: the phase before ends at %4.1f %%, it starts at %4.1f %% (x%.1f)\n", form, phase, before * 100.0,
                        after * 100.0, before > 0 ? after / before : 0.0);
            if (after > kWallStep * before) {
                failed = true;
                if (first_failure.empty()) first_failure = std::string(form) + ": a wall at the start of phase " + std::to_string(phase);
            }
        }
    }
    if (!report) check(!failed, first_failure);
}

// ---------------------------------------------------------------------------
// finale (round O1b lane E, SURVIVAL.md 4.4 and 6.5): the Guardians, the
// finale, the Awakening and the return gate on the run's engine
// ---------------------------------------------------------------------------
bool generated(Engine& engine, std::string_view name) {
    for (const auto& ram : engine.get<ModelCtrlManager>()->rams())
        if (ram->generated && ram->info_name == name) return true;
    return false;
}

bool has_event(const OverflowDirector& director, const std::string& text) { return director.log_text().find(text) != std::string::npos; }

float view_change(const Mat4& a, const Mat4& b) {
    float most = 0.0f;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) most = std::max(most, std::fabs(a(r, c) - b(r, c)));
    return most;
}

void finale(const std::filesystem::path& data) {
    // (1) A Guardian by guardian_first: the scripts of the separate packages
    // (Engine::route_donor's scripts_only), the boss bar, the camera shake at
    // its entry, A(t)'s half, its clamp (guardian_clamps, not 14.2's clamp),
    // its defeat and its drops.
    {
        RunConfig config;
        config.seed = 5;
        config.offers = "priority";
        config.guardians = {"e_blosso", "e_skulgrey", "e_tonogeko"};
        config.tuning.guardian_first = 90;
        config.tuning.guardian_half_steps = 600;
        config.tuning.spawning = false;
        auto run = start_run(data, config, true);
        until_started(run);
        auto& engine = *run.engine;
        auto& director = *run.director;
        auto& rules = *run.rules;
        check(engine.has_script("bck_e_skulgrey.lua"), "SkullGreymon's bck_ script comes from its stage's main member (scripts_only)");
        check(engine.has_script("hit_e_tonogeko.lua"), "TonosamaGekomon's hit script comes from its stage's main member (scripts_only)");
        auto* cameras = engine.get<CameraManager>();
        FrameCamera last;
        cameras->frame_camera(engine, last);
        float before = 0.0f, after = 0.0f;
        std::uint64_t entered = 0;
        for (int i = 0; i < 400 && !director.guardian_bar(engine); ++i) {
            run_step(run, false);
            FrameCamera now;
            cameras->frame_camera(engine, now);
            if (director.run_steps() >= 40) before = std::max(before, view_change(now.view, last.view));
            last = now;
        }
        const auto bar = director.guardian_bar(engine);
        check(bar.has_value(), "the first Guardian comes at guardian_first");
        entered = director.run_steps();
        check(entered >= 90 && entered <= 100, "... at its run step (" + std::to_string(entered) + ")");
        for (int i = 0; i < 40; ++i) {
            run_step(run, false);
            FrameCamera now;
            cameras->frame_camera(engine, now);
            after = std::max(after, view_change(now.view, last.view));
            last = now;
        }
        std::cout << "  finale: " << bar->name << " " << bar->hp << " / " << bar->max_hp << " HP at run step " << entered
                  << ", the view's largest step " << before << " before its entry, " << after << " after it\n";
        check(bar->name == "Blossomon" && bar->hp == bar->max_hp && bar->max_hp >= 250 * 6, "the bar shows Blossomon at full HP (HPMAX x 6)");
        check(generated(engine, "i_bosshp02"), "the arena's boss bar i_bosshp02 is up");
        check(after > 0.05f && after > 4.0f * before, "the camera shakes at the Guardian's entry");
        int guardian_ram = -1;
        for (const auto& ram : engine.get<ModelCtrlManager>()->rams())
            if (ram->generated && ram->info_name == "e_blosso") guardian_ram = ram->index;
        check(guardian_ram >= 0, "Blossomon's RAM");
        check(rules.enemy_class("e_blosso", guardian_ram) == EnemyClass::guardian, "its hits take the Guardian rules");
        const auto& t = director.config().tuning;
        const int full = std::min(t.alive_cap, int(OverflowDirector::knots(t.alive_at, director.run_seconds() / 60.0)));
        check(director.alive_target() == full / 2, "A(t) halves while a Guardian lives (" + std::to_string(director.alive_target()) + " of " + std::to_string(full) + ")");
        // Its clamp: a hit of three MaxHP takes the 5:00 Guardian's first_guardian_clamp (main's
        // 30 %; the 10:00 / 15:00 ones' stage_guardian_clamp 15 %, the finale's guardian_clamp 20 %:
        // below), counted apart.
        auto* sys = engine.get<GameSystem>();
        const int max_hp = sys->players[0].max_hp;
        ModelScriptContext hit;
        hit.name = sys->players[0].digimon;
        hit.index = 0;
        hit.shooter_name = "e_blosso";
        hit.shooter = guardian_ram;
        const int clamps = rules.tally.clamps, guardian_clamps = rules.tally.guardian_clamps;
        const int taken = rules.taken(engine, hit, 0, max_hp, max_hp * 3);
        check(std::abs(t.first_guardian_clamp - 0.30f) < 1e-6f && taken == int(std::lround(double(max_hp) * double(t.first_guardian_clamp))),
              "the 5:00 Guardian's hit takes at most 30 % of MaxHP, main's (" + std::to_string(taken) + ")");
        check(rules.last_taken.guardian_clamped && !rules.last_taken.clamped, "... as the Guardian clamp, not 14.2's");
        check(rules.tally.guardian_clamps == guardian_clamps + 1 && rules.tally.clamps == clamps, "guardian_clamps counts it, clamps does not");
        check(director.summary_text(engine).find("\nguardian_clamps " + std::to_string(rules.tally.guardian_clamps) + "\n") != std::string::npos,
              "the summary's guardian_clamps line");
        // A(t) is whole again after guardian_half_steps.
        while (director.run_steps() < entered + 610) run_step(run, false);
        check(director.guardian_bar(engine).has_value(), "Blossomon still stands (no one-hit yet)");
        check(director.alive_target() == std::min(t.alive_cap, int(OverflowDirector::knots(t.alive_at, director.run_seconds() / 60.0))),
              "A(t) is whole again after guardian_half_steps");
        // Its defeat (the one-hit cheat: the Art takes all its HP) and its drops.
        engine.cheats().one_hit = true;
        bool xdata = false, disk = false;
        for (int i = 0; i < 3600 && !(xdata && disk); ++i) {
            run_step(run, false);
            if (!director.guardians_defeated().empty()) {
                xdata = xdata || generated(engine, "g_000xdata1");
                disk = disk || generated(engine, "g_000item");
            }
        }
        check(director.guardians_defeated().size() == 1 && director.guardians_defeated()[0] == "e_blosso", "the Art defeats Blossomon");
        check(!director.guardian_bar(engine), "its bar is gone");
        check(xdata && disk, "it drops the ¶ Data UP 100 and the Recovery disk");
        check(has_event(director, "guardian e_blosso defeated"), "the run log has its defeat");
        std::cout << "  finale: Blossomon defeated at run step " << director.run_steps() << ", both drops\n";
    }
    // (2) The finale under the quest timer and TIME UP (short phases: 5 s).
    {
        RunConfig config;
        config.seed = 6;
        config.offers = "priority";
        config.guardians = {"e_mammos", "", ""};
        config.tuning.phase_steps = 300;
        config.tuning.end_steps = 1500;
        config.tuning.spawning = false;
        config.tuning.abilities = false;
        // (A(t)'s share and the HP factor by the Guardian's stage: stage 1 and the finale here;
        // the finale's share holds finale_half_steps, the phase Guardians' guardian_half_steps.)
        config.tuning.guardian_alive_share = {0.25f, 0.75f, 0.75f, 0.5f};
        config.tuning.guardian_stage_hp = {2.0f, 15.0f, 6.0f};
        config.tuning.guardian_half_steps = 100;
        config.tuning.finale_half_steps = 250;
        // (The late per-form taken factor, RunConfig::form_taken, from form_taken_from on: 700 here.)
        config.form_taken = {{"p_agumon", 0.5f}};
        config.tuning.form_taken_from = 700;
        // (... and RunConfig::form_finale_taken in its place while the finale's Guardian is in.)
        config.form_finale_taken = {{"p_agumon", 0.25f}};
        auto run = start_run(data, config, true);
        until_started(run);
        auto& engine = *run.engine;
        auto& director = *run.director;
        auto* db = engine.get<DatabaseManager>();
        const auto& t = director.config().tuning;
        while (director.run_steps() < 320) run_step(run, false);
        {
            const auto first = director.guardian_bar(engine);
            const int full = std::min(t.alive_cap, int(OverflowDirector::knots(t.alive_at, director.run_seconds() / 60.0)));
            check(first && first->name == "Mammothmon" && director.alive_target() == int(double(full) * 0.25),
                  "A(t) x the stage 1 share while Mammothmon lives (" + std::to_string(director.alive_target()) + " of " + std::to_string(full) + ")");
            const double hp = double(db->number("enemy", 97, "HPMAX").value_or(0)) * 2.0 * (1.0 + double(t.hp_per_minute) * 300.0 / 3600.0 * 1001.0 / 1000.0);
            check(first && std::abs(double(first->max_hp) - hp) <= 0.01 * hp + 2.0, "its HP: the stage 1 factor (" + std::to_string(first ? first->max_hp : 0) + ")");
            // (Round DO balance: the 5:00 Guardian keeps main's clamp, 30 %; the 10:00 and 15:00
            // ones stage_guardian_clamp, 15 %: the run of (3); no form factor before the finale.)
            check(std::abs(t.stage_guardian_clamp - 0.15f) < 1e-6f && run.rules->damage.guardian_clamp == t.first_guardian_clamp,
                  "the 5:00 Guardian's clamp: 30 % of MaxHP");
            check(run.rules->damage.guardian_dealt == 1.0f, "no form factor on a phase Guardian");
        }
        // form_taken: the time factor alone before form_taken_from, x 0.5 after it.
        while (director.run_steps() < 690) run_step(run, false);
        const double before_late = run.rules->damage.taken_factor / director.damage_factor(director.run_seconds() / 60.0);
        while (director.run_steps() < 790) run_step(run, false);
        const double after_late = run.rules->damage.taken_factor / director.damage_factor(director.run_seconds() / 60.0);
        check(std::abs(before_late - 1.0) < 0.02 && std::abs(after_late - 0.5) < 0.02,
              "form_taken only from form_taken_from on (" + std::to_string(before_late) + ", " + std::to_string(after_late) + ")");
        while (director.run_steps() < 1210) run_step(run, false);
        const auto bar = director.guardian_bar(engine);
        check(director.finale() && bar && bar->name == "LordKnightmon", "LordKnightmon comes at 4 phases (the finale)");
        {
            const int full = std::min(t.alive_cap, int(OverflowDirector::knots(t.alive_at, director.run_seconds() / 60.0)));
            check(director.alive_target() == int(double(full) * 0.5), "A(t) x the finale's share (0.5 here)");
            const double hp = double(db->number("enemy", 348, "HPMAX").value_or(0)) * double(t.finale_hp) * (1.0 + double(t.hp_per_minute) * 1200.0 / 3600.0 * 1001.0 / 1000.0);
            check(bar && std::abs(double(bar->max_hp) - hp) <= 0.01 * hp + 2.0, "LordKnightmon's HP: finale_hp");
            // (Round DO balance: the finale's clamp 20 %, LordKnightmon's own damage factor Tuning::finale_damage.)
            check(std::abs(t.guardian_clamp - 0.20f) < 1e-6f && run.rules->damage.guardian_clamp == t.guardian_clamp, "the finale's clamp: 20 % of MaxHP");
            const auto lord = run.rules->damage.family_factor.find("e_ldknight");
            check(lord != run.rules->damage.family_factor.end() && std::abs(lord->second - 0.25f) < 1e-6f && t.finale_damage == lord->second,
                  "LordKnightmon's damage factor: finale_damage 0.25");
            // The run form's factor on its hits on the finale (RunConfig::form_finale: Agumon's 0.85).
            check(config.form == "p_agumon" && std::abs(run.rules->damage.guardian_dealt - 0.85f) < 1e-6f &&
                      std::abs(run.rules->damage.guardian_dealt - director.config().form_finale.at("p_agumon")) < 1e-6f,
                  "the finale's form factor: Agumon 0.85");
        }
        // The finale's share outlasts the phase Guardians' guardian_half_steps (100 here) to finale_half_steps (250).
        while (director.run_steps() < 1380) run_step(run, false);
        {
            const int full = std::min(t.alive_cap, int(OverflowDirector::knots(t.alive_at, director.run_seconds() / 60.0)));
            check(director.guardian_bar(engine) && director.alive_target() == int(double(full) * 0.5), "the finale's share holds past guardian_half_steps");
            // form_finale_taken: x 0.25 in the finale in place of form_taken's x 0.5 (the run's path; (2b) the table).
            const double in_finale = run.rules->damage.taken_factor / director.damage_factor(director.run_seconds() / 60.0);
            check(std::abs(in_finale - 0.25) < 0.02, "form_finale_taken in place of form_taken in the finale (" + std::to_string(in_finale) + ")");
        }
        while (director.run_steps() < 1470) run_step(run, false);
        {
            const int full = std::min(t.alive_cap, int(OverflowDirector::knots(t.alive_at, director.run_seconds() / 60.0)));
            check(director.alive_target() == full, "A(t) is whole again after finale_half_steps");
        }
        // The defaults of revision 2 at their run times (4.4): SkullGreymon at
        // 10:00 16,000 HP (x 8), Anomalocarimon 17,609, LordKnightmon at 20:00
        // 92,400 (x 14); the finale's crowd at half for all its five minutes.
        {
            const Tuning d;
            const auto at = [&](const char* family, double factor, double seconds) {
                const auto* row = guardian_row(family);
                return double(db->number("enemy", row ? row->record : 0, "HPMAX").value_or(0)) * factor *
                       (1.0 + double(d.hp_per_minute) * seconds / 60.0 * 1001.0 / 1000.0);
            };
            const double skull = at("e_skulgrey", d.guardian_stage_hp[1], 600), anomalo = at("e_anomalo", d.guardian_stage_hp[1], 600),
                         lord = at("e_ldknight", d.finale_hp, 1200);
            std::cout << "  finale: SkullGreymon at 10:00 " << skull << " HP, Anomalocarimon " << anomalo << ", LordKnightmon at 20:00 " << lord << '\n';
            check(d.guardian_stage_hp == std::array<float, 3>{6.0f, 8.0f, 6.0f} && d.finale_hp == 14.0f, "the stage factors 6 / 8 / 6, the finale x 14");
            check(std::abs(skull - 16000.0) < 0.01 * 16000.0 && std::abs(anomalo - 17609.0) < 0.01 * 17609.0 && std::abs(lord - 92400.0) < 0.01 * 92400.0,
                  "SkullGreymon 16,000 HP at 10:00, Anomalocarimon 17,609, LordKnightmon 92,400 at 20:00");
            check(d.guardian_alive_share == std::array<float, 4>{0.5f, 0.65f, 0.65f, 0.5f}, "A(t)'s share 0.5 / 0.65 / 0.65 / 0.5 while a Guardian lives");
            check(d.finale_half_steps == 300 * 60 && d.guardian_half_steps == 120 * 60, "the finale's share holds its five minutes, a phase Guardian's two");
            // (Round DO balance's ladder step 4 and Diaboromon at 15:00: Pwr Up every 60 s from 10:00, its damage factor 0.30.)
            const auto* diaboro = guardian_row("e_diabolo");
            check(d.pwr_up_late_cooldown == 60 * 60 && d.pwr_up_late_from == 600 * 60, "Pwr Up's cooldown 60 s from 10:00");
            check(diaboro && std::abs(diaboro->damage - 0.30f) < 1e-6f, "Diaboromon's damage factor 0.30");
        }
        check(has_event(director, "guardian e_mammos left"), "the phase Guardian still alive leaves for it");
        check(director.finale_left_steps() == int(1500 - director.run_steps()), "the quest timer counts to the run's end");
        while (director.outcome() == Outcome::none && director.run_steps() < 1600) run_step(run, false);
        std::cout << "  finale: outcome " << int(director.outcome()) << " at run step " << director.run_steps() << ", notice '" << director.notice() << "'\n";
        check(director.outcome() == Outcome::time_up && director.time_up(), "the timer's 0:00 is TIME UP (Outcome::time_up)");
        check(director.notice() == "TIME UP", "TIME UP shows");
        check(director.guardians_defeated().empty(), "no Guardian fell");
        for (int i = 0; i < 300 && director.screen() != Screen::results; ++i) run_step(run, false);
        check(director.screen() == Screen::results && !director.return_gate_open(), "the results come without a return gate");
    }
    // (2b) The forms' late factors, RunConfig's one table (SURVIVAL.md 4.8):
    // each column stands alone, a form not named takes x 1 there.
    {
        const RunConfig d;
        const auto from = std::uint64_t(d.tuning.form_taken_from);
        const auto taken = [&](const char* form, bool finale, std::uint64_t step) {
            RunConfig c = d;
            c.form = form;
            return OverflowDirector::form_taken_factor(c, finale, step);
        };
        struct Row {
            const char* form;
            float early, late, finale, dealt; // taken before 9:00, from 9:00, in the finale; on the finale's Guardian
        };
        for (const Row& row : {Row{"p_agumon", 1.0f, 1.0f, 1.0f, 0.85f}, Row{"p_dorumon", 1.0f, 1.0f, 0.75f, 1.2f},
                               Row{"p_vmon", 1.0f, 0.80f, 0.80f, 1.8f}, Row{"p_girumon", 1.0f, 0.85f, 1.0f, 1.0f}}) {
            const auto dealt = d.form_finale.find(row.form);
            check(taken(row.form, false, from - 1) == row.early && taken(row.form, false, from) == row.late &&
                      taken(row.form, true, from) == row.finale && (dealt != d.form_finale.end() ? dealt->second : 1.0f) == row.dealt,
                  std::string("the late factors of ") + row.form + ": " + std::to_string(row.early) + " / " + std::to_string(row.late) + " / " +
                      std::to_string(row.finale) + " taken, " + std::to_string(row.dealt) + " on the finale's Guardian");
        }
        // Every form named is a Rookie (a misspelt key would quietly be x 1).
        for (const auto* map : {&d.form_taken, &d.form_finale_taken, &d.form_finale})
            for (const auto& [form, factor] : *map) check(playable_form(form) && factor > 0.0f, "a late factor of a playable form (" + form + ")");
        // Each column alone: a form named only in form_taken takes x 1 in the
        // finale (form_finale_taken=none is x 1 there), one named only in
        // form_finale_taken x 1 before it.
        RunConfig only_taken = d, only_finale = d;
        only_taken.form = only_finale.form = "p_agumon";
        only_taken.form_taken = {{"p_agumon", 0.5f}};
        only_taken.form_finale_taken.clear();
        only_finale.form_taken.clear();
        only_finale.form_finale_taken = {{"p_agumon", 0.25f}};
        check(OverflowDirector::form_taken_factor(only_taken, false, from) == 0.5f && OverflowDirector::form_taken_factor(only_taken, true, from) == 1.0f,
              "form_taken alone: x 0.5 from 9:00, x 1 in the finale");
        check(OverflowDirector::form_taken_factor(only_finale, false, from) == 1.0f && OverflowDirector::form_taken_factor(only_finale, true, from) == 0.25f,
              "form_finale_taken alone: x 1 before the finale, x 0.25 in it");
    }
    // (3) The Awakening by a set skill, its burst, the Drain Ram's hook in
    // BLTgetDamageValue, the finale's clear and the Violet Ring's return gate.
    {
        RunConfig config;
        config.seed = 7;
        config.bot = "kite";
        config.offers = "priority";
        config.forge_start = 5;
        config.loadout_chip = "drain_ram";
        config.gear_open = {"drain_ram"};
        config.guardians = {"e_blosso", "e_skulgrey", "e_tonogeko"};
        config.tuning.phase_steps = 600;
        config.tuning.end_steps = 6000;
        auto run = start_run(data, config, true);
        until_started(run);
        auto& engine = *run.engine;
        auto& director = *run.director;
        auto& rules = *run.rules;
        auto* sys = engine.get<GameSystem>();
        auto* db = engine.get<DatabaseManager>();
        auto& player = sys->players[0];
        check(player.stats.hp_drain > 0, "the Drain Ram in the weapon pocket gives HPDRAIN");
        const int skill = db->number("weapon", 0, "SKILL").value_or(0);
        // (Round DO balance, 6.5: never under Tuning::awaken_level, 28; revision 1: 30.)
        check(director.config().tuning.awaken_level == 28, "the Awakening's run level 28");
        player.stats.skill[std::size_t(skill)] = 2500;
        director.skill_changed(engine, 0, skill, 1, 2500);
        check(!director.awakened() && player.stats.level < director.config().tuning.awaken_level,
              "no Awakening under run level " + std::to_string(director.config().tuning.awaken_level) + " (level " + std::to_string(player.stats.level) + ")");
        set_level(engine, director.config().tuning.awaken_level - 1);
        director.level_up(engine, 0, director.config().tuning.awaken_level - 1);
        check(!director.awakened(), "none at run level 27 either");
        const int panels = rules.tally.panels + rules.tally.panels_skipped;
        set_level(engine, director.config().tuning.awaken_level);
        director.level_up(engine, 0, director.config().tuning.awaken_level); // (the level-up's notification: the skill is at its signature)
        const auto* weapon = player.device(player.power_socket[0]);
        check(director.awakened() && weapon && weapon->record >= 250 && weapon->record < 266, "the Awakening puts the signature in the socket");
        check(director.notice().rfind("AWAKENING: ", 0) == 0, "the AWAKENING line (" + director.notice() + ")");
        check(rules.tally.panels + rules.tally.panels_skipped == panels + 1, "the Awakening's SQ_TECUP panel (6.5)");
        engine.cheats().one_hit = true;
        bool charge = false;
        for (int i = 0; i < 9000 && director.outcome() == Outcome::none; ++i) {
            run_step(run, true);
            charge = charge || generated(engine, "x_100charge01");
        }
        std::cout << "  finale: " << director.awakening_bursts() << " bursts, " << director.defeats() << " defeats, drain " << rules.tally.drain_given
                  << " given / " << rules.tally.drain_capped << " capped, outcome " << int(director.outcome()) << " at run step " << director.run_steps() << '\n';
        check(director.awakening_bursts() > 0 && charge, "the awakened Art's hits burst (KATCX2: x_100charge01)");
        check(rules.tally.drain_given > 0, "the Drain Ram's HPDRAIN goes through the run's cap (lua_host BLTgetDamageValue)");
        check(director.outcome() == Outcome::cleared, "LordKnightmon falls (the one-hit cheat): the run is cleared");
        // The return gate: no results after the old 4 s; the bot walks in.
        const std::uint64_t cleared = director.steps();
        for (int i = 0; i < 160 && director.screen() != Screen::results; ++i) run_step(run, true);
        check(generated(engine, "g_dreturngate") && has_event(director, "gate open"), "the return gate g_dreturngate comes");
        for (int i = 0; i < 3600 && director.screen() != Screen::results; ++i) run_step(run, true);
        std::cout << "  finale: results at director step " << director.steps() << ", gate entered " << director.gate_entered() << '\n';
        check(director.screen() == Screen::results && director.gate_entered(), "walking into the gate ends the run");
        check(director.steps() > cleared + 150, "the results waited for the gate (" + std::to_string(director.steps() - cleared) + " steps after the clear)");
        check(has_event(director, "gate entered"), "the run log has the gate");
        check(director.summary_text(engine).find("\ngate 1 entered\n") != std::string::npos, "the summary's gate line");
    }
    // (4) The force buffs last 6-10 s by rank in a run (6.4): Agumon's Pwr Up
    // (TECH2, run level 8) with enemies near; the original's TIME is 30-54 s.
    {
        RunConfig config;
        config.seed = 8;
        config.offers = "priority";
        config.tuning.spawning = false;
        config.tuning.guardians = false;
        auto run = start_run(data, config, true);
        until_started(run);
        auto& engine = *run.engine;
        auto& rules = *run.rules;
        check(rules.buff_steps == 0 && rules.buff_time(80, 0, 1920) == 1920, "the run's force buffs keep DW4's time by default");
        rules.buff_steps = 360; // (the 6-10 s of SURVIVAL.md 6.4, a balance pass's key buff=360,60)
        check(rules.buff_time(80, 0, 1800 + 120) == 360 && rules.buff_time(80, 4, 3240) == 600 && rules.buff_time(75, 2, 300) == 300,
              "buff=360,60: 6 s at Petty, 10 s at ∞, never longer than DW4's");
        rules.buff_kept = {75};
        check(rules.buff_time(75, 0, 1800) == 1800, "buff_kept keeps a technique's DW4 time");
        rules.buff_kept.clear();
        set_level(engine, 10);
        spawn_around(engine, *family_row("e_goburi"), 3, 18.0f);
        const auto* self = engine.get<ModelCtrlManager>()->player(0);
        int longest = 0;
        for (int i = 0; i < 900; ++i) {
            run_step(run, false);
            if (self && self->status) longest = std::max(longest, self->status->timer[6]);
        }
        std::cout << "  finale: Pwr Up's POWERUP timer at most " << longest << " frames\n";
        check(longest > 0 && longest <= 360, "buff=360,60: Agumon's Petty Pwr Up lasts at most 6 s in a run (" + std::to_string(longest) + " frames)");
    }
}

} // namespace

// Round O1b lane E: the gear in a run (SURVIVAL.md 7): the loadout lands in
// its slots and raises the stats; the window offers gear; a core steps by
// its offers and opens the core pocket at beta.
// The Plug Lab in percent (round DO balance, SURVIVAL.md 8.2; the driver's
// give_plug_lab at the start and at a level-up): UPCNT = the form's own
// value at the run level x 5 % x the steps, Strength none (the damage
// factor), the HP up by the MaxHP's delta, the soft defence's references
// with the Plug Lab's values.
void plug_lab(TestRun& run) {
    namespace game = dw4::game::overflow;
    auto& engine = *run.engine;
    auto* sys = engine.get<GameSystem>();
    auto& player = sys->players[0];
    const std::array<int, 7> steps{3, 1, 10, 10, 0, 2, 4}; // by UPCNT index: MHP, MMP, STR, DEF, WIS, SPI, SPD
    std::array<int, 11> given{};
    const auto up = player.upcnt;
    const int level = player.stats.level;
    const auto own = GameSystem::grown_stats(engine, player.stats.species, level, std::array<int, 11>{});
    game::give_plug_lab(engine, steps, given, true);
    for (std::size_t i = 0; i < 7; ++i) {
        const int want = i == 2 ? 0 : own[i] * steps[i] * game::kPlugLabStatPercent / 100;
        check(given[i] == want && player.upcnt[i] == up[i] + want,
              "Lv " + std::to_string(level) + " UPCNT " + std::to_string(i) + ": own " + std::to_string(own[i]) + " x 5 % x " + std::to_string(steps[i]) +
                  " = " + std::to_string(want) + " (given " + std::to_string(given[i]) + ")");
    }
    check(player.hp == player.max_hp && player.mp == player.max_mp, "the start: full HP and MP");
    // A level-up (+4 levels): topped up to the new level's own values; the HP grows by the MaxHP's delta.
    player.stats.level = level + 4;
    sys->recalc_player(engine, 0);
    player.hp = player.max_hp / 2;
    const int hp = player.hp, max_hp = player.max_hp;
    const auto own2 = GameSystem::grown_stats(engine, player.stats.species, level + 4, std::array<int, 11>{});
    game::give_plug_lab(engine, steps, given, false);
    check(given[0] == own2[0] * 3 * 5 / 100 && player.upcnt[0] == up[0] + given[0] && given[0] > own[0] * 3 * 5 / 100,
          "a level-up tops MaxHP's UPCNT up (" + std::to_string(given[0]) + ")");
    check(given[3] == own2[3] * 50 / 100 && player.upcnt[3] == up[3] + given[3], "... and Def.'s");
    check(player.hp == hp + (player.max_hp - max_hp) && player.max_hp - max_hp == own2[0] * 3 * 5 / 100 - own[0] * 3 * 5 / 100,
          "the HP grow by the MaxHP's delta (" + std::to_string(hp) + " -> " + std::to_string(player.hp) + ")");
    // The soft defence's references count them (own_stats: the form at the run level with the Plug Lab's points).
    run.director->set_lab_points(given);
    const auto refs = run.director->own_stats(engine);
    check(refs[3] == own2[3] + given[3] && refs[5] == own2[5] + given[5] && refs[6] == own2[6] + given[6] && refs[2] == own2[2],
          "own_stats: DEF " + std::to_string(refs[3]) + " = " + std::to_string(own2[3]) + " + " + std::to_string(given[3]));
    std::cout << "  plug lab: Lv " << level << " -> " << level + 4 << ", MaxHP UPCNT " << own[0] * 3 * 5 / 100 << " -> " << given[0] << ", DEF "
              << given[3] << ", damage x " << game::plug_lab_damage(steps[2]) << '\n';
}

void gear(const std::filesystem::path& data) {
    RunConfig plain;
    plain.form = "p_girumon";
    plain.seed = 3;
    plain.tuning.spawning = false;
    plain.tuning.abilities = false;
    auto base = start_run(data, plain, true);
    until_started(base);
    const auto before = base.engine->get<GameSystem>()->players[0].stats;
    RunConfig config = plain;
    config.loadout_armor = "brave_core";
    config.loadout_chip = "wisdom_chip";
    auto run = start_run(data, config, true);
    until_started(run);
    auto& engine = *run.engine;
    auto* sys = engine.get<GameSystem>();
    auto& player = sys->players[0];
    const auto* core = player.device(player.main_slot[0]);
    const auto* chip = player.device(player.power_pocket[0]);
    check(core && core->type == 1 && core->record == 0, "the loadout's Brave Core alpha in MAINSLOT");
    check(chip && chip->type == 3 && chip->record == 0, "the loadout's Wisdom Chip alpha in the weapon pocket");
    check(player.stats.mamori > before.mamori, "the core raises DEF (" + std::to_string(before.mamori) + " > " + std::to_string(player.stats.mamori) + ")");
    check(player.stats.kashikosa > before.kashikosa, "the chip raises INT");
    check(run.director->build_lines(engine).size() >= 4, "the build page lists the gear");
    // The run log's header carries the loadout, the meta state and the Guardian keys (SURVIVAL.md 13).
    const std::string log = run.director->log_text();
    check(log.find("\nloadout brave_core wisdom_chip\n") != std::string::npos, "the run log's header names the loadout");
    check(log.find("\nmeta plug_lab 0 0 0 0 0 0 0 0 0 0 0 gear_open -\n") != std::string::npos, "the run log's header names the meta state");
    {
        // (The Guardian keys at Tuning's values: the stage factors, the finale's.)
        const Tuning t;
        std::ostringstream keys;
        keys << "\nguardians 1 guardian_set - - - elite - guardian_hp " << t.guardian_stage_hp[0] << ',' << t.guardian_stage_hp[1] << ','
             << t.guardian_stage_hp[2] << " finale_hp " << t.finale_hp << '\n';
        check(log.find(keys.str()) != std::string::npos, "the run log's header names the Guardian keys");
    }
    check(log.find("loadout none") == std::string::npos, "no fixed 'loadout none' in the header");
    std::cout << "  gear: DEF " << before.mamori << " -> " << player.stats.mamori << ", INT " << before.kashikosa << " -> " << player.stats.kashikosa << '\n';
    // Gear names in the offers: the core's next grade waits for run level 22.
    const auto beta = Offer{OfferKind::core, gear_index("brave_core")};
    check(run.director->offer_text(engine, beta) == "Brave Core β", "the core's next grade by its own name: " + run.director->offer_text(engine, beta));
    check(run.director->offer_text(engine, Offer{OfferKind::board, gear_index("armor_board")}) == "Armor Board α", "a board by its own name");
    // Every SQ_TECUP of the run (skill ups, train offers, the chips' ¶ Data
    // power-ups) counts in the rules' panel gap: a second panel in the same
    // frame is left out.
    auto& rules = *run.rules;
    rules.last_panel_frame = -1;
    const int shown = rules.tally.panels, skipped = rules.tally.panels_skipped;
    const bool first = rules.show_panel(engine, 0, player.digimon);
    const bool second = rules.show_panel(engine, 0, player.digimon);
    check(first && !second, "a second SQ_TECUP inside the panel gap is left out");
    check(rules.tally.panels == shown + 1 && rules.tally.panels_skipped == skipped + 1, "the panel gap's tally counts both");
    check(rules.last_panel_frame == std::int64_t(engine.frame()), "the panel gap starts at the shown panel");
    // The Drain Ram's run cap (4.8): HPDRAIN gives at most 2 % of MaxHP a second.
    rules.drain_second = {-1, -1, -1, -1};
    const int drain_cap = std::max(1, int(std::lround(double(player.max_hp) * double(rules.damage.drain_cap))));
    check(rules.damage.drain_cap > 0.019f && rules.damage.drain_cap < 0.021f, "the Drain Ram's cap is 2 % of MaxHP a second");
    const int small = rules.drain(engine, 0, 1);
    const int big = rules.drain(engine, 0, drain_cap * 3);
    const int after_cap = rules.drain(engine, 0, 5);
    check(small == 1 && big == drain_cap - 1 && after_cap == 0,
          "HPDRAIN stops at the second's cap (" + std::to_string(small) + ", " + std::to_string(big) + ", " + std::to_string(after_cap) + " of " + std::to_string(drain_cap) + ")");
    rules.drain_second[0] = -1; // (a new second)
    check(rules.drain(engine, 0, drain_cap) == drain_cap, "a new second gives the cap again");
    std::cout << "  gear: Drain Ram cap " << drain_cap << " HP a second (MaxHP " << player.max_hp << ")\n";
    plug_lab(base);
}

// Round DO balance (SURVIVAL.md 4.8, docs/ROUND_DO_BALANCE_NOTES.md): the
// late soft defence, its beta by the run time, the late HP factor.
void late_run() {
    OverflowRules rules;
    ModelScriptContext hit;
    hit.name = "p_agumon";
    hit.index = 0;
    hit.shooter_name = "e_ogre";
    hit.shooter = 3;
    GameSystem::Stats stats;
    stats.mamori = 900;
    stats.seishin = 400;
    stats.subayasa = 300;
    stats.kaihiritsu = 50;
    rules.damage.soft_def = 100;
    rules.damage.soft_spi = 100;
    rules.damage.soft_dex = 101;
    // Off (beta 0): the same object.
    check(&rules.soften(hit, stats) == &stats, "beta 0: soften returns the stats themselves");
    rules.damage.soft = 0.5f;
    const auto& soft = rules.soften(hit, stats);
    check(&soft != &stats, "beta 0.5: a copy");
    // r = 9: DEF 900 counts as 100 x 9^0.5 = 300 (a hit x 3 = r^beta); SPI 400: 200.
    check(soft.mamori == 300 && soft.seishin == 200, "DEF and SPI at r^(1 - beta) of their reference (" + std::to_string(soft.mamori) + ", " +
                                                         std::to_string(soft.seishin) + ")");
    // Evasion D = 300 x 150 / 100 = 450 against 101: the hit chance x (450 / 101)^0.5.
    const double evasion = 300.0 * 150.0 / 100.0;
    check(soft.subayasa == int(std::lround(300.0 * std::pow(101.0 / evasion, 0.5))) && soft.kaihiritsu == 50,
          "the evasion's hit chance x r^beta (subayasa " + std::to_string(soft.subayasa) + ")");
    const double chance = double(stats.subayasa * (stats.kaihiritsu + 100) / 100) / double(soft.subayasa * (soft.kaihiritsu + 100) / 100);
    check(std::abs(chance - std::sqrt(evasion / 101.0)) < 0.02 * chance, "... measured on fight::enemy_hits' divisor");
    check(soft.tsuyosa == stats.tsuyosa && soft.bougyoritsu == stats.bougyoritsu && soft.resist == stats.resist, "nothing else changes");
    // Under the reference: unchanged.
    GameSystem::Stats bare = stats;
    bare.mamori = 90;
    bare.seishin = 100;
    bare.subayasa = 60;
    bare.kaihiritsu = 1;
    const auto& under = rules.soften(hit, bare);
    check(under.mamori == 90 && under.seishin == 100 && under.subayasa == 60, "r < 1 (and r = 1): unchanged");
    // A Guardian's hit (the finale's too): the stats themselves.
    rules.set_enemy_class("e_ogre", 3, EnemyClass::guardian);
    check(&rules.soften(hit, stats) == &stats, "a Guardian's hit is never softened");
    rules.set_enemy_class("e_ogre", 3, EnemyClass::corrupted);
    check(rules.soften(hit, stats).mamori == 300, "a Corrupted enemy's hit is");
    // Beta by the run time: 0 until 9:00, linear to soft_beta (0.4) at 15:00
    // (revision 2: 10:00 0.067, 12:00 0.2; its first values 14:00, revision 1
    // 0.5 at 11:00).
    OverflowDirector director(RunConfig{});
    const auto& t = director.config().tuning;
    check(std::abs(double(t.soft_beta) - 0.4) < 1e-6 && t.soft_from == 540 * 60 && t.soft_full == 900 * 60, "beta 0.4, rising 9:00-15:00");
    check(director.soft_beta(0) == 0.0 && director.soft_beta(std::uint64_t(t.soft_from)) == 0.0, "beta 0 until 9:00");
    check(std::abs(director.soft_beta(600 * 60) - double(t.soft_beta) / 6.0) < 1e-9 && std::abs(director.soft_beta(720 * 60) - 0.5 * double(t.soft_beta)) < 1e-9,
          "a sixth at 10:00, half at 12:00");
    check(director.soft_beta(std::uint64_t(t.soft_full)) == double(t.soft_beta) && director.soft_beta(1500 * 60) == double(t.soft_beta),
          "full from 15:00");
    // ... so a hit with r = 9 grows by 9^beta: x 1 before 9:00, x 9^0.4 from 15:00, x 9^0.067 at 10:00.
    rules.set_enemy_class("e_ogre", 3, EnemyClass::normal);
    for (const auto& [step, factor] : std::vector<std::pair<std::uint64_t, double>>{
             {500 * 60, 1.0}, {600 * 60, std::pow(9.0, double(t.soft_beta) / 6.0)}, {900 * 60, std::pow(9.0, double(t.soft_beta))}}) {
        rules.damage.soft = float(director.soft_beta(step));
        const auto& s = rules.soften(hit, stats);
        check(std::abs(900.0 / double(s.mamori) - factor) < 0.01 * factor, "the hit factor at run step " + std::to_string(step));
    }
    // hp_factor until 9:00 is main's (the late extra starts there).
    RunConfig main_config;
    main_config.tuning.hp_extra_growth = main_config.tuning.hp_extra_growth_late = 0.0f;
    OverflowDirector main_director(main_config);
    for (double m = 0.0; m <= 9.0; m += 0.25) check(director.hp_factor(m) == main_director.hp_factor(m), "hp_factor until 9:00 as main's");
    check(director.hp_factor(15.0) > 1.5 * main_director.hp_factor(15.0) && director.hp_factor(20.0) > 1.8 * main_director.hp_factor(20.0),
          "and larger after it");
    std::cout << "  late run: hp_factor at 10 / 15 / 20 / 25 min " << director.hp_factor(10) << " / " << director.hp_factor(15) << " / "
              << director.hp_factor(20) << " / " << director.hp_factor(25) << " (main " << main_director.hp_factor(10) << " / "
              << main_director.hp_factor(15) << " / " << main_director.hp_factor(20) << " / " << main_director.hp_factor(25) << ")\n";
}

// Round O1b lane E: the Guardians' plan (4.4), the gear table (7, the keys of
// the lane contract) and the gear offers (4.6).
void guardians() {
    late_run();
    for (const auto form : kRookies) check(playable_form(form), "a Rookie plays: " + std::string(form));
    check(!playable_form("p_wargrey"), "a Mega is no O1b start");
    std::map<std::string, int> seen;
    for (std::uint32_t seed = 1; seed <= 200; ++seed) {
        const auto plan = draw_guardians(seed);
        check(plan == draw_guardians(seed), "one seed, one plan");
        for (int phase = 1; phase <= 3; ++phase) {
            const auto* row = guardian_row(plan[std::size_t(phase - 1)]);
            check(row && row->phase == phase, "phase " + std::to_string(phase) + "'s Guardian is of its pair");
            ++seen[plan[std::size_t(phase - 1)]];
        }
        check(plan[3] == "e_ldknight", "the finale is LordKnightmon");
    }
    for (const auto& row : guardian_table()) {
        check(!family_row(row.family), std::string("a Guardian is no regular family: ") + row.family);
        check(family_row(row.elite) != nullptr, std::string("its elite is a regular family: ") + row.elite);
        check(row.damage > 0.0f && row.damage <= 1.0f, std::string("its damage factor: ") + row.family);
        if (row.phase <= 3) check(seen[row.family] >= 60, std::string("both of a pair come (200 seeds): ") + row.family);
    }
    const auto forced = draw_guardians(7, {"e_mammos", "", "e_tonogeko"});
    check(forced[0] == "e_mammos" && forced[2] == "e_tonogeko" && guardian_row(forced[1])->phase == 2, "forced Guardians (the spike's key)");
    // The gear keys of the lane contract (docs/ROUND_O1B_E_NOTES.md).
    for (const char* key : {"brave_core", "armor_board", "fire_board", "ice_board", "bolt_board", "dark_board", "wisdom_chip", "spirit_chip",
                            "speed_chip", "pwr_medal", "drain_ram"})
        check(gear_index(key) >= 0, std::string("gear key ") + key);
    check(gear_index("nothing") < 0, "an unknown gear key");
    check(!gear_table()[std::size_t(gear_index("drain_ram"))].start, "the Drain Ram waits for its record (Blossom Data)");
    // Gear lines join the offers by their weight; a window is never empty.
    OfferState state;
    state.groups = {true, true, true};
    state.gear = {{OfferKind::core, gear_index("brave_core")}, {OfferKind::board, gear_index("armor_board")}, {OfferKind::chip, gear_index("wisdom_chip")}};
    const auto eligible = eligible_offers(state);
    check(std::count_if(eligible.begin(), eligible.end(), [](const Offer& o) { return o.kind == OfferKind::core || o.kind == OfferKind::board || o.kind == OfferKind::chip; }) == 3,
          "the gear offers are eligible");
    std::uint64_t random = 99;
    int gear_lines = 0, windows = 0;
    for (int n = 0; n < 2000; ++n) {
        state.drawn = 10;
        const auto drawn = draw_offers(state, random);
        check(drawn.size() == 3, "three lines");
        ++windows;
        for (const auto& o : drawn) gear_lines += o.kind == OfferKind::core || o.kind == OfferKind::board || o.kind == OfferKind::chip ? 1 : 0;
    }
    std::cout << "  guardians: gear in " << gear_lines << " lines of " << windows << " windows\n";
    check(gear_lines > windows / 4 && gear_lines < windows * 2, "gear takes about its 30 % weight");
    check(offer_priority({OfferKind::core, 0}) < offer_priority({OfferKind::plug, 2}), "the priority bot takes gear before plugs");
    // defeated_by (the O1b integration: lane D's "Welcome back" joke): the
    // last damaging hit's family, only once the run ended in a defeat.
    {
        Engine run{dw4::MountedResources{}};
        OverflowDirector director(RunConfig{});
        HitTaken hit;
        hit.shooter = "e_mecha1";
        hit.damage = 10;
        hit.max_hp = 100;
        director.player_hit(run, hit);
        hit.shooter = "e_geko";
        director.player_hit(run, hit);
        HitTaken missed;
        missed.shooter = "e_torta";
        missed.missed = true;
        director.player_hit(run, missed);
        check(director.defeated_by().empty(), "defeated_by is empty while the run goes on");
        director.run_end(run, dw4::engine::overflow::RunEnd{EndReason::player_defeated, {}});
        check(director.outcome() == Outcome::defeated && director.defeated_by() == "e_geko", "defeated_by names the last damaging hit's family");
        OverflowDirector retired(RunConfig{});
        retired.player_hit(run, hit);
        retired.run_end(run, dw4::engine::overflow::RunEnd{EndReason::stage_exit, "stagml11"});
        check(retired.outcome() == Outcome::retired && retired.defeated_by().empty(), "no defeated_by for a run that did not end in a defeat");
    }
}

int main(int argc, char** argv) {
    const std::string part = argc > 1 ? argv[1] : "offers";
    std::string data = argc > 2 ? argv[2] : "";
    if (data.empty())
        if (const char* env = std::getenv("DW4_TEST_DATA")) data = env;
    try {
        if (part == "offers") offers();
        else if (part == "guardians") guardians();
        else if (part == "rng") rng();
        else if (part == "spawn" || part == "gap" || part == "human" || part == "poison" || part == "balance" || part == "report" ||
                 part == "gear" || part == "finale") {
            if (data.empty() || !std::filesystem::exists(data)) {
                std::cout << "overflow " << part << ": skipped (no game data: DW4_TEST_DATA)\n";
                return 0;
            }
            if (part == "spawn") spawn(data);
            else if (part == "gap") gap(data);
            else if (part == "human") human(data);
            else if (part == "poison") poison(data);
            else if (part == "gear") gear(data);
            else if (part == "finale") finale(data);
            else balance(data, part == "report");
        } else {
            std::cerr << "unknown part " << part << '\n';
            return 2;
        }
    } catch (const std::exception& error) {
        std::cerr << "overflow " << part << " test failed after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
    std::cout << "overflow " << part << ": " << checks << " checks passed\n";
    return 0;
}
