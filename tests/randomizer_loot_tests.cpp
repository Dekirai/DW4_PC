// The randomizer's loot and start weapons by rules 2
// (dw4/engine/randomizer_loot.hpp).
// Without the game data:
//  - tables: every record of the four equipment tables is of one kind and
//    grade or never moves; every floor belongs to one place;
//  - dealing: over 10,000 seeds no kind comes twice in an area before all came
//    once, every place gets every kind equally often, all floors of a place
//    drop the same kinds and a find keeps its group and grade;
//  - start weapons: three that are wielded three ways, the first one another
//    way than the partner's own;
//  - pinned: the tables, 20 seeds and their start weapons are those of
//    tests/randomizer_rules2.txt (argument 1). Games that exist hold on to
//    them: a change needs a new number of the rules, not a new file.
// With it (argument 2, the CMake cache value DW4_TEST_DATA):
//  - equal strength: what a find gains or loses at most in price, training,
//    level, users and in EXP, Bits and luck;
//  - places: the table of places is what the generators of the disc drop;
//  - value: the price of all finds of a whole game over 10,000 seeds, for one
//    to four players, and how much of the equipment changes at all.
//   dw4_randomizer_loot_tests --export FILE    writes the pinned file
#include "dw4/engine/engine.hpp"
#include "dw4/engine/igb_view.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/random.hpp"
#include "dw4/engine/randomizer.hpp"
#include "dw4/engine/randomizer_loot.hpp"
#include "dw4/igb_document.hpp"
#include "dw4/resources.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace {
using namespace dw4::engine;
namespace rnd = dw4::engine::randomizer;
using rnd::LootGroup;
long long checks{};
void check(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
void check(bool condition, const std::string& message) { check(condition, message.c_str()); }
std::string str(long long value) { return std::to_string(value); }

constexpr std::uint32_t kSeeds = 10000;
struct Table {
    const char* name;
    int rows;
};
constexpr Table kTables[] = {{"weapon", 277}, {"armor1", 32}, {"armor2", 45}, {"abChip", 186}};

// ---------------------------------------------------------------------------
// The tables
// ---------------------------------------------------------------------------
// Written a second time: what never moves.
bool stays(std::string_view table, int row) {
    if (table == "weapon") return row >= 250;
    if (table == "armor1") return row >= 27;
    if (table == "armor2") return (row >= 30 && row < 36) || row >= 42;
    return row == 185;
}

void tables() {
    const auto groups = rnd::loot_groups();
    check(int(groups.size()) == rnd::kLootGroups, "eight groups");
    for (int g = 0; g < rnd::kLootGroups; ++g) check(groups[std::size_t(g)].group == LootGroup(g), "in the order of their numbers");
    int moving = 0;
    for (const auto& table : kTables) {
        std::map<std::tuple<int, int, int>, int> seen;
        for (int row = 0; row < table.rows; ++row) {
            const auto at = std::string(table.name) + " " + str(row);
            const auto kind = rnd::loot_kind(table.name, row);
            check(kind.has_value() != stays(table.name, row), at + " moves or stays");
            if (!kind) continue;
            ++moving;
            check(rnd::loot_row(*kind) == row, at + ": kind and grade give the record back");
            check(std::string_view(rnd::loot_group(kind->group).table) == table.name, at + ": the group's table");
            check(seen.emplace(std::tuple(int(kind->group), kind->kind, kind->grade), row).second, at + ": one record per kind and grade");
        }
        for (const int row : {-1, -25, table.rows, table.rows + 1000}) check(!rnd::loot_kind(table.name, row), "no record " + str(row));
    }
    check(moving == 250 + 27 + 36 + 185, "498 records move: " + str(moving));
    int rows = 0;
    for (const auto& g : groups) rows += int(g.first.size()) * g.grades;
    check(rows == moving, "every row of a group is a record");
    for (const char* table : {"conItem", "insItem", "impItem", "enemy", ""})
        for (int row = 0; row < 26; ++row) check(!rnd::loot_kind(table, row), std::string("nothing moves in ") + table);

    std::set<std::string_view> names;
    for (const auto& place : rnd::loot_places()) {
        const std::string_view name = place.name;
        check(names.insert(name).second && rnd::loot_place(name) == &place, "a place stands once: " + std::string(name));
        check(place.area >= 1 && place.area <= 4 && place.groups != 0, "area and finds of " + std::string(name));
        // Quests, boss rooms and the fortress draw for themselves.
        const bool own = name.starts_with("dngq") || name.starts_with("stagbs") || name.starts_with("staggf");
        check(place.dealt == !own, "who is dealt: " + std::string(name));
        if (!own) check(place.area == rnd::stage_tier(name), "its area: " + std::string(name));
    }
    const auto place = [](std::string_view stage) {
        const auto* found = rnd::loot_place(stage);
        return std::string(found ? found->name : "");
    };
    check(place("dng101b1") == "dng101" && place("dng101b2") == "dng101" && place("dng310f3") == "dng310", "all floors of a dungeon are one place");
    check(place("dngq4b1e") == "dngq4" && place("dngq4b2v") == "dngq4" && place("dngq8b3h") == "dngq8", "and of a quest, on every difficulty");
    for (const char* stage : {"", "stagml11", "stag0001", "stag0103", "stag0203", "stagbs04", "stagbs05", "dng999b1", "dngq5b1e", "stag01", "stag0101x"})
        check(place(stage).empty(), std::string("no place: ") + stage);
}

// ---------------------------------------------------------------------------
// The dealing
// ---------------------------------------------------------------------------
void dealing() {
    const auto places = rnd::loot_places();
    std::vector<std::array<std::array<int, 8>, 8>> hits(places.size()); // place, group, kind
    std::map<std::pair<int, int>, std::size_t> members;                 // area, group: places dealt to
    for (const auto& place : places)
        for (int g = 0; g < rnd::kLootGroups; ++g)
            if (place.dealt && place.holds(LootGroup(g))) ++members[{place.area, g}];
    for (std::uint32_t seed = 1; seed <= kSeeds; ++seed) {
        std::map<std::pair<int, int>, std::array<int, 8>> area;
        std::set<std::tuple<int, int, int>> cores;
        for (std::size_t i = 0; i < places.size(); ++i)
            for (int g = 0; g < rnd::kLootGroups; ++g) {
                const int kind = rnd::place_kind(seed, places[i], LootGroup(g));
                const int kinds = int(rnd::loot_groups()[std::size_t(g)].first.size());
                check(places[i].holds(LootGroup(g)) ? kind >= 0 && kind < kinds : kind == -1, "a kind of the group, none for a group the place has not");
                if (kind < 0) continue;
                if (places[i].dealt && LootGroup(g) == LootGroup::core)
                    check(cores.emplace(places[i].area, places[i].core_deck, kind).second, "different Cores in each deal of three");
                ++hits[i][std::size_t(g)][std::size_t(kind)];
                if (places[i].dealt) ++area[{places[i].area, g}][std::size_t(kind)];
            }
        for (const auto& [key, count] : area) {
            const auto end = count.begin() + std::ptrdiff_t(rnd::loot_groups()[std::size_t(key.second)].first.size());
            const auto [low, high] = std::minmax_element(count.begin(), end);
            if (*high - *low > 1) check(false, "seed " + str(seed) + ", area " + str(key.first) + ": a kind twice before all came once");
            ++checks;
        }
    }
    for (std::size_t i = 0; i < places.size(); ++i)
        for (int g = 0; g < rnd::kLootGroups; ++g) {
            if (!places[i].holds(LootGroup(g))) continue;
            const std::size_t kinds = rnd::loot_groups()[std::size_t(g)].first.size();
            const double expected = double(kSeeds) / double(kinds), spread = 5 * std::sqrt(expected);
            for (std::size_t k = 0; k < kinds; ++k)
                check(std::abs(hits[i][std::size_t(g)][k] - expected) < spread,
                      std::string(places[i].name) + ", group " + str(g) + ", kind " + str((long long)k) + ": as often as the others, " + str(hits[i][std::size_t(g)][k]));
        }
    // Two places of an area do not go together: over the seeds two dungeons
    // of area 1 drop the same light weapons only when the deck started again
    // (six places, four kinds).
    int same = 0;
    for (std::uint32_t seed = 1; seed <= kSeeds; ++seed)
        same += rnd::place_kind(seed, places[0], LootGroup::light_weapon) == rnd::place_kind(seed, places[1], LootGroup::light_weapon);
    check(same > int(kSeeds) * 2 / 15 * 9 / 10 && same < int(kSeeds) * 2 / 15 * 11 / 10, "two of the fifteen pairs share a kind: " + str(same));

    // The records: the same for all floors, the place's kind, the find's grade.
    for (std::uint32_t seed = 1; seed <= 50; ++seed)
        for (const auto& place : places) {
            std::string floor = place.name;
            if (floor.starts_with("dng")) floor += floor.starts_with("dngq") ? "b2e" : "b2";
            for (const auto& table : kTables)
                for (int row = -1; row <= table.rows; ++row) {
                    const int found = rnd::place_record(seed, place.name, table.name, row);
                    const auto from = rnd::loot_kind(table.name, row), to = rnd::loot_kind(table.name, found);
                    if (found != rnd::place_record(seed, floor, table.name, row)) check(false, "every floor of a place drops the same kinds");
                    if (!from || !place.holds(from->group)) {
                        if (found != row) check(false, std::string(table.name) + " " + str(row) + " stays in " + place.name);
                    } else if (!to || to->group != from->group || to->grade != from->grade || to->kind != rnd::place_kind(seed, place, from->group)) {
                        check(false, std::string(table.name) + " " + str(row) + " becomes the place's kind of the same strength in " + place.name);
                    }
                    ++checks;
                }
        }
    for (const char* stage : {"stagml11", "stag0001", "mod_stage"}) check(rnd::place_record(7, stage, "weapon", 30) == 30, "no place, the original find");
    for (const char* table : {"insItem", "conItem", "impItem"})
        for (int row = 0; row < 26; ++row) check(rnd::place_record(7, "dng101b1", table, row) == row, "Bits, X-Data, plugs, disks and key items stay");
}

// ---------------------------------------------------------------------------
// The start weapons
// ---------------------------------------------------------------------------
void start_weapons() {
    for (int own = 266; own <= 269; ++own) {
        std::set<int> third;
        for (std::uint32_t seed = 1; seed <= 256; ++seed) {
            const auto rolls = rnd::starter_loadout(seed, own);
            check(rolls == rnd::starter_loadout(seed, own) && rnd::start_weapon_style(rolls[0]) == rnd::start_weapon_style(own) &&
                  rolls[1] == 275 && rolls[2] >= 266 && rolls[2] < 275 && rolls[2] != rolls[0], "usable specialty, pistol, random third");
            third.insert(rolls[2]);
        }
        check(third.size() == 9, "each non-pistol starter can be third");
    }
    std::map<int, int> hand, bag;
    std::set<std::set<int>> sets;
    for (int own = 266; own <= 270; ++own) { // (270 stands for "no start weapon known" below)
        const int weapon = own == 270 ? 0 : own;
        for (std::uint32_t seed = 1; seed <= kSeeds; ++seed) {
            const auto three = rnd::start_weapons(seed, weapon);
            check(three == rnd::start_weapons(seed, weapon), "a function of seed and partner");
            std::set<int> styles;
            for (const int record : three) {
                check(record >= 266 && record <= 275, "one of the ten");
                styles.insert(rnd::start_weapon_style(record));
                if (own != 270) ++bag[record];
            }
            check(styles.size() == 3 && !styles.contains(-1), "wielded three ways");
            if (own != 270) {
                check(rnd::start_weapon_style(three[0]) != rnd::start_weapon_style(own), "the first one another way than the partner's own");
                ++hand[three[0]];
                sets.insert(std::set<int>(three.begin(), three.end()));
            }
        }
    }
    check(hand.size() == 10 && bag.size() == 10, "all ten come up, in the hand too");
    // (Over four partners every weapon of a style that is a partner's own has
    // three partners to be first for, gun and claw have four.)
    for (const auto& [record, count] : hand) {
        const double expected = rnd::start_weapon_style(record) >= 4 ? 4.0 * kSeeds / 8 : 3.0 * kSeeds / 8;
        check(std::abs(count - expected) < 5 * std::sqrt(expected), "weapon " + str(record) + " first in " + str(count) + " of " + str(4 * kSeeds));
    }
    // 10 weapons, 4 pairs and 2 single ones: 3 ways out of 6, times 2 for each pair among them.
    check(sets.size() == 88, "every set of three ways comes up: " + str((long long)sets.size()));
    check(rnd::start_weapon_style(265) == -1 && rnd::start_weapon_style(276) == -1, "signature weapons and the placeholder have no part in it");
}

// ---------------------------------------------------------------------------
// The pinned file
// ---------------------------------------------------------------------------
constexpr std::uint32_t kPinned[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 77, 99, 777, 4242, 12345, 20261029, 1u << 30, 2147483647u};

std::string pinned() {
    std::ostringstream out;
    out << "# The randomizer's rules 2 (dw4/engine/randomizer_loot.hpp), written by dw4_randomizer_loot_tests --export.\n"
           "# Games that exist hold on to these tables and draws: a change needs a new number of the rules.\n"
           "# group NAME TABLE GRADES: the first record of every kind\n";
    for (const auto& g : rnd::loot_groups()) {
        out << "group " << g.name << ' ' << g.table << ' ' << g.grades << ':';
        for (const int first : g.first) out << ' ' << first;
        out << '\n';
    }
    out << "# place NAME AREA dealt CORE_DECK|own: the groups found there\n";
    for (const auto& p : rnd::loot_places()) {
        out << "place " << p.name << ' ' << p.area;
        if (p.dealt) out << " dealt " << int(p.core_deck) << ':';
        else out << " own:";
        for (const auto& g : rnd::loot_groups())
            if (p.holds(g.group)) out << ' ' << g.name;
        out << '\n';
    }
    out << "# seed NUMBER; start OWN: the three start weapons of the partner with that weapon; PLACE: its kind of every group, - for none\n";
    for (const auto seed : kPinned) {
        out << "seed " << seed << '\n';
        for (int own = 266; own <= 269; ++own) {
            out << "start " << own << ':';
            for (const int record : rnd::start_weapons(seed, own)) out << ' ' << record;
            out << '\n';
        }
        for (const auto& p : rnd::loot_places()) {
            out << p.name << ':';
            for (const auto& g : rnd::loot_groups()) {
                const int kind = rnd::place_kind(seed, p, g.group);
                out << ' ';
                if (kind < 0) out << '-';
                else out << kind;
            }
            out << '\n';
        }
    }
    return out.str();
}

void pinned_file(const std::string& path) {
    std::ifstream in(path); // (text mode: a checkout with CR line ends reads the same)
    check(bool(in), "no file " + path);
    std::istringstream now(pinned());
    std::string file, mine;
    for (int line = 1;; ++line) {
        const bool a = bool(std::getline(in, file)), b = bool(std::getline(now, mine));
        if (!a && !b) break;
        check(a == b && file == mine, "rules 2 changed, line " + str(line) + " of the pinned file: \"" + file + "\", now \"" + mine + "\"");
    }
}

// ---------------------------------------------------------------------------
// With the game data
// ---------------------------------------------------------------------------
struct Drop {
    int table{}; // of kTables
    int row{};
    int weight{};
};
struct DropList {
    const rnd::LootPlace* place{};
    int players{}, difficulty{}, times{}; // times: how many enemies of the generator leave from it
    std::vector<Drop> drops;
};

struct Disc {
    dw4::MountedResources resources;
    dw4::IgbDocument common;
    Engine engine;
    DatabaseManager* db;
    explicit Disc(const std::filesystem::path& data)
        : resources(dw4::MountedResources::open(data)), common(dw4::read_igb_document(resources.read("dng101b1/separate/usa_pack.igb"))), engine(data),
          db(engine.get<DatabaseManager>()) {
        check(db && common.info_list_reference, "the common data has the tables");
        for (const auto& element : common.object_list(*common.info_list_reference))
            if (element)
                if (const ObjectView info(&common, *element); info.type() == "beDBManagerInfo") db->add_info(engine, info);
    }
    int number(std::string_view table, int row, std::string_view column) const {
        const auto value = db->number(table, row, column);
        check(value.has_value(), std::string(table) + " " + str(row) + " has a " + std::string(column));
        return *value;
    }
};

void equal_strength(const Disc& disc) {
    for (const auto& table : kTables) check(disc.db->rows(table.name) == table.rows, std::string("the rows of ") + table.name);
    // Price of the best kind against the worst of the same grade, at most.
    constexpr double kGain[] = {1.43, 1.32, 1.31, 1.27, 1.51, 1.0, 1.21, 1.0};
    for (const auto& g : rnd::loot_groups()) {
        double gain = 1;
        int training = 0;
        for (int grade = 0; grade < g.grades; ++grade) {
            const auto range = [&](std::string_view column) {
                int low = disc.number(g.table, rnd::loot_row({g.group, 0, grade}), column), high = low;
                for (int kind = 1; kind < int(g.first.size()); ++kind) {
                    const int value = disc.number(g.table, rnd::loot_row({g.group, kind, grade}), column);
                    low = std::min(low, value), high = std::max(high, value);
                }
                return std::pair(low, high);
            };
            const auto at = std::string(g.name) + ", grade " + str(grade);
            const auto same = [&](std::string_view column) {
                const auto [low, high] = range(column);
                check(low == high, at + ": every kind has the same " + std::string(column));
                return low;
            };
            for (int kind = 0; kind < int(g.first.size()); ++kind)
                check(!disc.db->text(g.table, rnd::loot_row({g.group, kind, grade}), "NAME").empty(), at + ": a real item");
            for (const char* column : {"KAITORI", "HANBAI"}) {
                const auto [low, high] = range(column);
                check(low > 0, at + ": something a shop buys");
                gain = std::max(gain, double(high) / low);
            }
            if (g.group == LootGroup::light_weapon || g.group == LootGroup::heavy_weapon) {
                check(same("SOUBI") == 65535, at + ": every form can hold it");
                const auto [low, high] = range("SKILLPOINT");
                training = std::max(training, high - low);
            } else if (std::string_view(g.table) != "abChip") {
                same("SOUBI"), same("LVPOINT");
            }
            if (std::string_view(g.table) == "armor2")
                for (const char* column : {"EXPRITSU", "BITRITSU", "LUCKRITSU"}) check(same(column) == 0, at + ": no kind raises " + column);
        }
        check(gain <= kGain[int(g.group)], std::string(g.name) + ": the price of a find changes too much, " + std::to_string(gain));
        check(training <= (g.group == LootGroup::heavy_weapon ? 120 : 0), std::string(g.name) + ": the training a weapon asks for, " + str(training));
        std::printf("  %-6s %d kinds of %2d grades, price at most %.2f times, training at most %d apart\n", g.name, int(g.first.size()), g.grades, gain, training);
    }
    // Whatever raises EXP, Bits or luck stays where it is.
    int raising = 0;
    for (int row = 0; row < 45; ++row)
        if (disc.number("armor2", row, "EXPRITSU") || disc.number("armor2", row, "BITRITSU") || disc.number("armor2", row, "LUCKRITSU")) {
            ++raising;
            check(!rnd::loot_kind("armor2", row), "Board " + str(row) + " raises what a player earns and stays");
        }
    check(raising == 7, "the EXP and BIT Boards and the Talis of Chaos: " + str(raising));
    for (int row = 266; row <= 275; ++row) {
        check(disc.number("weapon", row, "SOUBI") == 65535 && disc.number("weapon", row, "SKILLPOINT") == 0 && disc.number("weapon", row, "KAITORI") == 0,
              "start weapon " + str(row) + ": for every form, without training, worth nothing");
        check(disc.number("weapon", row, "SKILL") == rnd::start_weapon_style(row), "how start weapon " + str(row) + " is wielded");
    }
    for (int form = 0; form < 4; ++form)
        check(disc.number("shinka", form, "INI_WEAPON1") == 266 + form, "the partners' own first weapons");
}

std::vector<DropList> drop_lists(const Disc& disc) {
    std::vector<DropList> out;
    std::map<std::string, int> found; // place: groups
    int files = 0, generators = 0;
    for (const auto& resource : disc.resources.catalog().resources) {
        const std::string_view path = resource.logical_path;
        constexpr std::string_view middle = "/separate/generator";
        const auto at = path.find(middle);
        if (at == std::string_view::npos || path.size() != at + middle.size() + 5 || !path.ends_with(".igb")) continue;
        const std::string stage(path.substr(0, at));
        const int difficulty = int(std::string_view("nhv").find(path[at + middle.size()]));
        check(difficulty >= 0, "a file per difficulty: " + std::string(path));
        const auto document = dw4::read_igb_document(disc.resources.read(path));
        ++files;
        const auto* place = rnd::loot_place(stage);
        for (const auto& object : document.objects) {
            if (document.metadata.object_types[object.type_index].name != "beGeneraterData") continue;
            const auto players = ObjectView(&document, object.reference_index).list(14);
            generators += !players.empty();
            for (std::size_t p = 0; p < players.size(); ++p) {
                if (!players[p]) continue;
                for (const bool last : {false, true}) {
                    const auto lists = players[p].list(last ? 5 : 4);
                    for (std::size_t d = 0; d < lists.size(); ++d) {
                        if (!lists[d]) continue;
                        DropList list{place, int(p) + 1, difficulty, last ? 1 : std::max(0, players[p].i32(2) - 1), {}};
                        for (const auto& one : lists[d].list(3)) {
                            if (!one || one.i32(5) <= 0) continue;
                            for (int t = 0; t < 4; ++t) {
                                if (one.str(2) != kTables[t].name) continue;
                                if (!place) check(false, "equipment in a stage that is no place: " + stage);
                                if (const auto kind = rnd::loot_kind(kTables[t].name, one.i32(3))) found[place->name] |= 1 << int(kind->group);
                                list.drops.push_back({t, one.i32(3), one.i32(5)});
                            }
                        }
                        // (The engine takes the list of the running difficulty.)
                        if (int(d) == difficulty && !list.drops.empty()) out.push_back(std::move(list));
                    }
                }
            }
        }
    }
    for (const auto& place : rnd::loot_places())
        check(found[place.name] == place.groups, std::string("the groups found in ") + place.name + ": " + str(found[place.name]) + ", the table has " + str(place.groups));
    std::printf("  %d generator files, %d generators, %d drop lists with equipment\n", files, generators, int(out.size()));
    check(files > 200 && out.size() > 10000, "the disc's drop lists");
    return out;
}

// A seed may replace the line. It must not change a single rank, colour
// or random draw, including at the top end of the level table.
void rarity() {
    auto& random = fight::generator();
    const auto old = random;
    for (const int level : {1, 25, 100, 500, 999})
        for (int t = 0; t < 4; ++t) {
            std::vector<ItemDevice> plain;
            random.seed(5150);
            for (int n = 0; n < 4096; ++n) plain.push_back(roll_item_device(t + 3, n % kTables[t].rows, level));
            const auto after = random;
            random.seed(5150);
            for (std::size_t n = 0; n < plain.size(); ++n) {
                const auto& original = plain[n];
                const int record = rnd::place_record(std::uint32_t(n + 1), "dng101b1", kTables[t].name, original.record);
                const auto got = roll_item_device(t + 3, record, level);
                const auto a = device_color(original), b = device_color(got);
                check(original.rank == got.rank && original.value == got.value && a.x == b.x && a.y == b.y && a.z == b.z,
                      "a shuffled item keeps its rank, +value and colour");
            }
            check(random == after, "the equipment shuffle leaves the fight generator alone");
        }
    random = old;
}

void value(const Disc& disc, const std::vector<DropList>& lists) {
    const auto places = rnd::loot_places();
    std::vector<int> price[4];
    for (int t = 0; t < 4; ++t)
        for (int row = 0; row < kTables[t].rows; ++row) price[t].push_back(disc.number(kTables[t].name, row, "KAITORI"));
    // Price of all finds by players, difficulty, place, group and kind: a seed
    // only picks one kind for each place and group.
    struct Sums {
        double fixed{}, original{};
        std::array<double, 2> weapons{}; // actual drop weights of light and heavy weapons
        std::array<std::array<double, 8>, 8> group{};
    };
    std::vector<Sums> sums[4][3];
    for (auto& players : sums)
        for (auto& at : players) at.resize(places.size());
    for (const auto& list : lists) {
        auto& at = sums[list.players - 1][list.difficulty][std::size_t(list.place - places.data())];
        for (const auto& drop : list.drops) {
            const double weight = double(drop.weight) * list.times;
            at.original += weight * price[drop.table][std::size_t(drop.row)];
            const auto kind = rnd::loot_kind(kTables[drop.table].name, drop.row);
            if (kind && drop.table == 0) at.weapons[std::size_t(kind->group)] += weight;
            if (!kind) at.fixed += weight * price[drop.table][std::size_t(drop.row)];
            else
                for (int k = 0; k < int(rnd::loot_group(kind->group).first.size()); ++k)
                    at.group[std::size_t(kind->group)][std::size_t(k)] += weight * price[drop.table][std::size_t(rnd::loot_row({kind->group, k, kind->grade}))];
        }
    }
    // (Column 3: all difficulties together.)
    std::vector<double> whole[4][4], best, worst;
    std::array<double, 10> by_line[4][3]{};
    for (std::uint32_t seed = 1; seed <= kSeeds; ++seed) {
        std::vector<std::array<int, 8>> kinds(places.size());
        for (std::size_t i = 0; i < places.size(); ++i)
            for (int g = 0; g < rnd::kLootGroups; ++g) kinds[i][std::size_t(g)] = rnd::place_kind(seed, places[i], LootGroup(g));
        double high = 0, low = 10;
        for (int players = 0; players < 4; ++players) {
            double all = 0, all_original = 0;
            for (int d = 0; d < 3; ++d) {
                double now = 0, original = 0;
                for (std::size_t i = 0; i < places.size(); ++i) {
                    const auto& at = sums[players][d][i];
                    for (std::size_t g = 0; g < 2; ++g)
                        if (at.weapons[g] > 0) {
                            const auto line = std::size_t(kinds[i][g]) + (g == 0 ? 0u : 4u);
                            by_line[players][d].at(line) += at.weapons[g];
                        }
                    double here = at.fixed;
                    for (std::size_t g = 0; g < 8; ++g)
                        if (kinds[i][g] >= 0) here += at.group[g][std::size_t(kinds[i][g])];
                    now += here, original += at.original;
                    if (places[i].dealt && at.original > 0) high = std::max(high, here / at.original), low = std::min(low, here / at.original);
                }
                whole[players][d].push_back(now / original);
                all += now, all_original += original;
            }
            whole[players][3].push_back(all / all_original);
        }
        best.push_back(high), worst.push_back(low);
    }
    const auto line = [](std::vector<double>& v) {
        std::sort(v.begin(), v.end());
        char text[160];
        std::snprintf(text, sizeof text, "median %.3f, lowest %.3f, highest %.3f, 99 of 100 between %.3f and %.3f", v[v.size() / 2], v.front(), v.back(),
                      v[v.size() / 200], v[v.size() - 1 - v.size() / 200]);
        return std::string(text);
    };
    std::printf("  price of all finds of a game against the original, %u seeds\n", kSeeds);
    constexpr const char* kDifficulty[] = {"Normal", "Hard", "Very Hard", "all three"};
    // Weight every line by its real generators. An area with unusually
    // many drops must not favour a skill across the seeds either.
    constexpr const char* skills[] = {"Blunt", "Slash", "Stab", "Bash", "Shot", "Crush"};
    std::array<double, 6> weights{};
    double total_weight = 0;
    double largest = 0;
    for (int players = 0; players < 4; ++players)
        for (int d = 0; d < 3; ++d) {
            const auto& lines = by_line[players][d];
            std::array<double, 6> got{}, expected{};
            double light = 0, heavy = 0;
            for (std::size_t i = 0; i < lines.size(); ++i) (i < 4 ? light : heavy) += lines[i];
            for (std::size_t i = 0; i < lines.size(); ++i) {
                const auto skill = std::size_t(disc.number("weapon", int(i) * 25, "SKILL"));
                const double target = i < 4 ? light / 4 : heavy / 6;
                check(target > 0 && std::abs(lines[i] / target - 1) < 0.05, "weighted weapon line " + str(int(i)) + " is balanced");
                got.at(skill) += lines[i];
                expected.at(skill) += target;
            }
            for (std::size_t i = 0; i < got.size(); ++i) {
                check(expected[i] > 0 && std::abs(got[i] / expected[i] - 1) < 0.05, std::string(skills[i]) + " stays balanced");
                largest = std::max(largest, std::abs(got[i] / expected[i] - 1));
                weights[i] += got[i];
                total_weight += got[i];
            }
        }
    for (std::size_t i = 0; i < weights.size(); ++i)
        std::printf("  %s %.2f %% of shuffled weapons\n", skills[i], 100 * weights[i] / total_weight);
    std::printf("  six weapon skills by actual drop weight, largest relative difference from an even deal: %.2f %%\n", 100 * largest);
    for (int players = 0; players < 4; ++players)
        for (int d = 3; d >= 0; --d) {
            auto& v = whole[players][d];
            const auto rare = std::count_if(v.begin(), v.end(), [](double x) { return x < 0.95 || x > 1.05; });
            std::printf("    %d player%s, %-9s: %s, %d seeds outside 0.95 to 1.05\n", players + 1, players ? "s" : " ", kDifficulty[d], line(v).c_str(), int(rare));
        }
    std::printf("  the best place of a seed: %s\n", line(best).c_str());
    std::printf("  the worst place of a seed: %s\n", line(worst).c_str());
    check(best.back() < 1.25 && worst.front() > 0.75, "no place is worth much more or less than before");
    // On a single difficulty fewer finds count, so it varies a little more.
    for (const auto& players : whole)
        for (int d = 0; d < 4; ++d) {
            const auto& v = players[d];
            check(v[v.size() / 2] > 0.98 && v[v.size() / 2] < 1.02, "a seed is worth as much as the original");
            check(v.back() < (d == 3 ? 1.05 : 1.08), "no seed is worth rolling for");
            check(v.front() > (d == 3 ? 0.95 : 0.92), "no seed takes much away");
        }

    // How much changes: the distance between the original and the new share of
    // every record of a list (half the sum of the differences), one player.
    std::array<double, 5> all{}, changed{};
    constexpr std::uint32_t kSample = 100;
    for (std::uint32_t seed = 1; seed <= kSample; ++seed)
        for (const auto& list : lists) {
            if (list.players != 1) continue;
            std::map<int, int> records[4]; // the change of a record's weight
            std::array<int, 4> total{};
            for (const auto& drop : list.drops) {
                records[drop.table][drop.row] -= drop.weight;
                records[drop.table][rnd::place_record(seed, list.place->name, kTables[drop.table].name, drop.row)] += drop.weight;
                total[std::size_t(drop.table)] += drop.weight;
            }
            for (std::size_t t = 0; t < 4; ++t) {
                double moved = 0;
                for (const auto& [row, change] : records[t]) moved += std::abs(change) / 2.0;
                all[t] += double(total[t]) * list.times, changed[t] += moved * list.times;
            }
        }
    for (std::size_t t = 0; t < 4; ++t) all[4] += all[t], changed[4] += changed[t];
    std::printf("  equipment that changes, %u seeds: weapons %.0f %%, Cores %.0f %%, Boards %.0f %%, chips %.0f %%, all %.0f %%\n", kSample, 100 * changed[0] / all[0],
                100 * changed[1] / all[1], 100 * changed[2] / all[2], 100 * changed[3] / all[3], 100 * changed[4] / all[4]);
    check(changed[4] / all[4] > 0.6, "most of the equipment is something else than in the original");
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc >= 3 && std::string_view(argv[1]) == "--export") {
            std::ofstream out(argv[2], std::ios::binary);
            out << pinned();
            if (!out.flush()) throw std::runtime_error(std::string("cannot write ") + argv[2]);
            return 0;
        }
        tables();
        dealing();
        start_weapons();
        rarity();
        if (argc < 2) throw std::runtime_error("argument 1: tests/randomizer_rules2.txt");
        pinned_file(argv[1]);
        if (argc >= 3 && *argv[2]) {
            const Disc disc(argv[2]);
            equal_strength(disc);
            value(disc, drop_lists(disc));
        } else {
            std::cout << "randomizer loot: prices, places and value need the game data, skipped\n";
        }
    } catch (const std::exception& error) {
        std::cerr << "randomizer loot test failed after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
    std::cout << "randomizer loot tests passed (" << checks << " checks)\n";
    return 0;
}
