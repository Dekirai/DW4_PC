// Every arrangement of the randomizer's dungeon entrances can be finished: the
// story of the campaign driver (src/game/campaign_story.hpp: its steps in
// order, the ways between the stages and the regions of the maze floors, each
// with its condition) played as a calculation, without the game data.
//
// A player stands in the lobby (a Gate Disk leads back there from every field
// and dungeon). From there every stage counts as reached whose way is open;
// every step whose place is reached and whose own condition holds (kSteps) is
// done and opens further ways, until the game is cleared or nothing is left
// to do. Checked:
//  - the original and all 47 arrangements (kZoneRuleAny), found by the seeds
//    the game itself draws them from: cleared, and in the end every stage of
//    the original is reached;
//  - the steps in the story's order, backwards and in 20 drawn orders;
//  - after every single step the save is loaded again, which forgets the
//    gates, levers and maze doors (stagIS10 gameStart.lua): still cleared;
//  - three worlds with a dead end are seen as such.
//
// Not covered: whether a player can walk and fight each way (the campaign bot's
// job), forms, levels, elements and weapons (the shops and the Digi-Lab always
// give them: such steps are left out), quests.
#include "campaign_story.hpp"

#include "dw4/engine/randomizer.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
namespace rnd = dw4::engine::randomizer;
namespace story = dw4::game::campaign_story;
long long checks{}, games{}, looks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

// ---------------------------------------------------------------------------
// The state of a game and conditions over it (campaign.cpp, "Conditions")
// ---------------------------------------------------------------------------
struct Game {
    std::set<int> flags;
    std::set<int> keys;
    int phase = 1;
    bool cleared() const { return flags.contains(86); }
};

struct Atom {
    char kind;
    int number;
    bool negated;
};
using Condition = std::vector<std::vector<Atom>>; // one of the rows, all atoms of it

std::vector<std::string_view> split(std::string_view text, char mark) {
    std::vector<std::string_view> out;
    for (std::size_t at = 0; !text.empty() && at <= text.size();) {
        const auto end = std::min(text.find(mark, at), text.size());
        out.push_back(text.substr(at, end - at));
        at = end + 1;
    }
    return out;
}

Condition condition(std::string_view text) {
    Condition out;
    for (const auto alternative : split(text, '|')) {
        auto& row = out.emplace_back();
        for (auto atom : split(alternative, '&')) {
            const bool negated = atom.starts_with('!');
            if (negated) atom.remove_prefix(1);
            check(!atom.empty() && std::string_view("FKPEDGSCLAHR").find(atom.front()) != std::string_view::npos, "a condition this solver knows: " + std::string(text));
            row.push_back({atom.front(), std::atoi(std::string(atom.substr(1)).c_str()), negated});
        }
    }
    return out;
}

bool holds(const Game& game, const Condition& condition, int entry = -1) {
    if (condition.empty()) return true;
    return std::any_of(condition.begin(), condition.end(), [&](const std::vector<Atom>& row) {
        return std::all_of(row.begin(), row.end(), [&](const Atom& a) {
            bool value = false; // (D, a model of the running stage used up, and G, the test cheat: never)
            if (a.kind == 'F') value = game.flags.contains(a.number);
            else if (a.kind == 'K') value = game.keys.contains(a.number);
            else if (a.kind == 'P') value = game.phase >= a.number;
            else if (a.kind == 'E') value = entry == a.number;
            else if (std::string_view("SCLAHR").find(a.kind) != std::string_view::npos) value = true; // forms, level, chips, weapons
            return value != a.negated;
        });
    });
}

// ---------------------------------------------------------------------------
// The steps
// ---------------------------------------------------------------------------
// What a step's own script asks for where the way there does not, and what it
// leaves behind where the driver's list does not say it alone. Every step of
// the lobby stands here: its place is always reached.
struct StepRule {
    const char* name; // the beginning of Objective::name
    const char* needs;
    const char* gives = nullptr; // otherwise the first alternative of Objective::done
};
constexpr StepRule kSteps[] = {
    {"Ophanimon's first briefing", ""},                                   // stagML02 matf00.lua, phase 1
    {"security switch at the gob gate", "K0&K1"},                         // stag0101 start.lua: power (flag 900)
    {"Leomon in the gate field", "F383"},                                 // behind the cover gate
    {"key item 2 from Ophanimon", "P2&F20"},                              // stagML02 first.lua
    {"report to Ophanimon (phase 3)", "P2&F67"},                          // stagML02 matf00.lua
    {"lobby console 0", "P3"},                                            // stagML12 hit_g_evenconsz05.lua
    {"junk console", "F329"},                                             // stagML13 hit_g_junkconsz05.lua
    {"lobby console 2", "F321"},                                          // stagML12 hit_g_evenconsz05.lua
    {"lobby console 3", "F331"},                                          //
    {"lobby console 1", "P3&F332"},                                       //
    {"Seraphimon restores the lobby", "P3&F324"},                         // stagML02 first.lua
    {"talk to Ophanimon (flag 334)", "P4&F68"},                           // stagML02 n_ofanim_00.lua
    {"talk to Seraphimon (flag 82)", "P4&F68&F334"},                      // stagML02 n_seraph_00.lua
    {"talk to Leomon (flag 335)", "P4&F82"},                              // stagML12 n_leomon_00.lua
    {"Seraphimon's briefing (phase 5)", "P4&F335"},                       // stagML02 matf02.lua
    {"console (stag0302)", "F56"},                                        // stag0302 hit_g_consolez03.lua
    {"Gekomon (stag0302, flag 333)", "K6&K7&K8"},                         // stag0302 n_gekoa_00.lua
    {"report to Ophanimon (phase 6)", "P5&F69"},                          // stagML02 matf00.lua
    {"Daemon (stagBS06)", "", "F70"},                                     // stagBS06 hit_f_devl3.lua
    {"staff roll and the cleared game", "F70", "F86"},                    // stagIS20 first.lua, stagML11 start.lua
};

// ---------------------------------------------------------------------------
// The world: the driver's lists with an arrangement of the entrances
// ---------------------------------------------------------------------------
struct World {
    struct Way {
        int mat_region; // the maze region the exit lies in, -1 on other stages
        int target, entry;
        bool transporter;
        Condition when;
    };
    struct Step {
        std::string name;
        int stage, entry, region;
        Condition done, needs;
        std::vector<Atom> gives;
    };
    struct Link {
        int a, b;
        bool oneway;
        Condition when;
    };
    std::map<std::string, int, std::less<>> stages; // name: number
    std::vector<std::vector<Way>> ways;             // by stage
    std::vector<std::vector<Link>> links;           // by stage, the maze floors only
    std::map<std::pair<int, int>, int> point_region; // stage, player point: region
    std::vector<Step> steps;
    std::set<int> mazes;
};

struct Way { // an exit with its target after the shuffle
    std::string stage, mat, target, when;
    int entry;
};
std::vector<Way> original_ways() {
    std::vector<Way> out;
    for (const auto& e : story::exits()) out.push_back({e.stage, e.mat, e.target, e.when, e.entry});
    return out;
}
// The arrangement `perm` (zone_permutation): entrance i leads to the dungeon
// of entrance perm[i], whose way back leads to the field of entrance i.
std::vector<Way> arranged_ways(const std::vector<int>& perm) {
    const auto entrances = rnd::zone_entrances();
    auto out = original_ways();
    int moved = 0;
    for (auto& way : out)
        for (std::size_t i = 0; i < entrances.size(); ++i) {
            if (way.stage == entrances[i].field && way.target == entrances[i].dungeon) way.target = entrances[std::size_t(perm[i])].dungeon;
            else if (way.stage == entrances[i].dungeon && way.target == entrances[i].field)
                way.target = entrances[std::size_t(std::find(perm.begin(), perm.end(), int(i)) - perm.begin())].field;
            else continue;
            ++moved;
            break;
        }
    check(moved == int(entrances.size()) * 2, "every entrance and every way back is one of the driver's ways: " + std::to_string(moved));
    return out;
}

World build(const std::vector<Way>& ways, std::uint32_t key_seed = 0) {
    World world;
    const auto stage = [&](std::string_view name) {
        const auto [at, fresh] = world.stages.emplace(std::string(name), int(world.stages.size()));
        if (fresh) world.ways.emplace_back(), world.links.emplace_back();
        return at->second;
    };
    std::map<std::pair<int, std::string>, int> regions;
    std::map<std::pair<int, std::string>, int> mat_regions;
    for (const auto& r : story::maze_regions()) {
        const int s = stage(r.stage), number = int(regions.size());
        check(regions.emplace(std::pair(s, std::string(r.name)), number).second, std::string("a region stands once: ") + r.stage + " " + r.name);
        world.mazes.insert(s);
        for (const auto point : split(r.points, '|')) check(world.point_region.emplace(std::pair(s, std::atoi(std::string(point).c_str())), number).second, "a point in one region");
        for (const auto mat : split(r.mats, '|')) check(mat_regions.emplace(std::pair(s, std::string(mat)), number).second, "a mat in one region");
    }
    const auto region = [&](int s, std::string_view name) {
        const auto found = regions.find({s, std::string(name)});
        check(found != regions.end(), "a region of the maze: " + std::string(name));
        return found->second;
    };
    for (const auto& l : story::maze_links()) {
        const int s = stage(l.stage);
        world.links[std::size_t(s)].push_back({region(s, l.a), region(s, l.b), l.oneway, condition(l.when)});
    }
    for (const auto& way : ways) {
        const int from = stage(way.stage), to = stage(way.target);
        const bool transporter = way.when == "transporter";
        int in = -1;
        if (world.mazes.contains(from)) {
            const auto found = mat_regions.find({from, way.mat});
            check(found != mat_regions.end(), "the exits of a maze floor lie in its regions: " + way.stage + " " + way.mat);
            in = found->second;
        }
        world.ways[std::size_t(from)].push_back({in, to, way.entry, transporter, transporter ? Condition{} : condition(way.when)});
    }
    std::set<std::string_view> used;
    for (const auto& o : story::objectives()) {
        const auto done = condition(o.done);
        check(!done.empty() && !done.front().empty(), std::string("a step ends with something: ") + o.name);
        const char first = done.front().front().kind;
        if (std::string_view("GASC").find(first) != std::string_view::npos) continue; // a weapon, a chip or a form: the lobby always gives them
        World::Step step{o.name, stage(o.stage), o.entry, o.region ? region(stage(o.stage), o.region) : -1, done, {}, done.front()};
        bool known = false;
        for (const auto& rule : kSteps) {
            if (!step.name.starts_with(rule.name)) continue;
            check(!known && used.insert(rule.name).second, "one rule per step: " + step.name);
            known = true;
            step.needs = condition(rule.needs);
            if (rule.gives) {
                step.gives = condition(rule.gives).front();
                step.done = condition(rule.gives);
            }
        }
        const std::string_view place = o.stage;
        if (key_seed && place.starts_with("dng") && first == 'K') {
            step.gives.front().number = rnd::dungeon_key(key_seed, step.gives.front().number);
            step.done.front().front().number = step.gives.front().number;
        }
        check(known || !(place.starts_with("stagml") || place.starts_with("stagis")), "a step of the lobby has a rule here: " + step.name);
        for (const auto& atom : step.gives)
            check(!atom.negated && std::string_view("FKP").find(atom.kind) != std::string_view::npos, "a step leaves a flag, a key item or a phase: " + step.name);
        world.steps.push_back(std::move(step));
    }
    check(used.size() == std::size(kSteps), "every rule is about a step of the driver: " + std::to_string(used.size()));
    return world;
}

// ---------------------------------------------------------------------------
// Playing
// ---------------------------------------------------------------------------
// The lobby gate's areas by phase (campaign.cpp transporter_areas).
bool gate_leads(const Game& game, std::string_view stage) {
    switch (game.phase) {
    case 2: return stage == "stag0001" || stage == "stag0101";
    case 4: return stage == "stag0101" || stage == "stag0201";
    case 5: return stage == "stag0101" || stage == "stag0201" || stage == "stag0301";
    case 6: return stage == "stag0101" || stage == "stag0201" || stage == "stag0301" || stage == "stag0401";
    default: return false;
    }
}

using Places = std::set<std::pair<int, int>>; // stage, player point (-1: any)

struct Player {
    const World& world;
    int lobby;
    std::vector<std::string> names;
    explicit Player(const World& w) : world(w), lobby(w.stages.find("stagml11")->second), names(w.stages.size()) {
        for (const auto& [name, number] : w.stages) names[std::size_t(number)] = name;
    }

    std::set<int> regions(const Game& game, int stage, int point) const {
        std::set<int> out;
        const auto found = world.point_region.find({stage, point});
        if (found == world.point_region.end()) return out;
        out.insert(found->second);
        for (bool grew = true; grew;) {
            grew = false;
            for (const auto& link : world.links[std::size_t(stage)]) {
                const bool a = out.contains(link.a), b = out.contains(link.b);
                if (a == b || (b && link.oneway) || !holds(game, link.when)) continue;
                out.insert(a ? link.b : link.a);
                grew = true;
            }
        }
        return out;
    }

    // Everywhere the player gets from the lobby without another step.
    Places reached(const Game& game) const {
        ++looks;
        Places seen{{lobby, -1}};
        std::vector<std::pair<int, int>> open{{lobby, -1}};
        while (!open.empty()) {
            const auto [stage, point] = open.back();
            open.pop_back();
            const bool maze = world.mazes.contains(stage);
            const auto inside = maze ? regions(game, stage, point) : std::set<int>{};
            for (const auto& way : world.ways[std::size_t(stage)]) {
                if (way.transporter ? !gate_leads(game, names[std::size_t(way.target)]) : !holds(game, way.when, point)) continue;
                if (maze && !inside.contains(way.mat_region)) continue;
                if (seen.emplace(way.target, way.entry).second) open.emplace_back(way.target, way.entry);
            }
        }
        return seen;
    }

    bool can(const Game& game, const Places& places, const World::Step& step) const {
        if (holds(game, step.done) || !holds(game, step.needs)) return false;
        for (auto at = places.lower_bound({step.stage, -1}); at != places.end() && at->first == step.stage; ++at) {
            if (step.entry >= 0 && at->second != step.entry) continue;
            if (step.region < 0 || regions(game, step.stage, at->second).contains(step.region)) return true;
        }
        return false;
    }

    static void give(Game& game, const World::Step& step) {
        for (const auto& a : step.gives) {
            if (a.kind == 'F') game.flags.insert(a.number);
            else if (a.kind == 'K') game.keys.insert(a.number);
            else game.phase = std::max(game.phase, a.number);
        }
    }

    // Plays on until the game is cleared (true) or no step is left (false).
    // `order`: the steps by preference. `each`: called after every step.
    template <class Each>
    bool play(Game& game, const std::vector<int>& order, Each&& each, std::string* last = nullptr) const {
        ++games;
        while (!game.cleared()) {
            const auto places = reached(game);
            const auto next = std::find_if(order.begin(), order.end(), [&](int i) { return can(game, places, world.steps[std::size_t(i)]); });
            if (next == order.end()) return false;
            const auto& step = world.steps[std::size_t(*next)];
            give(game, step);
            if (last) *last = step.name;
            each(game);
        }
        return true;
    }
    bool play(Game& game, const std::vector<int>& order, std::string* last = nullptr) const {
        return play(game, order, [](const Game&) {}, last);
    }
};

// What loading a save forgets of the flags the lists use (stagIS10
// gameStart.lua clears 36-66 and 100-319; 49 comes back from the save, like
// 82, 334 and 383).
Game loaded(const Game& game) {
    Game out = game;
    std::erase_if(out.flags, [](int f) { return (f >= 36 && f <= 66 && f != 49) || (f >= 100 && f <= 319); });
    return out;
}

std::vector<int> story_order(const World& world) {
    std::vector<int> out(world.steps.size());
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = int(i);
    return out;
}

std::set<std::string> stages_of(const Player& player, const Game& game) {
    std::set<std::string> out;
    for (const auto& [stage, point] : player.reached(game)) out.insert(player.names[std::size_t(stage)]);
    return out;
}

// One world in every way of this test; the stages reached in the end.
std::set<std::string> finishable(const World& world, const std::string& name) {
    const Player player(world);
    const auto order = story_order(world);
    Game game;
    std::string last;
    std::set<std::string> met;
    const auto look = [&](const Game& now) { met.merge(stages_of(player, now)); };
    // (Gathered on the way: the lobby gate leads to the practice field in the
    // second phase only.)
    check(player.play(game, order, look, &last), name + " cannot be finished, stuck after: " + last);

    // The order does not matter, and a loaded save closes no way for good.
    auto drawn = order;
    std::uint64_t state = 20261224;
    for (int n = 0; n < 21; ++n) {
        if (n == 0) std::reverse(drawn.begin(), drawn.end());
        else
            for (std::size_t i = drawn.size() - 1; i > 0; --i) std::swap(drawn[i], drawn[std::size_t(rnd::splitmix64(state) % (i + 1))]);
        Game other;
        check(player.play(other, drawn, &last), name + " in another order cannot be finished, stuck after: " + last);
        check(other.keys == game.keys, name + ": the same key items in another order");
    }
    Game saved;
    check(player.play(saved, order, [&](const Game& now) {
              Game again = loaded(now);
              std::string stuck = "the load";
              check(player.play(again, order, &stuck), name + ", saved and loaded, cannot be finished, stuck after: " + stuck);
          }),
          name + " the second time");
    return met;
}

std::string text(const std::vector<int>& perm) {
    std::string out;
    for (const int p : perm) out += (out.empty() ? "" : " ") + std::string(rnd::zone_entrances()[std::size_t(p)].dungeon).substr(0, 6);
    return out;
}

void run() {
    const auto entrances = rnd::zone_entrances();
    std::vector<int> own(entrances.size());
    for (std::size_t i = 0; i < own.size(); ++i) own[i] = int(i);

    const auto world = build(original_ways());
    std::cout << story::exits().size() << " ways, " << story::objectives().size() << " steps (" << world.steps.size() << " of them count), " << story::maze_regions().size()
              << " maze regions, " << world.stages.size() << " stages\n";
    check(story::exits().size() > 100 && world.steps.size() > 40, "the driver's lists");
    const auto stages = finishable(world, "the original game");
    check(stages.size() == world.stages.size(), "every stage of the lists is reached in the original: " + std::to_string(stages.size()));

    // Every arrangement the seeds draw, by both rules, as the game moves them.
    std::map<std::vector<int>, std::uint32_t> arrangements;
    for (const int rule : {rnd::kZoneRuleAny, rnd::kZoneRuleDerangement})
        for (std::uint32_t seed = 1; seed <= 4000; ++seed) arrangements.emplace(rnd::zone_permutation(rnd::sub_seed(seed, "zones"), rule), seed);
    check(arrangements.size() == 47 && !arrangements.contains(own), "47 arrangements besides the original: " + std::to_string(arrangements.size()));
    for (const auto& [perm, seed] : arrangements) {
        const auto ways = arranged_ways(perm);
        // The game moves the same ways to the same targets (zone_remap, as
        // campaign.cpp's story_exits asks it).
        const auto zones = rnd::sub_seed(seed, "zones");
        check(rnd::zone_permutation(zones, rnd::kZoneRuleAny) == perm, "the rule of new games draws them all");
        const auto before = original_ways();
        for (std::size_t i = 0; i < ways.size(); ++i) {
            auto moved = rnd::zone_remap(zones, rnd::kZoneRuleAny, before[i].stage, before[i].target, 0);
            for (const auto& e : entrances)
                if (!moved && before[i].stage == e.dungeon) moved = rnd::zone_remap(zones, rnd::kZoneRuleAny, before[i].stage, before[i].target, e.back_point);
            check(ways[i].target == (moved ? moved->stage : before[i].target),
                  "seed " + std::to_string(seed) + ": " + ways[i].stage + " " + ways[i].mat + " leads to " + ways[i].target);
        }
        const auto name = "the arrangement " + text(perm);
        check(finishable(build(ways), name) == stages, name + ": every stage of the original is reached");
    }

    // Include both directions of all three field links, independently of
    // the dungeon option. The map of arrivals must be a perfect pairing.
    struct Door {
        std::string stage;
        int point;
        int text;
    };
    std::vector<Door> doors;
    for (const auto& e : entrances) {
        doors.push_back({e.field, e.back_point, e.text});
        doors.push_back({e.dungeon, 0, 10});
    }
    doors.insert(doors.end(), {{"stag0101", 4, 34}, {"stag0102", 0, 17}, {"stag0201", 3, 17},
                               {"stag0202", 0, 13}, {"stag0301", 1, 16}, {"stag0302", 0, 19}});
    std::set<std::vector<std::size_t>> layouts;
    std::set<std::vector<int>> key_sets;
    for (std::uint32_t seed = 1; seed <= 256; ++seed) {
        std::vector<int> keys;
        for (int i = 0; i < 12; ++i) keys.push_back(rnd::dungeon_key(seed, i));
        key_sets.insert(keys);
        std::sort(keys.begin(), keys.begin() + 2);
        std::sort(keys.begin() + 4, keys.begin() + 6);
        std::sort(keys.begin() + 6, keys.begin() + 9);
        std::sort(keys.begin() + 9, keys.begin() + 11);
        for (int i = 0; i < 12; ++i) check(keys[std::size_t(i)] == i, "each gate keeps its own complete set of keys");
        const auto zones = rnd::sub_seed(seed, "zones");
        for (const int rule : {rnd::kZoneRuleFields, rnd::kZoneRuleBoth}) {
            auto ways = original_ways();
            std::vector<std::size_t> layout;
            for (std::size_t i = 0; i < doors.size(); ++i) {
                const auto& d = doors[i];
                const auto& old = doors[i ^ 1];
                const auto moved = rnd::zone_remap(zones, rule, d.stage, old.stage, old.point);
                check(bool(moved), "all movable exits have destinations");
                const auto arrival = std::find_if(doors.begin(), doors.end(), [&](const Door& a) {
                    return moved->stage == a.stage && moved->point == a.point;
                });
                check(arrival != doors.end() && moved->stage != d.stage, "the new arrival is a real door in a different stage");
                const auto dest = std::size_t(arrival - doors.begin());
                layout.push_back(dest);
                const auto prompt = rnd::zone_dialog_source(zones, rule, d.stage, d.text);
                check(prompt && prompt->stage == doors[dest ^ 1].stage && prompt->point == doors[dest ^ 1].text, "exit text follows the destination");
            }
            for (std::size_t i = 0; i < doors.size(); ++i) check(layout[layout[i]] == i, "the way back reaches this exact exit");
            for (auto& way : ways) {
                for (std::size_t i = 0; i < doors.size(); ++i)
                    if (way.stage == doors[i].stage && way.target == doors[i ^ 1].stage) {
                        way.target = doors[layout[i]].stage;
                        way.entry = doors[layout[i]].point;
                        break;
                    }
            }
            layouts.insert(layout);
            const auto story = build(ways, seed);
            const Player player(story);
            Game game;
            std::string last;
            check(player.play(game, story_order(story), &last), "field and key shuffle stuck at seed " + std::to_string(seed) + " after " + last);
            if (seed <= 4) check(finishable(story, "custom seed " + std::to_string(seed)) == stages, "all stages after reloads");
        }
    }
    check(layouts.size() > 200 && key_sets.size() == 24, "varied field layouts and every key rotation");

    // The solver sees a dead end.
    const auto stuck = [](const std::vector<Way>& ways, const std::string& what, std::string_view after) {
        const auto closed = build(ways);
        const Player player(closed);
        Game game;
        std::string last;
        check(!player.play(game, story_order(closed), &last), what + " cannot be finished");
        check(last.starts_with(after), what + ": stuck after " + last);
    };
    auto ways = original_ways();
    for (auto& way : ways)
        if (way.stage == "stag0301" && way.target == "stag0302") way.when = "F57"; // the gate its own console opens
    stuck(ways, "stag0302 behind its own console", "lever (stag0301)");
    // Two dungeons of different areas changed over: a key item of area 1 lies
    // behind the lobby gate that needs it.
    auto across = own;
    std::swap(across[0], across[2]);
    stuck(arranged_ways(across), "dng101 in area 2", "key item 4");
    // The maze without its only way to button 0 of the third floor.
    ways = original_ways();
    std::erase_if(ways, [](const Way& way) { return way.stage == "dng310f2" && way.mat == "matz03"; });
    stuck(ways, "the maze without the way to its button 0", "dng310f");

    std::cout << "original and " << arrangements.size() << " arrangements finished, " << games << " games played, " << looks << " looks at the map\n";
}
} // namespace

int main() {
    try {
        run();
    } catch (const std::exception& error) {
        std::cerr << "randomizer solver test failed after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
    std::cout << "randomizer solver tests passed (" << checks << " checks)\n";
    return 0;
}
