// The randomizer's seeds, enemy pools, loading zone table, the bond of a
// seed to a save (randomizer.ini) and the spoiler log, without game data.
// With it (argument 1 or DW4_TEST_DATA): every family a stage can borrow and
// its attack effects hang in the scene, a borrowed enemy enters visibly,
// and its defeat counts in Undead Yard.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/randomizer.hpp"
#include "dw4/engine/randomizer_loot.hpp"
#include "dw4/engine/state_archive.hpp"
#include "../src/game/randomizer_save.hpp"
#include "dw4/ini.hpp"
#include "dw4/save_data.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace dw4::engine;
namespace rnd = dw4::engine::randomizer;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

struct TestDir {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
        ("dw4_rand_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TestDir() {
        if (!std::filesystem::create_directory(path)) throw std::runtime_error("could not create isolated randomizer test directory");
    }
    ~TestDir() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

void seeds() {
    check(rnd::sub_seed(1234, "enemies") == rnd::sub_seed(1234, "enemies"), "a sub-seed is a function of seed and salt");
    check(rnd::sub_seed(1234, "enemies") != rnd::sub_seed(1234, "zones"), "the salts give different sub-seeds");
    check(rnd::sub_seed(1234, "zones") != rnd::sub_seed(1235, "zones"), "the seeds give different sub-seeds");
    check(rnd::draw(7, "dng101b1/GENE-03", 0) == rnd::draw(7, "dng101b1/GENE-03", 0), "a draw is repeatable");
    check(rnd::draw(7, "dng101b1/GENE-03", 0) != rnd::draw(7, "dng101b1/GENE-03", 1), "the counter changes a draw");
    check(rnd::draw(7, "dng101b1/GENE-03", 0) != rnd::draw(7, "dng101b1/GENE-04", 0), "the name changes a draw");
    // Draws spread over a small pool.
    std::array<int, 4> hits{};
    for (std::uint64_t n = 0; n < 4000; ++n) ++hits[std::size_t(rnd::draw(99, "stage/GENE", n) % 4)];
    for (const int h : hits) check(h > 800 && h < 1200, "draws spread evenly");
}

void cheats() {
    Cheats c;
    check(c.original(), "default cheats are the original game");
    c.randomizer = rnd::legacy_run(5, false, 0, 0);
    check(c.original(), "a seed without a mode changes nothing");
    c.randomizer = rnd::legacy_run(5, false, 1, 0);
    check(c.enemy_shuffle() && !c.original(), "the enemy shuffle is not the original game");
    c.randomizer = rnd::legacy_run(5, false, 0, 1);
    check(c.zone_shuffle() && !c.original(), "the zone shuffle is not the original game");
    c.randomizer = {};
    check(!c.zone_shuffle() && c.original(), "seed 0 is off");
    // The snapshot carries the randomizer.
    StageSnapshot snapshot;
    snapshot.stage = "dng101b1";
    snapshot.cheats.randomizer = rnd::legacy_run(77, true, 2, 1);
    const auto back = decode_snapshot(encode_snapshot(snapshot));
    check(back.cheats.randomizer == snapshot.cheats.randomizer,
          "the snapshot keeps the randomizer");
    for (std::uint32_t version = 43; version <= 49; ++version) {
        const auto old = encode_snapshot_as(snapshot, version);
        const auto legacy = decode_snapshot(old);
        check(legacy.cheats.randomizer == snapshot.cheats.randomizer && encode_snapshot_as(legacy, version) == old,
              "unchanged legacy randomizer bytes " + std::to_string(version));
    }
    constexpr rnd::Run full{0x3baa22f1u, rnd::kRulesPlaces, rnd::kPresetFull};
    check(full.world().valid() && full.world().options == 25 && full.world().zones() == 2 && !full.world().starts(),
          "the host's world excludes the start weapons");
    snapshot.cheats.randomizer = full;
    const auto bytes = encode_snapshot(snapshot);
    check(decode_snapshot(bytes).cheats.randomizer == full, "the current snapshot keeps every option");
    const auto refused = [](const auto& input, std::string_view expected) {
        try {
            (void)decode_snapshot(input);
        } catch (const std::exception& e) {
            return std::string_view(e.what()) == expected;
        }
        return false;
    };
    constexpr std::array<std::uint8_t, 9> marker{0xf1, 0x22, 0xaa, 0x3b, 2, 0x19, 1, 0, 0};
    const auto place = std::search(bytes.begin(), bytes.end(), marker.begin(), marker.end());
    check(place != bytes.end() && bytes.end() - place >= 15, "rules 2 use the documented little-endian layout");
    const auto offset = std::size_t(place - bytes.begin());
    for (const int index : {4, 5, 8}) {
        auto bad = bytes;
        bad[offset + std::size_t(index)] |= 32;
        check(refused(bad, "unsupported randomizer in save state"), "unknown rules or options rejected");
    }
    auto later = bytes;
    later[offset + 11] = 1; // length after loading and the play byte
    check(refused(later, kNewerState), "a timed run requires a newer build");
    snapshot.online.enabled = true;
    snapshot.online.present = 1;
    for (const auto run : {full, rnd::legacy_run(77, false, 2, 0), rnd::Run{77, 2, rnd::option::loot_tables},
                           rnd::Run{77, 2, rnd::option::enemies_each}}) {
        snapshot.cheats.randomizer = run;
        check(refused(encode_snapshot(snapshot), "invalid randomizer world in online snapshot"),
              "only the host's current world options may enter online checkpoints");
    }
    snapshot.cheats.randomizer = full.world();
    check(decode_snapshot(encode_snapshot(snapshot)).cheats.randomizer == full.world(), "the world restores without character options");
    auto system = std::make_shared<GameSystem>();
    system->difficulty = 3;
    snapshot.system = system;
    const auto world = decode_snapshot(encode_snapshot(snapshot));
    check(world.cheats.randomizer == full.world() && static_cast<const GameSystem*>(world.system.get())->difficulty == 3,
          "the Ultimate host's world restores online");
    snapshot.cheats.randomizer = full;
    check(refused(encode_snapshot(snapshot), "invalid randomizer world in online snapshot"),
          "private character rules still cannot enter an Ultimate checkpoint");
    snapshot.online = {};
    const auto own = decode_snapshot(encode_snapshot(snapshot));
    check(own.cheats.randomizer == full && static_cast<const GameSystem*>(own.system.get())->difficulty == 3,
          "the complete Ultimate Randomizer run restores offline");
    snapshot.cheats.randomizer = {};
    check(static_cast<const GameSystem*>(decode_snapshot(encode_snapshot(snapshot)).system.get())->difficulty == 3, "Ultimate state round trip");
    system->difficulty = 4;
    check(refused(encode_snapshot(snapshot), kNewerState), "a future difficulty requires a newer build");
    for (const auto* name : {"e_mecha4", "e_mecha5", "e_pharaoh"})
        check(std::string_view(rnd::entry_sequence(name)) == "SQ_NENTR", "use a regular wave entrance");
    check(std::string_view(rnd::entry_sequence("e_other")) == "SQ_ENTR", "other entrances stay");
    check(rnd::borrowed_range2("stag0103", 22500.0f) == 1000000.0f && rnd::borrowed_range2("stag0203", 22500.0f) == 250000.0f &&
              rnd::borrowed_range2("stag0203", 1000000.0f) == 1000000.0f && rnd::borrowed_range2("stag0202", 22500.0f) == 22500.0f,
          "the two wide fields keep borrowed enemies in view");
}

void run_log() {
    using dw4::game::RandomizerLog;
    constexpr rnd::Run full{4242, rnd::kRulesPlaces, rnd::kPresetFull};
    constexpr auto legacy = rnd::legacy_run(123, true, 1, 2);
    RandomizerLog log;
    log.observe(0, legacy, legacy);
    log.observe(1, legacy, {});
    log.observe(1, legacy, legacy);
    check(log.changes.empty(), "changing back before the next step leaves old files unchanged");
    log.observe(1, legacy, full);
    log.observe(2, legacy, full);
    log.observe(3, legacy, {});
    std::vector<std::uint8_t> bytes;
    StateArchive out(bytes);
    log.io(out, 3);
    RandomizerLog back;
    StateArchive in{std::span<const std::uint8_t>(bytes)};
    back.io(in, 3);
    check(in.at_end() && back.changes == std::vector<RandomizerLog::Change>{{1, full}, {3, {}}},
          "the replay sees the new rules before step 1 and off after the last step");
    const auto refused = [&](std::size_t steps, std::vector<std::uint8_t> bad) {
        StateArchive input{std::span<const std::uint8_t>(bad)};
        try {
            RandomizerLog invalid;
            invalid.io(input, steps);
            return false;
        } catch (const std::exception&) {
            return true;
        }
    };
    check(refused(2, bytes), "a change beyond the end of the replay is refused");
    bytes.at(17) = 1;
    check(refused(3, bytes), "changes must be in strict step order");
    bytes.at(17) = 3;
    bytes.at(13) |= 32;
    check(refused(3, bytes), "unknown options in the input log are refused");
}

void families_and_pools() {
    for (const char* boss : {"e_blosso", "e_mammos", "e_skulgrey", "e_anomalo", "e_tonogeko", "e_diabolo", "e_ldknight", "f_luce", "f_devl3"})
        check(rnd::boss_family(boss), std::string("boss stays: ") + boss);
    for (const char* plain : {"e_nume", "e_goburi", "e_mummy", "e_otama", "e_megadra"})
        check(!rnd::boss_family(plain), std::string("shuffleable: ") + plain);
    for (const char* stage : {"stagbs01", "stagbs06", "staggf03", "stagml11", "stagis10"})
        check(rnd::fixed_stage(stage), std::string("fixed stage: ") + stage);
    for (const char* stage : {"dng101b1", "stag0101", "staggf01", "dngq3b1e"}) check(!rnd::fixed_stage(stage), std::string("enemy stage: ") + stage);
    check(rnd::stage_tier("dng101b1") == 1 && rnd::stage_tier("stag0204") == 2 && rnd::stage_tier("dng310f2") == 3 &&
              rnd::stage_tier("dng412b4") == 4 && rnd::stage_tier("dngq8b3e") == 4 && rnd::stage_tier("dngq1b1e") == 1,
          "stage tiers");
    check(rnd::tier_weight(1, 1) > rnd::tier_weight(1, 2) && rnd::tier_weight(1, 2) > rnd::tier_weight(1, 4), "the pool favours the area's tier");
    // The pool of a known stage: its own families first, no bosses, at most 6.
    const auto seed = rnd::sub_seed(42, "enemies");
    const auto pool = rnd::stage_pool(seed, "dng102b3", {}, 0);
    check(pool == std::vector<std::string>{"e_mecha1", "e_nume", "e_ogre", "e_scum"}, "dng102b3's own families");
    const auto runtime = rnd::stage_pool(seed, "unknown01", {"e_nume", "e_blosso", "e_scum"}, 0);
    check(runtime == std::vector<std::string>{"e_nume", "e_scum"}, "an unknown stage uses what it loaded, bosses left out");
    const auto wide = rnd::stage_pool(seed, "dng101b1", {}, 6);
    check(wide.size() == 6 && wide.front() == "e_nume", "extra families fill the pool up to 6");
    check(std::set<std::string>(wide.begin(), wide.end()).size() == wide.size(), "no family twice");
    for (const auto& name : wide) check(!rnd::boss_family(name), "no boss in a pool");
    check(rnd::stage_pool(seed, "dng101b1", {}, 6) == wide, "the pool is a function of seed and stage");
    // Over many seeds a tier 1 stage draws tier 1 families more often than tier 4.
    int low = 0, high = 0;
    for (std::uint32_t s = 1; s <= 300; ++s)
        for (const auto& name : rnd::stage_pool(rnd::sub_seed(s, "enemies"), "dng101b1", {}, 2)) {
            const auto* f = rnd::family(name);
            if (!f || name == "e_nume") continue;
            if (f->tier == 1) ++low;
            if (f->tier == 4) ++high;
        }
    check(low > high, "tier weighting");
    for (const auto& f : rnd::families())
        if (!f.boss) check(f.donor && f.tier >= 1 && f.tier <= 4, std::string("donor and tier for ") + f.name);
}

void zones() {
    const auto entrances = rnd::zone_entrances();
    check(entrances.size() == 9, "nine dungeon entrances in four areas");
    for (const int rule : {rnd::kZoneRuleDerangement, rnd::kZoneRuleAny})
    for (std::uint32_t seed = 1; seed <= 200; ++seed) {
        const auto zone_seed = rnd::sub_seed(seed, "zones");
        const auto perm = rnd::zone_permutation(zone_seed, rule);
        std::set<int> seen(perm.begin(), perm.end());
        check(seen.size() == entrances.size(), "the zone table is a permutation");
        for (std::size_t i = 0; i < perm.size(); ++i) {
            const auto& from = entrances[i];
            const auto& to = entrances[std::size_t(perm[i])];
            check(from.area == to.area, "entrances stay within their area");
            if (rule == rnd::kZoneRuleDerangement) check(perm[i] != int(i), "rule 1: every entrance leads somewhere new");
            // The entrance leads to the new dungeon's first floor at point 0 ...
            const auto in = rnd::zone_remap(zone_seed, rule, from.field, from.dungeon, 0);
            check(in && in->stage == to.dungeon && in->point == 0, "the entrance leads to its new dungeon");
            // ... and that dungeon's way back returns to the entrance used.
            const auto out = rnd::zone_remap(zone_seed, rule, to.dungeon, to.field, to.back_point);
            check(out && out->stage == from.field && out->point == from.back_point, "the way back is coupled");
            // The dialogs name the new targets.
            const auto text_in = rnd::zone_dialog_source(zone_seed, rule, from.field, from.text);
            check(text_in && text_in->stage == to.field && text_in->point == to.text, "the entrance dialog names the new dungeon");
            const auto text_out = rnd::zone_dialog_source(zone_seed, rule, to.dungeon, 10);
            check(text_out && text_out->stage == from.dungeon && text_out->point == 10, "the way back dialog names the field");
        }
        // Everything else keeps its target: towers, floors, lobby, gate
        // disks, defeats on the boat / train, boss chains.
        check(!rnd::zone_remap(zone_seed, rule, "stag0104", "dng103f1", 0), "towers stay");
        check(!rnd::zone_remap(zone_seed, rule, "dng101b1", "dng101b2", 0), "floors stay");
        check(!rnd::zone_remap(zone_seed, rule, "dng101b2", "stagml11", 0), "boss floors lead to the lobby");
        check(!rnd::zone_remap(zone_seed, rule, "dng101b1", "stagml11", 3), "gate disks lead to the lobby");
        check(!rnd::zone_remap(zone_seed, rule, "stag0103", "stag0102", 4), "a defeat on the boat stays");
        check(!rnd::zone_remap(zone_seed, rule, "stag0203", "stag0201", 5), "a defeat on the train stays");
        check(!rnd::zone_remap(zone_seed, rule, "stag0101", "dng101b1", 1), "another point is not the entrance");
        check(!rnd::zone_remap(zone_seed, rule, "stag0304", "dng310f1", 0), "the fortress stays");
        check(!rnd::zone_dialog_source(zone_seed, rule, "stag0101", 33), "other lines stay");
    }
}

// Rule 1 is the round 48 table, bit for bit (bound games keep their
// layout): its derangements leave only two layouts, the one of the lanes'
// story seeds and the one of seeds 5 and 7 (the round 48 review's survey).
// Rule 2 draws every arrangement of an area, the own dungeon included, but
// never the table that changes nothing (47 layouts).
void zone_rules() {
    for (std::uint32_t seed = 1; seed <= 64; ++seed) {
        std::set<int> elements;
        for (int i = 0; i < 4; ++i) {
            const int new_element = rnd::resistance_element(seed, 17, i);
            check(new_element != i && new_element >= 0 && new_element < 4, "a different typed resistance");
            elements.insert(new_element);
        }
        check(elements.size() == 4 && rnd::resistance_element(seed, 17, 4) == 4 && rnd::resistance_element(seed, 17, -1) == -1,
              "the resistance spread, poison and untyped damage remain intact");
    }
    auto layout = [](std::uint32_t seed, int rule) { return rnd::zone_permutation(rnd::sub_seed(seed, "zones"), rule); };
    const std::vector<int> round48_a = {1, 0, 3, 2, 5, 6, 4, 8, 7}; // printed by the round 48 build (f915905)
    const std::vector<int> round48_b = {1, 0, 3, 2, 6, 4, 5, 8, 7};
    for (const std::uint32_t seed : {1u, 2u, 3u, 99u, 777u, 4242u, 12345u, 20261029u})
        check(layout(seed, rnd::kZoneRuleDerangement) == round48_a, "rule 1 keeps the round 48 layout of seed " + std::to_string(seed));
    for (const std::uint32_t seed : {5u, 7u})
        check(layout(seed, rnd::kZoneRuleDerangement) == round48_b, "rule 1 keeps the round 48 layout of seed " + std::to_string(seed));
    std::set<std::vector<int>> rule1, rule2;
    std::array<int, 4> own_area{}; // seeds under rule 2 whose area keeps every entrance's own dungeon
    std::set<std::vector<int>> area3;
    const int seeds = 4000;
    for (std::uint32_t seed = 1; seed <= std::uint32_t(seeds); ++seed) {
        rule1.insert(layout(seed, rnd::kZoneRuleDerangement));
        const auto perm = layout(seed, rnd::kZoneRuleAny);
        rule2.insert(perm);
        area3.insert(std::vector<int>(perm.begin() + 4, perm.begin() + 7));
        for (int area = 1; area <= 4; ++area) {
            bool own = true;
            for (std::size_t i = 0; i < perm.size(); ++i)
                if (rnd::zone_entrances()[i].area == area) own &= perm[i] == int(i);
            own_area[std::size_t(area - 1)] += own;
        }
    }
    check(rule1.size() == 2, "rule 1: two layouts in all, " + std::to_string(rule1.size()));
    check(rule2.size() == 47, "rule 2: every one of the 2 * 2 * 6 * 2 layouts but the unchanged one comes up, " +
                                  std::to_string(rule2.size()));
    std::vector<int> unchanged(rnd::zone_entrances().size());
    for (std::size_t i = 0; i < unchanged.size(); ++i) unchanged[i] = int(i);
    check(!rule2.contains(unchanged), "rule 2 never draws the table that changes nothing");
    // Seeds whose first draw is the unchanged table (2 and 16 before the
    // redraw) draw again; the others keep their first draw.
    check(layout(2, rnd::kZoneRuleAny) != unchanged && layout(16, rnd::kZoneRuleAny) != unchanged, "seeds 2 and 16 draw again");
    check(layout(5, rnd::kZoneRuleAny) == std::vector<int>({1, 0, 3, 2, 5, 4, 6, 7, 8}) &&
              layout(7, rnd::kZoneRuleAny) == std::vector<int>({0, 1, 2, 3, 4, 6, 5, 7, 8}) &&
              layout(14, rnd::kZoneRuleAny) == std::vector<int>({1, 0, 3, 2, 6, 5, 4, 8, 7}),
          "the story run seeds keep their rule 2 layouts");
    check(area3.size() == 6, "rule 2: area 3 takes all six arrangements");
    for (int area = 1; area <= 4; ++area) {
        const double share = double(own_area[std::size_t(area - 1)]) / seeds;
        // Of the 47 layouts, 7 keep area 3 and 23 keep each other area.
        const double expected = area == 3 ? 7.0 / 47 : 23.0 / 47;
        check(share > expected * 0.85 && share < expected * 1.15,
              "rule 2: area " + std::to_string(area) + " keeps its own dungeons in about " + std::to_string(expected) + " of the seeds");
    }
    check(layout(20261029, rnd::kZoneRuleAny) != layout(5, rnd::kZoneRuleAny) || layout(20261029, rnd::kZoneRuleAny) != layout(99, rnd::kZoneRuleAny),
          "rule 2 tells the story seeds apart");
    check(layout(77, rnd::kZoneRuleFields) == unchanged, "field links alone keep the dungeon layout");
    check(layout(77, rnd::kZoneRuleBoth + 1) == layout(77, rnd::kZoneRuleAny), "an unknown rule defaults to the standard dungeon layout");
    check(std::string(rnd::zone_rule_text(1)).find("rule 1") != std::string::npos &&
              std::string(rnd::zone_rule_text(2)).find("rule 2") != std::string::npos,
          "the rules have names");
    Cheats c;
    c.randomizer = rnd::legacy_run(20261029, false, 0, rnd::kZoneRuleAny);
    const std::string text = rnd::spoiler(c);
    check(text.find("rule 2") != std::string::npos, "the spoiler names the rule");
}

void binding() {
    using namespace dw4::game;
    const TestDir files;
    const auto& folder = files.path;
    check(!load_randomizer_binding(folder, 0x1234ABCD), "no bond without the file");
    RandomizerConfig config{4242, true, 2, 1};
    check(config.active(), "an active config");
    check(store_randomizer_binding(folder, 0x1234ABCD, "TESTER", config), "the bond is written");
    check(store_randomizer_binding(folder, 0x00000001, "OTHER", RandomizerConfig{9, false, 1, 0}), "a second bond");
    const auto back = load_randomizer_binding(folder, 0x1234ABCD);
    check(back && *back == config, "the bond reads back");
    const auto other = load_randomizer_binding(folder, 1);
    check(other && other->seed == 9 && other->enemies == 1 && !other->drops && other->zones == 0, "bonds are per character");
    check(!load_randomizer_binding(folder, 2), "an unbound character");
    const auto blocked = folder / "randomizer.ini.tmp";
    check(std::filesystem::create_directory(blocked), "simulate a failed write");
    check(!store_randomizer_binding(folder, 1, "", {}) && load_randomizer_binding(folder, 1) == other &&
              load_randomizer_binding(folder, 0x1234ABCD) == config, "a failed write leaves every saved bond intact");
    std::filesystem::remove(blocked);
    for (bool full : {false, true}) {
        const auto selected = parse_randomizer(full ? "123,full" : "123,light");
        check(selected && selected->run() == rnd::Run{123, 2, full ? rnd::kPresetFull : rnd::kPresetLight}, "preset test syntax");
        check(store_randomizer_binding(folder, 2, "TEST", *selected), "a new preset is stored");
        const auto old = dw4::IniFile::load(folder / "randomizer.ini").value();
        const auto section = "character_00000002";
        check(old.get_int(section, "seed", 0) == 123 && !old.get_bool(section, "drops", true) &&
                  old.get_or(section, "enemies", "") == "wave" && old.get_or(section, "zones", "") == (full ? "dungeons" : "off") &&
                  old.get_int(section, "zone_rule", 0) == (full ? 2 : 0), "an older client keeps entrances and enemies, never whole-table drops");
        check(load_randomizer_binding(folder, 2) == selected, "the run survives a save and reload");
        Cheats live;
        apply_randomizer(*selected, live);
        check(randomizer_from_cheats(live) == *selected && !live.original() &&
                  rnd::spoiler(live).find("[loot per place]") != std::string::npos, "current rules and spoiler");
        for (const auto* key : {"rules", "options"}) {
            auto future = old;
            future.set_int(section, key, 4096);
            check(future.save(folder / "randomizer.ini"), "write an unsupported bond");
            bool unsupported = false;
            check(!load_randomizer_binding(folder, 2, &unsupported) && unsupported, "no fallback to a legacy shuffle on unknown rules");
        }
    }
    check(store_randomizer_binding(folder, 2, "", {}) && !load_randomizer_binding(folder, 2)->active(),
          "switching off removes the versioned options");
    check(write_randomizer_spoiler(folder, 0x1234ABCD, config), "the spoiler log is written");
    std::stringstream text;
    {
        std::ifstream in(folder / "randomizer_1234ABCD_spoiler.txt");
        text << in.rdbuf();
    }
    check(text.str().find("seed 4242") != std::string::npos, "the spoiler names the seed");
    check(text.str().find("[loading zones]") != std::string::npos && text.str().find("[enemy pools]") != std::string::npos,
          "the spoiler lists zones and pools");
    // Config <-> cheats.
    Cheats c;
    apply_randomizer(config, c);
    check(c.randomizer == rnd::legacy_run(4242, true, 2, 1), "the config into the cheats");
    check(randomizer_from_cheats(c) == config, "and back");
    apply_randomizer(RandomizerConfig{4242, false, 0, 0}, c);
    check(!c.randomizer.drops() && !c.enemy_shuffle() && !c.zone_shuffle(), "modes off");
    const auto parsed = parse_randomizer("17,2,0,0");
    check(parsed && parsed->seed == 17 && parsed->enemies == 2 && parsed->zones == 0 && !parsed->drops, "the test variable");
    const auto plain = parse_randomizer("18");
    check(plain && plain->seed == 18 && plain->enemies == 1 && plain->zones == rnd::kZoneRuleCurrent && plain->drops,
          "a bare seed turns everything on (the current zone rule)");
    const auto old_rule = parse_randomizer("18,1,1,1");
    for (const auto* code : {"63-12345", "16-123", "3-12345", "1-42", "0-1"}) {
        const auto selected = parse_randomizer(code);
        check(selected && selected->run().valid(), "shared settings load");
        check(store_randomizer_binding(folder, 3, "CODE", *selected), "save custom settings");
        check(load_randomizer_binding(folder, 3) == selected, "custom settings survive loading");
        check(describe_randomizer(*selected).find(code) != std::string::npos, "custom settings display the code");
    }
    check(parse_randomizer("18,chaos") == parse_randomizer("3-18"), "Chaos code matches the preset");
    check(old_rule && old_rule->zones == rnd::kZoneRuleDerangement, "zones 1: the round 48 rule (old test runs replay)");
    // The zone rule in the bond: a new bond names it, a bond written before
    // the rules were numbered plays rule 1.
    check(store_randomizer_binding(folder, 0x0000BEEF, "RULE2", RandomizerConfig{31, false, 0, rnd::kZoneRuleAny}), "a rule 2 bond");
    {
        const auto ini = dw4::IniFile::load(folder / "randomizer.ini");
        check(ini && ini->get_int("character_0000BEEF", "zone_rule", 0) == 2, "the bond names the rule");
    }
    check(load_randomizer_binding(folder, 0x0000BEEF)->zones == rnd::kZoneRuleAny, "a rule 2 bond reads back as rule 2");
    {
        auto ini = dw4::IniFile::load(folder / "randomizer.ini").value();
        ini.set("character_0000CAFE", "name", "ROUND48");
        ini.set_int("character_0000CAFE", "seed", 20261029);
        ini.set_bool("character_0000CAFE", "drops", true);
        ini.set("character_0000CAFE", "enemies", "each");
        ini.set("character_0000CAFE", "zones", "dungeons");
        check(ini.save(folder / "randomizer.ini"), "a round 48 bond written");
    }
    const auto round48 = load_randomizer_binding(folder, 0x0000CAFE);
    check(round48 && round48->seed == 20261029 && round48->zones == rnd::kZoneRuleDerangement, "a round 48 bond plays rule 1");
    Cheats r48;
    apply_randomizer(*round48, r48);
    check(r48.randomizer.zones() == rnd::kZoneRuleDerangement && r48.zone_shuffle(), "and the cheats carry rule 1");
    // Switching the zones off drops the rule.
    check(store_randomizer_binding(folder, 0x0000BEEF, "", RandomizerConfig{31, true, 0, 0}), "zones off");
    {
        const auto ini = dw4::IniFile::load(folder / "randomizer.ini");
        check(ini && !ini->get("character_0000BEEF", "zone_rule"), "no rule without the zone shuffle");
    }
    // "Play this save without the randomizer": an explicit off bond.
    check(store_randomizer_binding(folder, 0x0000BEEF, "", RandomizerConfig{}), "an off bond");
    const auto off = load_randomizer_binding(folder, 0x0000BEEF);
    check(off && !off->active(), "an off bond is a bond that plays the original game");
    check(choose_randomizer_bond(off.has_value(), false, true, false) == BondChoice::use_bond, "and it wins over active settings");
    // The F1 lines.
    check(describe_randomizer(RandomizerConfig{}) == "the original game", "the original game");
    check(describe_randomizer(RandomizerConfig{12, true, 2, rnd::kZoneRuleAny}) ==
              "seed 12 - enemies: one family per wave, loading zones: dungeon entrances, item drops: shuffled",
          "a bond described: " + describe_randomizer(RandomizerConfig{12, true, 2, rnd::kZoneRuleAny}));
    check(describe_randomizer(RandomizerConfig{12, false, 1, 1}).find("(rule 1: no entrance keeps its own dungeon)") != std::string::npos,
          "an old rule is named");
    // A bond written without a name keeps the stored name (the F1 bind button).
    check(store_randomizer_binding(folder, 0x1234ABCD, "", RandomizerConfig{5, true, 0, 0}), "a rebind without a name");
    {
        const auto ini = dw4::IniFile::load(folder / "randomizer.ini");
        check(ini && ini->get_or("character_1234ABCD", "name", "") == "TESTER", "the stored name stays");
        check(ini && ini->get_int("character_1234ABCD", "seed", 0) == 5, "the new seed is stored");
    }
    // Who gets bound: only new games (test runs: every character unless DW4_RANDOMIZER_BIND=new).
    check(choose_randomizer_bond(true, false, true, false) == BondChoice::use_bond, "a bond wins");
    check(choose_randomizer_bond(true, true, false, false) == BondChoice::use_bond, "a bond wins over inactive settings");
    check(choose_randomizer_bond(false, true, true, false) == BondChoice::bind_settings, "a new game binds the settings");
    check(choose_randomizer_bond(false, false, true, false) == BondChoice::original, "a called old save stays original");
    check(choose_randomizer_bond(false, true, false, false) == BondChoice::original, "settings off: original");
    check(choose_randomizer_bond(false, false, true, true) == BondChoice::bind_settings, "test runs bind a called save");
    check(choose_randomizer_bond(false, false, false, true) == BondChoice::original, "test runs without a randomizer");
}

// ---------------------------------------------------------------------------
// With the game data: borrowed enemies are there to be seen
// ---------------------------------------------------------------------------
struct Stage {
    TestDir files;
    Engine engine;
    ModelCtrlManager* models{};
    Stage(const std::filesystem::path& data, const std::string& stage, std::uint32_t seed)
        : Stage(data, stage, rnd::legacy_run(seed, false, 1, 0)) {}
    Stage(const std::filesystem::path& data, const std::string& stage, rnd::Run run, int members = 1) : engine(data) {
        engine.set_card_root(files.path);
        engine.cheats().fast_loading = true;
        engine.cheats().randomizer = run;
        models = engine.get<ModelCtrlManager>();
        auto* sys = engine.get<GameSystem>();
        sys->direct_start = true;
        sys->ninzu = members;
        for (int i = 0; i < members; ++i) sys->players[std::size_t(i)].joined = true;
        engine.request_stage(stage);
        for (int i = 0; i < 3000 && (engine.stage_name() != stage || !engine.stage_active() || engine.loading()); ++i) step();
        check(engine.stage_active() && !engine.loading(), stage + " loads");
    }
    void step(int count = 1) {
        for (int i = 0; i < count; ++i) {
            if (auto* player = models->find(engine.get<GameSystem>()->players[0].digimon, 0)) player->muteki = 600.0f;
            engine.step({});
            if (!engine.held()) engine.traverse_scene();
        }
    }
    // The nodes below the scene's root; `shown`: past open switches only.
    std::set<const Node*> scene(bool shown) {
        std::set<const Node*> seen;
        std::vector<const Node*> open{engine.global_root()};
        while (!open.empty()) {
            const auto* node = open.back();
            open.pop_back();
            if (!node || (shown && node->hidden) || !seen.insert(node).second) continue;
            for (std::size_t i = 0; i < node->children.size(); ++i)
                if (!shown || node->child_enabled(i)) open.push_back(node->children[i]);
        }
        return seen;
    }
};

void weapon_shop(const std::filesystem::path& data) {
    const auto offers = [&](rnd::Run run) {
        Stage stage(data, "stagml13", run);
        auto& e = stage.engine;
        stage.step(240); // Wait for the shop's fade-in before opening WPU.
        auto& first = e.get<GameSystem>()->players[0];
        check(first.stats.ready, "shop has a player");
        first.stats.level = 50;
        Packet open;
        open.strings = {"WPU"};
        open.ints.push_back(0);
        e.messenger().send(e, "SUBWND", std::nullopt, -1, "GENERATE", open);
        stage.step(60);
        const auto& stock = *e.get<SubWindowManager>()->shop_stock(6);
        std::multiset<int> out;
        for (const auto& item : stock) if (item) out.insert(item->record);
        check(!out.empty(), "weapon shop has stock");
        return out;
    };
    const auto normal = offers({12345, rnd::kRulesPlaces, rnd::kPresetLight});
    const rnd::Run shops{12345, rnd::kRulesPlaces, rnd::custom_options(8)};
    auto extra = offers(shops);
    check(extra == offers(shops), "a new visit to the shop repeats the seed's offers");
    for (const int item : normal) {
        const auto found = extra.find(item);
        check(found != extra.end(), "the shop keeps every original weapon");
        extra.erase(found);
    }
    check(extra.size() == 3 && std::set<int>(extra.begin(), extra.end()).size() == 3 &&
          std::none_of(extra.begin(), extra.end(), [&](int item) { return normal.contains(item); }),
          "three distinct additional weapons at level 50");
}

void active_runs(const std::filesystem::path& data) {
    constexpr rnd::Run full{4242, rnd::kRulesPlaces, rnd::kPresetFull};
    Stage stage(data, "dng101b1", full);
    auto& engine = stage.engine;
    auto* sys = engine.get<GameSystem>();
    auto* db = engine.get<DatabaseManager>();
    auto& player = sys->players[0];
    check(player.stats.ready && db && engine.stage_snapshot(), "a full run has a player and a snapshot");
    const auto snapshot = decode_snapshot(engine.snapshot_bytes(SnapshotForm::raw));
    check(snapshot.cheats.randomizer == full, "offline snapshots carry all options");
    const auto weapons = [&] {
        std::array<int, 3> records{};
        for (std::size_t i = 0; i < records.size(); ++i)
            records[i] = player.devices.at(std::size_t(player.power_socket.at(i))).record;
        return records;
    };
    std::array<int, 3> own{};
    for (std::size_t i = 0; i < own.size(); ++i)
        own[i] = db->number("shinka", player.stats.species, "INI_WEAPON" + std::to_string(i + 1)).value();
    const auto initial = rnd::starter_loadout(full.seed, own[0]);
    check(weapons() == initial && initial[1] == 275, "new offline Digimon starts with the seed's three weapons");
    const auto card = sys->make_record(engine, 0);
    int changed = 0;
    for (const auto* table : GameSystem::item_tables)
        for (int i = 0; i < db->rows(table); ++i) {
            const auto mapped = GeneraterManager::randomized_record(engine, table, i);
            check(mapped == rnd::place_record(full.seed, engine.stage_name(), table, i), "the game uses the place's loot");
            if (!rnd::loot_kind(table, i)) check(mapped == i, "fixed items keep their original record");
            changed += int(mapped != i);
        }
    check(changed > 0, "the current place changes some gear");
    // The full-table draws for this seed in 0.4.0. These include records
    // intentionally outside the new place shuffle.
    engine.cheats().randomizer = rnd::legacy_run(4242, true, 0, 0);
    check(GeneraterManager::randomized_record(engine, "weapon", 0) == 100 &&
              GeneraterManager::randomized_record(engine, "weapon", 275) == 48 &&
              GeneraterManager::randomized_record(engine, "armor1", 0) == 4 &&
              GeneraterManager::randomized_record(engine, "armor2", 0) == 18 &&
              GeneraterManager::randomized_record(engine, "abChip", 0) == 12,
          "the legacy table shuffle keeps the same results");
    engine.cheats().randomizer = {};
    sys->create_player(engine, 0);
    check(weapons() == own, "original weapons when the randomizer is off");
    sys->apply_record(engine, 0, card, false);
    sys->prepare_player(engine, 0);
    check(weapons() == initial, "a loaded character keeps the actual weapons, regardless of the run");

    OnlineRules online;
    online.enabled = true;
    online.present = 1;
    engine.set_online(online);
    engine.cheats().randomizer = full.world();
    const auto hash = engine.net_fingerprint();
    check(engine.set_creation_run(full) && hash == engine.net_fingerprint(), "the own run does not enter the peer check");
    check(!engine.set_creation_run({77, 2, rnd::option::loot_tables}) &&
              !engine.set_creation_run({77, 2, rnd::option::weak_points}) &&
              !engine.set_creation_run(rnd::legacy_run(77, false, 1, 0)) && engine.creation_run() == full,
          "invalid character options leave the previous run alone");
    engine.cheats().randomizer = {};
    check(hash != engine.net_fingerprint(), "a different world changes the peer check");
    sys->create_player(engine, 0);
    check(weapons() == own, "an online direct start never depends on private creation options");
    sys->direct_start = false; // a real new character at the title
    sys->create_player(engine, 0);
    check(weapons() == initial, "a randomizer character in an original world gets its own weapons");
    check(engine.set_creation_run({}), "normal character selected");
    engine.cheats().randomizer = full.world();
    sys->create_player(engine, 0);
    check(weapons() == own, "a normal character in a randomizer world keeps its regular start");
    engine.set_online({});
}

void missing_donor(const std::filesystem::path& data) {
    const TestDir files;
    constexpr rnd::Run full{4242, rnd::kRulesPlaces, rnd::kPresetFull};
    const std::string stage = "dng101b1";
    const auto pool = rnd::stage_pool(rnd::sub_seed(full.seed, "enemies"), stage, {}, rnd::kPoolExtra);
    const auto& borrowed = pool.at(1);
    const std::string donor = rnd::family(borrowed)->donor;
    check(donor != stage, "the test breaks only a foreign package");
    std::ofstream(files.path / (donor + ".igb"), std::ios::binary) << "broken donor";
    for (const int mode : {0, 1, 2}) {
        Engine engine(data);
        engine.set_resource_overrides({files.path});
        engine.set_card_root(files.path / "cards");
        if (mode == 1) engine.set_lan_session(true);
        if (mode == 2) {
            OnlineRules rules;
            rules.enabled = true;
            rules.present = 1;
            engine.set_online(rules);
        }
        engine.cheats().fast_loading = true;
        engine.cheats().randomizer = mode == 2 ? full.world() : full;
        engine.get<GameSystem>()->direct_start = true;
        engine.get<GameSystem>()->players[0].joined = true;
        engine.request_stage(stage);
        bool refused = false;
        try {
            for (int i = 0; i < 3000 && (!engine.stage_active() || engine.loading()); ++i) {
                engine.step({});
                if (!engine.held()) engine.traverse_scene();
            }
        } catch (const std::runtime_error& error) {
            if (!std::string_view(error.what()).starts_with("randomizer: enemy pool load " + donor + " failed:")) throw;
            refused = true;
        }
        if (mode == 2) engine.set_online({});
        check(refused == (mode != 0), "LAN and online fail the load instead of playing different waves");
        if (!refused) {
            const auto& available = engine.randomizer_pool();
            check(engine.stage_active() && !available.empty() && std::find(available.begin(), available.end(), borrowed) == available.end(),
                  "offline a missing donor leaves only available enemies");
        }
    }
}

// A donor stage has one enemy scene for all its families, named after one of
// them, and one scene for its effect models. Up to 0.2.10 only a scene with
// the borrowed family's own name came along: 12 of the 21 families fought
// without a body, and no borrowed family's shots were drawn.
void borrowed_bodies(const std::filesystem::path& data) {
    const std::string stage = "dng101b1"; // (it brings only Numemon itself)
    std::set<std::string> missing;
    for (const auto& family : rnd::families())
        if (!family.boss && std::string_view(family.name) != "e_nume") missing.insert(family.name);
    const auto wanted = missing.size();
    std::string without_scene, without_body;
    int loads = 0, effects = 0;
    for (std::uint32_t seed = 1; !missing.empty() && seed < 1000; ++seed) {
        const auto pool = rnd::stage_pool(rnd::sub_seed(seed, "enemies"), stage, {}, rnd::kPoolExtra);
        // (Only seeds that bring at least two families not seen yet, one at the end.)
        const auto fresh = std::count_if(pool.begin(), pool.end(), [&](const auto& name) { return missing.contains(name); });
        if (fresh < std::min<std::ptrdiff_t>(2, std::ptrdiff_t(missing.size()))) continue;
        ++loads;
        Stage run(data, stage, rnd::Run{seed, rnd::kRulesPlaces, rnd::kPresetLight});
        const auto hung = run.scene(false);
        for (const auto& ram : run.models->rams()) {
            if (!ram->node) continue;
            effects += ram->info_name.starts_with("x_") ? 1 : 0;
            if (!hung.contains(ram->node) && without_scene.find(" " + ram->info_name + " ") == std::string::npos) without_scene += " " + ram->info_name + " ";
        }
        const auto rows = run.engine.get<DatabaseManager>()->texts("enemy", "MODEL");
        for (const auto& name : pool) {
            if (missing.erase(name) == 0) continue;
            check(run.engine.randomizer_donor(name), name + " is borrowed in " + stage);
            const auto row = std::find(rows.begin(), rows.end(), name);
            const auto* player = run.models->player(0);
            check(row != rows.end() && player && player->node, name + " has a record, and a player is there");
            const auto& at = player->node->matrix;
            Packet generate;
            generate.vectors = {{at(3, 0) + 20.0f, at(3, 1), at(3, 2)}, {}};
            const auto* entry = rnd::entry_sequence(name);
            check(run.models->has_sequence(name, entry), name + " has an ordinary entrance");
            generate.strings.emplace_back(entry);
            generate.ints = {int(row - rows.begin()), 100};
            run.engine.messenger().send(run.engine, "MODELCTRL", name, 0, "GENERATE", generate);
            run.step(5);
            const auto* enemy = run.models->find(name, 0);
            check(enemy && enemy->generated && enemy->node, name + " is generated");
            if (!run.scene(true).contains(enemy->node)) without_body += " " + name;
        }
    }
    check(missing.empty(), "a seed for every family");
    std::cout << "borrowed families: " << wanted << " in " << loads << " loads of " << stage << ", " << effects << " effect models\n";
    check(without_body.empty() && without_scene.empty(),
          "borrowed enemies without a body:" + without_body + "; models outside the scene:" + without_scene);
}

// A sequence of the same name can be something else in another family:
// Infermon enters dng412b4 with SQ_SWON, which in Minotarumon only turns
// labels and leaves the body switched off.
void borrowed_entry(const std::filesystem::path& data) {
    Stage run(data, "dng412b4", 1);
    check(run.models->has_sequence("e_minotaru", "SQ_SWON"), "Minotarumon has a sequence of that name");
    Packet start;
    start.strings.emplace_back("GENE-05");
    run.engine.messenger().send(run.engine, "GENERATER", std::nullopt, -1, "START", start);
    std::map<std::string, int> seen;
    for (int i = 0; i < 400 && seen.empty(); ++i) {
        run.step();
        for (const auto& wave : run.engine.get<GeneraterManager>()->waves())
            if (wave.name == "GENE-05")
                for (std::size_t m = 0; m < wave.members.size(); ++m) seen[wave.models[m]] = wave.members[m];
    }
    check(seen.contains("e_minotaru") && seen.size() >= 3, "GENE-05 of dng412b4 mixes Minotarumon in with seed 1");
    run.step(5);
    const auto shown = run.scene(true);
    for (const auto& [name, index] : seen) {
        const auto* enemy = run.models->find(name, index);
        check(enemy && enemy->generated && shown.contains(enemy->node), name + " enters dng412b4 visibly (" + (enemy ? enemy->seq_name : "") + ")");
    }
}

// Undead Yard's own hit scripts update both the killer's score and the
// party total. A foreign family's ordinary hit script has no such block.
// Use a real generator so the engine knows which monster it replaced.
void yard_score(const std::filesystem::path& data) {
    const auto play = [&](rnd::Run run, bool borrowed, int shooter = 0, bool lethal = true) {
        Stage stage(data, "dngq2b1e", run, shooter + 1);
        auto& e = stage.engine;
        const std::string what = "Undead Yard seed " + std::to_string(run.seed) + ", slot " + std::to_string(shooter) + ": ";
        e.flags()[377] = 1;
        e.set_pad_input_enabled(true);
        std::array<dw4::PadSample, 4> pads{};
        for (int i = 0; i <= shooter; ++i) pads[std::size_t(i)].connected = true;
        for (int f = 0; f < 2500; ++f) {
            pads[0].buttons = f % 16 == 3 ? dw4::pad_button::a : 0;
            e.step(pads);
            if (!e.held()) e.traverse_scene();
            if (e.flag_on(385) && e.counter(0) > 0 && !e.demo().running()) break;
        }
        check(e.counter(2) == 902 && e.counter(0) > 0, what + "the quest is running");
        Packet start;
        start.strings.emplace_back("GENE-01");
        e.messenger().send(e, "GENERATER", std::nullopt, -1, "START", start);
        ModelCtrlManager::ModelRam* target = nullptr;
        for (int f = 0; f < 400 && !target; ++f) {
            stage.step();
            for (const auto& wave : e.get<GeneraterManager>()->waves())
                if (wave.name == "GENE-01" && !wave.members.empty())
                    target = stage.models->find(wave.models.at(0), wave.members[0]);
        }
        check(target && target->generated, what + "GENE-01 spawned a monster");
        const std::string script = "hit_" + target->info_name + ".lua";
        check(e.randomizer_donor(target->info_name) == borrowed && e.script_mentions(script, "g_counter_total") != borrowed,
              what + "expected " + (borrowed ? "a borrowed" : "a local") + " monster, got " + target->info_name);
        // Keep another slot's previous kills. Reading only the killer's
        // number would miss a stale party HUD or a reset of the other slots.
        e.counters()[3] = 12;
        e.counters()[4] = 7;
        const auto number = [&](std::string_view name, int slot) {
            const Messenger::PortOnly scope(e.messenger());
            Packet value;
            e.messenger().send(e, "NUMBERCTRL", name, slot, "GETVALUE", value);
            return value.integer(0, -1);
        };
        const int first = number("questnm0", 0), total = number("questnm1", 0);
        auto& player = e.get<GameSystem>()->players[std::size_t(shooter)];
        player.stats.meichuritsu = player.stats.tsuyosa = 1000;
        target->hp = lethal ? 1 : 10000;
        ModelScriptContext hit;
        hit.category = "ENEMY";
        hit.name = target->info_name;
        hit.index = target->index;
        hit.shooter = shooter;
        hit.shooter_name = player.digimon;
        hit.bullet_kind = 10000;
        e.push_model_context(std::move(hit));
        const bool ran = e.run_script(script);
        e.pop_model_context();
        if (!lethal) {
            check(ran && target->hp > 0 && target->hp < 10000, what + script + " hit without defeating the target");
            check(e.counter(3) == 12 && e.counter(4) == 7 && number("questnm0", 0) == first && number("questnm1", 0) == total,
                  what + "no score on a nonlethal hit");
            return;
        }
        check(ran && target->hp <= 0, what + script + " defeated the target");
        check(e.counter(3) == 12 + (shooter == 0) && e.counter(4) == 7 + (shooter == 1) && !e.counter(5) && !e.counter(6),
              what + script + " must credit exactly one kill to the shooter");
        check(number("questnm0", shooter) == (shooter == 0 ? 13 : 8) && number("questnm1", 0) == 20,
              what + script + " updates the shooter's HUD and the party total");
        if (shooter == 1) check(number("questnm0", 0) == first, what + "the first player's HUD stays unchanged");
    };
    play({}, false);
    constexpr rnd::Run light{924, rnd::kRulesPlaces, rnd::kPresetLight};
    play(light, true);
    play(light, true, 1);
    play(light, true, 0, false);
    play({1053, rnd::kRulesPlaces, rnd::option::enemies_each}, true);
}
} // namespace

int main(int argc, char** argv) {
    try {
        seeds();
        cheats();
        run_log();
        families_and_pools();
        zones();
        zone_rules();
        binding();
        std::string data = argc > 1 ? argv[1] : "";
        if (data.empty())
            if (const char* env = std::getenv("DW4_TEST_DATA")) data = env;
        if (!data.empty() && std::filesystem::exists(data)) {
            active_runs(data);
            weapon_shop(data);
            missing_donor(data);
            borrowed_bodies(data);
            borrowed_entry(data);
            yard_score(data);
        } else {
            std::cout << "borrowed enemies skipped (no game data: DW4_TEST_DATA)\n";
        }
    } catch (const std::exception& error) {
        std::cerr << "randomizer test failed after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
    std::cout << "randomizer tests passed (" << checks << " checks)\n";
    return 0;
}
