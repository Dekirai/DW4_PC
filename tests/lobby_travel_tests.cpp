// The lobby fast travel (0.3.2, dw4/engine/lobby_travel.hpp). Without game
// data: the numbers that stand in state files and on the wire. With it
// (argument 1 or DW4_TEST_DATA), headless and without cards:
//  - rules: which places are offered in which story state, against the
//    disc scripts' conditions;
//  - places: every offered place of the three parts in every phase, with
//    the side quests closed and open: floor, walls and floor triggers at all
//    four spots, a keeper ahead of the first one, and a walking route from
//    the part's entrance in the same state;
//  - arrive: each place entered as an arrival point: the player stands
//    there with control, and A talks to whoever stands ahead;
//  - keeper: A at the Save Keeper after arrival, online and locally;
//  - buttons: what opens the window and what does not, and that a
//    step with the permission is any other step while D-pad Down moves a
//    cursor;
//  - window: the window by pad, inside the part and into the two
//    others, in all three directions; not remapped by the zone shuffle; a
//    first spot that is taken; START in the step in which the window goes;
//    the page Players to a figure, and to one that went meanwhile;
//  - signs: after a jump from keeper to keeper the sign (arrow, panel, text)
//    is the one an arrival there shows;
//  - ways: every way inside a part, with nobody pressing anything on it;
//  - quick: the window opened at each step around the end of a trip;
//  - states: the steps of a travel replayed bit by bit, with the
//    permission as it was recorded; the state file's version;
//  - couch: two to four players.
// Argument 2 names one section.
#include "comfort_rig.hpp"
#include "overhead_labels.hpp"
#include "test_path.hpp"
#include "travel_host.hpp"

#include <cstdio>
#include <functional>
#include <map>
#include <set>

using namespace comfort;
using namespace dw4::engine;
using travel::Part;

namespace {

// ---------------------------------------------------------------------------
// Without game data
// ---------------------------------------------------------------------------
void numbers() {
    check(travel::kFirstPoint + travel::kMaxPlaces - 1 <= 255, "an arrival point fits the u8 it has on the wire");
    check(!travel::is_point(0) && !travel::is_point(99) && travel::is_point(100) && travel::is_point(199) && !travel::is_point(200),
          "the travel's own points");
    check(travel::kFigure >= travel::kFirstPoint + travel::kMaxPlaces, "a row of the Players page is no arrival point");
    std::set<int> ids;
    std::set<std::string> names[travel::kParts];
    for (const auto& place : travel::places()) {
        check(place.id >= 0 && place.id < travel::kMaxPlaces && ids.insert(place.id).second, std::string(place.name) + ": an id of its own, 0..99");
        check(travel::place_of(travel::kFirstPoint + place.id) == &place, std::string(place.name) + ": found by its point");
        if (!check(place.part < Part::count && place.open, std::string(place.name) + ": a part and a story rule")) continue;
        check(names[std::size_t(place.part)].insert(place.name).second, std::string(place.name) + ": once in its part");
        for (const auto& spot : place.spots)
            check(std::isfinite(spot.position.x) && std::isfinite(spot.position.y) && std::isfinite(spot.position.z) && std::fabs(spot.yaw) <= 180,
                  std::string(place.name) + ": four spots");
        for (std::size_t i = 0; i < place.spots.size(); ++i)
            for (std::size_t j = i + 1; j < place.spots.size(); ++j) {
                const float gap = flat(place.spots[i].position, place.spots[j].position);
                check(gap >= 4 && gap <= 20, std::string(place.name) + ": spots " + std::to_string(i + 1) + " and " + std::to_string(j + 1) +
                                                 " stand apart and in one picture (" + std::to_string(gap) + ")");
            }
        for (int player = 0; player < 4; ++player) {
            const auto matrix = travel::point_matrix(travel::part_stage(place.part), travel::kFirstPoint + place.id, player);
            if (!check(matrix.has_value(), std::string(place.name) + ": a placement for every player")) continue;
            const auto& spot = place.spots[std::size_t(player)];
            const float yaw = std::atan2((*matrix)(2, 0), (*matrix)(2, 2)) * 180 / 3.14159265f;
            check(std::fabs((*matrix)(3, 0) - spot.position.x) < 0.01f && std::fabs((*matrix)(3, 1) - spot.position.y) < 0.01f &&
                      std::fabs((*matrix)(3, 2) - spot.position.z) < 0.01f && std::fabs(std::remainder(yaw - spot.yaw, 360.0f)) < 0.1f,
                  std::string(place.name) + ": player " + std::to_string(player + 1) + " stands on his spot and faces its way");
        }
    }
    check(!travel::place_of(0) && !travel::place_of(200), "no place outside the numbers");
    check(travel::offered() == !travel::places().empty(), "offered with a table");
}

void parts() {
    check(travel::part_of("stagml11") == Part::terminal && travel::part_of("stagML12") == Part::central && travel::part_of("STAGML13") == Part::shops,
          "the three parts in any case");
    for (const char* stage : {"stagml02", "stagml14", "stagis11", "stag0101", "stagml1", "stagml111", ""})
        check(!travel::part_of(stage), std::string("no part: ") + stage);
    // The scripts get the entry whose player stands there with control.
    check(travel::script_point("stagml11", 105) == 1 && travel::script_point("stagml12", 105) == 0 && travel::script_point("stagml13", 199) == 0,
          "the natural entry for the scripts");
    check(travel::script_point("stagml12", 4) == 4 && travel::script_point("stag0101", 105) == 105, "every other number and stage unchanged");
    check(!travel::point_matrix("stag0101", 105, 0) && !travel::point_matrix("stagml12", 4, 0), "the disc's own points stay the disc's");
}

// ---------------------------------------------------------------------------
// The story states
// ---------------------------------------------------------------------------
constexpr int kPhases[] = {1, 2, 3, 4, 5, 6, 86};
struct Story {
    std::string name;
    int phase = 4;
    std::vector<int> on; // flags beside the phase
    bool gate = false;   // the Gate Disk has set a stage
    bool has(int flag) const { return flag == phase || std::find(on.begin(), on.end(), flag) != on.end(); }
};
// The quest givers, the junk shop's barrier; 409 and 424 close two gates.
const std::vector<int> kSide{89, 90, 91, 92, 93, 94, 95, 96, 321};

void tell(Rig& rig, const Story& story) {
    auto& flags = rig.engine->flags();
    flags.clear();
    flags[story.phase] = 1;
    for (const int flag : story.on) flags[flag] = 1;
    flags[501] = flags[502] = 1; // the first visits of the Terminal Area and the Commander Room are over (their scenes)
    if (story.gate) rig.sys().gate_stage_name = "stag0101";
    else rig.sys().gate_stage_name = "GateOff";
}

// When a place is offered, by the disc scripts' own conditions (the stages'
// start scripts and mate01.lua): the first words of the place's name.
struct Rule {
    Part part;
    const char* name;
    bool (*open)(const Story&);
};
bool always(const Story&) { return true; }
template <int F> bool quest(const Story& s) { return s.has(F) && s.phase != 3; }
const Rule kRules[] = {
    {Part::terminal, "Outside World Gate", always},
    {Part::terminal, "Commander Room", [](const Story& s) { return !s.has(424); }},
    {Part::terminal, "Heal Circle", always},
    {Part::terminal, "Emergency Gate", [](const Story& s) { return s.phase != 3 && s.gate && !s.has(409); }},
    {Part::terminal, "Call Keeper", always},
    {Part::terminal, "Quest: Barbarian Cave", quest<89>},
    {Part::terminal, "Quest: Undead Yard", quest<90>},
    {Part::terminal, "Quest: Forbidden Shrine", quest<91>},
    {Part::terminal, "Quest: Captive Dungeon", quest<92>},
    {Part::central, "Save Keeper", always},
    {Part::central, "Bank Keeper", always},
    {Part::central, "Digi-Lab", always},
    {Part::central, "X-Data Keeper", always},
    {Part::central, "Card Keeper", always},
    {Part::central, "Appraisal Keeper", always},
    {Part::central, "Quest: Trader Hall", quest<93>},
    {Part::central, "Quest: Dungeon of Doom", quest<94>},
    {Part::central, "Quest: Item Road", quest<95>},
    {Part::central, "Quest: Cursed Dungeon", quest<96>},
    {Part::shops, "Weapon Shop", always},
    {Part::shops, "Armor Shop", always},
    {Part::shops, "Chip Shop", always},
    {Part::shops, "Disk Shop", always},
    {Part::shops, "Bank Keeper", always},
    {Part::shops, "Junk Shop", [](const Story& s) { return s.has(321); }},
    // (Prince Mamemon of both parts: a chain of flags, checked against the
    // model the stage's script made, see places().)
};
const Rule* rule_of(const travel::Place& place) {
    for (const auto& rule : kRules)
        if (rule.part == place.part && std::string_view(place.name).starts_with(rule.name)) return &rule;
    return nullptr;
}
bool gate_or_circle(const travel::Place& place) {
    const std::string_view name(place.name);
    return place.part == Part::terminal && (name.find("Gate") != name.npos || name.find("Circle") != name.npos);
}
bool prince(const travel::Place& place) { return std::string_view(place.name).starts_with("Prince Mamemon"); }

bool listed(Rig& rig, const travel::Place& place) {
    const auto open = travel::open_places(*rig.engine, place.part);
    return std::find(open.begin(), open.end(), &place) != open.end();
}

// Asked from the Commander Room, where no part is in play: flags alone.
void rules(const std::filesystem::path& data) {
    Rig rig(data, "travel_rules");
    tell(rig, {"", 4, {}, false});
    check(rig.enter("stagml02", 0), "rules: the Commander Room");
    std::set<const Rule*> used;
    for (const auto& place : travel::places()) {
        const auto* rule = rule_of(place);
        if (prince(place)) continue;
        if (!check(rule != nullptr, std::string(travel::part_title(place.part)) + ", " + place.name + ": the test knows its story rule")) continue;
        used.insert(rule);
        for (const int phase : kPhases) {
            std::vector<Story> states{{"nothing else", phase, {}, false}, {"everything", phase, kSide, true}, {"the gates closed", phase, {409, 424}, true}};
            for (const int flag : kSide) states.push_back({"flag " + std::to_string(flag), phase, {flag}, false});
            for (const auto& story : states) {
                tell(rig, story);
                check(listed(rig, place) == rule->open(story), std::string(place.name) + " in phase " + std::to_string(phase) + ", " + story.name + ": " +
                                                                   (rule->open(story) ? "offered" : "left out"));
            }
        }
    }
    for (const auto& rule : kRules) check(used.contains(&rule), std::string(travel::part_title(rule.part)) + ", " + rule.name + ": in the table");
    // Neither the list nor an answer leads anywhere but to the three parts.
    for (const auto& place : travel::places()) check(travel::part_of(travel::part_stage(place.part)) == place.part, std::string(place.name) + ": a target");
}

// ---------------------------------------------------------------------------
// The spots
// ---------------------------------------------------------------------------
// A floor trigger that does something ("matf*" are the signs).
bool trigger_mat(std::string_view name) {
    if (name.starts_with("mat")) name.remove_prefix(3);
    return !name.starts_with("f");
}

struct Standing {
    std::string name;
    Vec3f at;
};
// The lobby's people who stand still: compared over 90 steps.
std::vector<Standing> people(Rig& rig) {
    const auto all = [&] {
        std::map<std::pair<std::string, int>, Vec3f> out;
        for (const auto& ram : rig.engine->get<ModelCtrlManager>()->rams())
            if (ram->generated && ram->node && ram->info_name.starts_with("n_")) {
                const auto& m = ram->node->matrix;
                out[{ram->info_name, ram->index}] = {m(3, 0), m(3, 1), m(3, 2)};
            }
        return out;
    };
    const auto before = all();
    rig.idle(90);
    std::vector<Standing> out;
    for (const auto& [key, at] : all())
        if (const auto it = before.find(key); it != before.end() && flat(it->second, at) < 0.1f) out.push_back({key.first + "#" + std::to_string(key.second), at});
    return out;
}
const Standing* keeper_ahead(const std::vector<Standing>& people, const travel::Spot& spot) {
    const float rad = spot.yaw * 3.14159265f / 180;
    for (const auto& who : people) {
        const float dx = who.at.x - spot.position.x, dz = who.at.z - spot.position.z, along = dx * std::sin(rad) + dz * std::cos(rad);
        const float beside = std::fabs(dx * std::cos(rad) - dz * std::sin(rad));
        if (along >= 7 && along <= 13 && beside <= 2 && std::fabs(who.at.y - spot.position.y) < 5) return &who;
    }
    return nullptr;
}

void check_spots(Rig& rig, const std::string& where, const travel::Place& place, const std::vector<Standing>& still, const dw4::game::WalkMap& map,
                 const HitLandManager::DeliveryShape& shape) {
    const auto& world = rig.engine->get<HitLandManager>()->world();
    for (std::size_t i = 0; i < place.spots.size(); ++i) {
        const auto& at = place.spots[i].position;
        const std::string what = where + ": " + place.name + ", spot " + std::to_string(i + 1);
        const auto floor = world.check_land(at, shape.width, shape.up, shape.down);
        check(floor.found && floor.in_range && std::fabs(floor.position.y - at.y) <= 0.5f,
              what + ": stands on the floor (table y " + std::to_string(at.y) + ", floor " + std::to_string(floor.position.y) + ")");
        check(!world.check_wall(at, {1, 0, 0}, shape.width, shape.down, shape.flags, false).hit &&
                  !world.check_wall(at, {0, 0, 1}, shape.width, shape.down, shape.flags, false).hit,
              what + ": in no wall");
        for (const auto& box : rig.engine->get<MatCtrlManager>()->mat_boxes())
            if (trigger_mat(box.name))
                check(!(at.x >= box.min.x - shape.width && at.x <= box.max.x + shape.width && at.z >= box.min.z - shape.width &&
                        at.z <= box.max.z + shape.width && at.y >= box.min.y - shape.width && at.y <= box.max.y + shape.width),
                      what + ": on the trigger " + box.name);
        for (const auto& who : still)
            check(flat(who.at, at) >= 5 || std::fabs(who.at.y - at.y) > 10, what + ": inside " + who.name + " (" + std::to_string(flat(who.at, at)) + ")");
        const auto reached = map.nearest(at, 6);
        check(reached && std::fabs(reached->y - at.y) < 4, what + ": no way there on foot from the entrance");
    }
}

void places(const std::filesystem::path& data) {
    std::vector<Story> stories;
    for (const int phase : kPhases) {
        stories.push_back({"phase " + std::to_string(phase), phase, {}, false});
        stories.push_back({"phase " + std::to_string(phase) + ", all quests", phase, kSide, true});
        auto closed = kSide;
        closed.insert(closed.end(), {409, 424});
        stories.push_back({"phase " + std::to_string(phase) + ", all quests, two gates closed", phase, closed, true});
    }
    // Prince Mamemon's chain: 392..395 in the Central Area, 396..403 in the Shop Area (each quest leaves the earlier flags on).
    for (int last = 392; last <= 403; ++last) {
        Story story{"Prince Mamemon's flag " + std::to_string(last), 4, {321}, false};
        for (int flag = 392; flag <= last; ++flag) story.on.push_back(flag);
        stories.push_back(story);
    }
    std::set<const travel::Place*> proven;
    for (const auto& story : stories) {
        Rig rig(data, "travel_places");
        for (std::size_t p = 0; p < travel::kParts; ++p) {
            const auto part = Part(p);
            if (story.name.starts_with("Prince") && part == Part::terminal) continue;
            const std::string where = story.name + ", " + travel::part_title(part);
            tell(rig, story);
            // What the list says from another part (the flags alone).
            std::set<const travel::Place*> outside;
            if (!travel::part_of(rig.engine->stage_name()) || travel::part_of(rig.engine->stage_name()) != part)
                for (const auto* place : travel::open_places(*rig.engine, part)) outside.insert(place);
            // The part's natural entry: the player stands there, no warp.
            if (!check(rig.enter(travel::part_stage(part), travel::script_point(travel::part_stage(part), travel::kFirstPoint)), where + ": the stage starts")) break;
            auto* land = rig.engine->get<HitLandManager>();
            const auto shape = land->delivery_shape(rig.model()->info_name, 0);
            if (!check(shape.has_value(), where + ": the player's collision")) break;
            const auto still = people(rig);
            // On foot, not over a stage exit or an effect.
            std::vector<dw4::game::AvoidBox> avoid;
            const auto me = rig.position();
            for (const auto& box : rig.engine->get<MatCtrlManager>()->mat_boxes())
                if (trigger_mat(box.name) && !(me.x >= box.min.x && me.x <= box.max.x && me.z >= box.min.z && me.z <= box.max.z))
                    avoid.push_back({box.min.x, box.min.z, box.max.x, box.max.z});
            const dw4::game::WithoutLimitCircle without(*land);
            const dw4::game::WalkMap map(land->world(), me, 1400.0f, shape->flags, avoid, shape->width);
            for (const auto* place : travel::open_places(*rig.engine, part)) {
                check(outside.contains(place), where + ": " + place->name + " is offered from another part too");
                check_spots(rig, where, *place, still, map, *shape);
                if (!gate_or_circle(*place)) {
                    const auto* keeper = keeper_ahead(still, place->spots[0]);
                    check(keeper != nullptr, where + ": " + place->name + ": somebody stands 10 units ahead of the first spot");
                    if (keeper && prince(*place)) check(keeper->name.starts_with("n_prmame"), where + ": Prince Mamemon himself, not " + keeper->name);
                }
                proven.insert(place);
            }
            // The Prince stands there: then the list has him (the Shop Area only behind the open barrier).
            const bool here = std::any_of(still.begin(), still.end(), [](const Standing& s) { return s.name.starts_with("n_prmame"); });
            for (const auto& place : travel::places())
                if (prince(place) && place.part == part)
                    check(listed(rig, place) == (here && (part != Part::shops || story.has(321))),
                          where + ": Prince Mamemon is listed exactly while he stands there");
        }
        std::cout << "places: " << story.name << " done\n";
    }
    for (const auto& place : travel::places())
        check(proven.contains(&place), std::string(travel::part_title(place.part)) + ", " + place.name + ": seen open in one of the states");
}

// ---------------------------------------------------------------------------
// Arrivals
// ---------------------------------------------------------------------------
// The state every place is open in: phase 4 with all quests; Prince Mamemon
// stands in the Central Area before flag 396 and in the Shop Area from it on.
Story open_state(const travel::Place& place) {
    Story story{"open", 4, kSide, true};
    if (prince(place) && place.part == Part::shops)
        for (int flag = 392; flag <= 396; ++flag) story.on.push_back(flag);
    return story;
}
// Puts a player into the corridor of the emergency consoles.
void into_corridor(Rig& rig, int slot = 0) {
    Packet packet;
    auto matrix = rig.model(slot)->node->matrix;
    matrix(3, 0) = 280;
    matrix(3, 1) = 40;
    matrix(3, 2) = -340;
    packet.matrices.push_back(matrix);
    rig.engine->messenger().send(*rig.engine, "PLAYER", rig.model(slot)->info_name, slot, "SETMATRIX", packet);
    rig.step();
}
bool stands_on(Rig& rig, const travel::Spot& spot, int slot = 0, float reach = 1.0f) {
    const auto at = rig.position(slot);
    return flat(at, spot.position) <= reach && std::fabs(at.y - spot.position.y) <= 1.5f;
}
// The story's flags that are on (a script that asks for one leaves an entry of 0).
std::set<int> flags_on(Rig& rig) {
    std::set<int> out;
    for (const auto& [flag, value] : rig.engine->flags())
        if (value) out.insert(flag);
    return out;
}
// The picture shows the player (the right camera).
bool in_picture(Rig& rig, int slot = 0) {
    std::vector<DrawItem> items;
    Vec4f clear;
    dw4::game::LabelView view;
    rig.engine->render(items, view.camera, clear);
    view.wide_width = 640;
    view.wide_height = view.window_height = 480;
    auto head = rig.position(slot);
    head.y += 8;
    return dw4::game::project_label(head, view, 0.0f).has_value();
}

void arrive(const std::filesystem::path& data) {
    for (const auto& place : travel::places()) {
        const std::string what = std::string(travel::part_title(place.part)) + ", " + place.name;
        Rig rig(data, "travel_arrive");
        tell(rig, open_state(place));
        if (!check(rig.enter(travel::part_stage(place.part), travel::kFirstPoint + place.id), what + ": the stage starts with control")) continue;
        check(stands_on(rig, place.spots[0]), what + ": the player stands on the first spot");
        check(std::fabs(std::remainder(rig.yaw() - place.spots[0].yaw, 360.0f)) < 3, what + ": and faces its way");
        check(rig.model()->generated && rig.model()->seq_name != "SQ_HIDE" && !rig.model()->node->hidden, what + ": visible");
        check(in_picture(rig), what + ": in the picture");
        check(rig.engine->get<PlayerPointManager>()->point_no() == travel::kFirstPoint + place.id, what + ": the snapshot keeps the arrival point");
        if (gate_or_circle(place)) continue;
        bool answered = false;
        for (int i = 0; i < 90 && !answered; ++i) {
            rig.step(i < 3 ? b::a : 0u);
            answered = rig.engine->demo().running() || rig.window() || !rig.model()->control_enabled;
        }
        check(answered, what + ": A talks at once");
    }
}

// ---------------------------------------------------------------------------
// The button
// ---------------------------------------------------------------------------
void press_down(Rig& rig, bool permission, int slot = 0) { rig.press(b::down, 20, permission, slot); }

void buttons(const std::filesystem::path& data) {
    {
        Rig rig(data, "travel_buttons");
        tell(rig, {"", 4, kSide, true});
        if (!check(rig.enter("stagml12", 0), "buttons: the Central Area")) return;
        press_down(rig, false);
        check(!rig.window(), "without the permission D-pad Down opens nothing");
        rig.press(b::down | b::right, 20, true);
        check(!rig.window(), "with another button held it opens nothing");
        rig.press(b::up, 20, true);
        check(!rig.window(), "D-pad Up is not the button (the gestures' in 0.4.0)");
        // (The menu's row asks before it feeds the press: the same answer.)
        using travel::Answer;
        const auto answer = [&](int slot = 0) { return travel::would_open(*rig.engine, slot); };
        check(answer() == Answer::opens, "the menu's row: it would open");
        press_down(rig, true);
        if (travel::offered()) check(rig.window(), "standing with control it opens the window");
        check(answer() == Answer::busy, "the menu's row: not over an open window");
        const auto before = rig.position();
        rig.idle(40); // (like the status window it takes no button in its first half second)
        rig.press(b::b, 90);
        check(!rig.window() && flat(before, rig.position()) < 0.5f, "B closes it, the player stays");
        check(rig.settle(600), "control is back after B");
        rig.press(b::start, 90);
        check(rig.window() && answer() == Answer::busy, "the menu's row: not over the status window");
        rig.press(b::b, 90);
        check(rig.settle(600), "control is back after the status window");
        // The corridor of the emergency consoles: refused by its place, whatever the story says.
        into_corridor(rig);
        check(answer() == Answer::closed, "the menu's row: not in the corridor of the emergency consoles");
        press_down(rig, true);
        check(!rig.window(), "not in the corridor of the emergency consoles");
    }
    // Couch co-op: nobody is taken out of that corridor by a friend outside.
    if constexpr (travel::kEverybodyTravels) {
        Rig rig(data, "travel_corridor", 2);
        tell(rig, {"", 4, kSide, true});
        if (check(rig.enter("stagml12", 0), "buttons: the Central Area, two players")) {
            into_corridor(rig, 1);
            check(travel::would_open(*rig.engine, 0) != travel::Answer::opens, "the menu's row: not while player 2 is in the corridor");
            press_down(rig, true);
            check(!rig.window(), "not while player 2 is in the corridor of the emergency consoles");
        }
    }
    // Where it must stay shut, with the permission given in every step.
    for (const char* stage : {"stagml02", "dng101b1", "stag0101"}) {
        Rig rig(data, "travel_shut");
        tell(rig, {"", 4, kSide, true});
        if (!check(rig.enter(stage, 0), std::string(stage) + ": starts")) continue;
        press_down(rig, true);
        check(!rig.window() && lower(rig.engine->stage_name()) == stage, std::string(stage) + ": D-pad Down opens nothing");
    }
    // The Terminal Area's first scene, and the stage's own start: no control, no window.
    {
        Rig rig(data, "travel_scene");
        tell(rig, {"", 1, {}, false});
        rig.engine->flags().erase(501);
        rig.engine->get<PlayerPointManager>()->set_point_no(1);
        rig.engine->request_stage("stagml11");
        bool opened = false, quiet = false;
        for (int i = 0; i < 3000 && !quiet; ++i) {
            const bool control = rig.model() && rig.model()->control_enabled && rig.settled();
            rig.step(!control && i % 8 < 3 ? b::down : 0u, true);
            opened = opened || (rig.window() && !control);
            quiet = control;
        }
        check(!opened, "no window in the start scene of the Terminal Area");
    }
    // With a cursor in play the permission changes nothing. The same presses twice, one engine with the permission in every
    // step, one without: every step's fingerprint is the same. (The quick panels are a field's: the lobby has none.)
    struct Case {
        const char* name;
        std::uint32_t opens;
        const char* stage;
    };
    for (const auto& c : {Case{"the disk panel", b::l, "dng101b1"}, Case{"the status window", b::start, "stagml12"}}) {
        std::vector<std::uint64_t> prints[2];
        bool opened[2]{};
        for (int with = 0; with < 2; ++with) {
            Rig rig(data, with ? "travel_cursor_on" : "travel_cursor_off");
            rig.keep_prints = true;
            tell(rig, {"", 4, kSide, true});
            for (int record = 0; record < 4; ++record) rig.player().disk_count(record) = 5;
            if (!check(rig.enter(c.stage, 0), std::string(c.name) + ": the stage")) break;
            const std::size_t from = rig.log.size();
            rig.press(c.opens, 90, with == 1);
            opened[with] = rig.window() || rig.model()->panel_open;
            for (int i = 0; i < 4; ++i) rig.press(i == 2 ? b::up : b::down, 20, with == 1);
            rig.press(b::b, 90, with == 1);
            for (std::size_t i = from; i < rig.log.size(); ++i) prints[with].push_back(rig.log[i].print);
        }
        check(opened[0] && opened[1], std::string(c.name) + ": opens");
        check(!prints[0].empty() && prints[0] == prints[1], std::string("D-pad Down in ") + c.name + ": the permission changes no step");
    }
}

// ---------------------------------------------------------------------------
// The window by pad
// ---------------------------------------------------------------------------
// Opens the window and puts the cursor on the place of a part's list: the
// pages stand in the parts' order and the window opens on the page of the own
// part, the cursor on its first line (subwnd_travel.hpp). False when no window
// opened.
bool point_at(Rig& rig, const travel::Place& place) {
    const auto from = travel::part_of(rig.engine->stage_name());
    const auto list = travel::open_places(*rig.engine, place.part);
    const auto it = std::find(list.begin(), list.end(), &place);
    if (!from || it == list.end()) return false;
    rig.press(b::down, 60, true);
    if (!rig.window()) return false;
    for (int page = int(*from); page < int(place.part); ++page) rig.press(b::right, 30);
    for (int page = int(*from); page > int(place.part); --page) rig.press(b::left, 30);
    for (auto line = list.begin(); line != it; ++line) rig.press(b::down, 15);
    return true;
}
// ... and takes it.
bool choose(Rig& rig, const travel::Place& place) {
    if (!point_at(rig, place)) return false;
    rig.press(b::a, 0);
    return true;
}
const travel::Place* place_named(Part part, std::string_view name) {
    for (const auto& place : travel::places())
        if (place.part == part && std::string_view(place.name).starts_with(name)) return &place;
    return nullptr;
}
// One travel, from standing to standing.
bool go(Rig& rig, const std::string& what, const travel::Place* place) {
    if (!check(place != nullptr, what + ": the place is in the table")) return false;
    if (!check(choose(rig, *place), what + ": the window opened and lists it")) return false;
    if (!check(rig.settle(), what + ": control is back")) return false;
    return check(travel::part_of(rig.engine->stage_name()) == place->part, what + ": in its part");
}

// Only the online Save Keeper turns a talk into a local notice. The
// X-Data Keeper beside it uses the same model with a different index.
void keeper(const std::filesystem::path& data) {
    const auto visit = [&](const char* name, bool online, int players, bool blocked) {
        const auto* place = place_named(Part::central, name);
        const auto what = std::string(online ? "online " : "local ") + name + " (" + std::to_string(players) + ")";
        Rig rig(data, "travel_keeper", players);
        if (!check(place != nullptr, what + ": the fast travel destination")) return;
        tell(rig, open_state(*place));
        if (!check(rig.enter("stagml12", travel::kFirstPoint + place->id), what + ": control after arrival")) return;
        if (online) {
            OnlineRules rules;
            rules.enabled = true;
            rules.present = 1;
            rig.engine->set_online(rules);
        }
        int notices = 0;
        bool talk = false, write = false;
        for (int i = 0; i < 120; ++i) {
            rig.step(i % 60 < 40 ? b::a : 0u); // hold A, release, then press again
            for (const auto& event : rig.events) {
                if (event.kind == PortEvent::Kind::save_keeper && event.slot == 0) ++notices;
                if (event.kind == PortEvent::Kind::card_written) write = true;
            }
            talk = rig.engine->demo().running() || rig.window() || !rig.model() || !rig.model()->control_enabled;
            if (talk || rig.engine->pending_stage()) break;
        }
        if (blocked) {
            check(notices == 2, what + ": one autosave notice per press");
            check(!talk && !write && rig.settled() && rig.engine->stage_name() == "stagml12",
                  what + ": no dialog, card write or trip to the save room");
            rig.press(b::start, 90);
            check(rig.window(), what + ": START can still open the status window");
        } else {
            check(talk && !notices, what + ": A starts the original talk");
        }
    };
    visit("Save Keeper", true, 1, true);
    visit("X-Data Keeper", true, 1, false);
    visit("Save Keeper", false, 1, false);
    visit("Save Keeper", false, 2, false);
}

// START in every second step while the window closes, once on the even and once
// on the odd ones of the same trip, so also in the very step in which it starts:
// the windows run before the players there. No status window may open over it.
void start_presses(const std::filesystem::path& data) {
    for (const int joined : {1, 2})
        for (const auto& [part, name] : {std::pair{Part::central, "Bank Keeper"}, std::pair{Part::shops, "Weapon Shop"}}) {
            const std::string what = "START of player " + std::to_string(joined) + " as the window goes, to the " + name;
            const auto* place = place_named(part, name);
            int hits = 0;
            for (int odd = 0; odd < 2; ++odd) {
                Rig rig(data, "travel_start", joined);
                tell(rig, {"", 4, kSide, true});
                if (!check(place && rig.enter("stagml12", 0) && choose(rig, *place), what + ": the window opened and lists it")) return;
                bool opened = false;
                for (int i = 0, trip = 0; i < 240 && trip < 10; ++i) {
                    const bool before = rig.engine->demo().running() != 0, pressed = i % 2 == odd;
                    rig.step(pressed ? b::start : 0u, false, joined - 1);
                    if (!rig.engine->demo().running()) continue;
                    hits += pressed && !before;
                    opened = opened || rig.window();
                    ++trip;
                }
                check(!opened, what + ": no window over the trip");
                if (!check(rig.settle(), what + ": control is back")) return;
                check(travel::part_of(rig.engine->stage_name()) == part && stands_on(rig, place->spots[0], 0, 6.5f), what + ": at the place");
            }
            check(hits == 1, what + ": one of the two pressed it in the trip's first step (" + std::to_string(hits) + ")");
        }
}

// The page Players on a figure of this part (the host's list, as online).
void figure_trips(const std::filesystem::path& data) {
    Rig rig(data, "travel_figure");
    tell(rig, {"", 4, kSide, true});
    const auto *bank = place_named(Part::central, "Bank Keeper"), *cards = place_named(Part::central, "Card Keeper");
    if (!check(bank && cards && rig.enter("stagml12", 0), "page Players: the Central Area")) return;
    travel::PlayersLink link;
    travel::PlayerRow kim;
    kim.member = 5;
    kim.name = "kim";
    kim.reachable = kim.same_part = true;
    kim.at = bank->spots[0];
    link.rows = {kim};
    rig.engine->set_travel_players(&link);
    const auto pick = [&] {
        rig.press(b::down, 60, true);
        for (int page = int(Part::central); page < int(travel::kParts); ++page) rig.press(b::right, 30);
        rig.press(b::a, 0);
        return rig.window();
    };
    if (!check(pick(), "page Players: the window closes")) return;
    int closing = 0;
    for (; rig.window() && closing < 240; ++closing) rig.step();
    if (!check(closing > 10 && closing < 240 && rig.settle(), "page Players: the window goes, control is back (" + std::to_string(closing) + ")")) return;
    check(flat(kim.at.position, rig.position()) < 20 && link.missed.empty(), "page Players: beside the figure, nothing missed");
    // They leave in the window's last steps: nobody moves, and the host gets the name for its line.
    link.rows[0].at = cards->spots[0];
    const auto before = rig.position();
    if (!check(pick(), "page Players: once more")) return;
    rig.idle(closing - 5);
    check(rig.window() && link.answer.empty(), "page Players: the choice is made, the window not gone yet");
    link.rows[0].reachable = false;
    check(rig.settle() && flat(before, rig.position()) < 0.5f, "page Players: a figure that went: the player stays, with control");
    check(link.missed == "kim", "page Players: and it is said who it was (" + link.missed + ")");
    rig.engine->set_travel_players(nullptr);
}

void window(const std::filesystem::path& data) {
    if (!travel::offered()) return;
    Rig rig(data, "travel_window");
    tell(rig, {"", 4, kSide, true});
    if (!check(rig.enter("stagml12", 0), "window: the Central Area")) return;
    struct Leg {
        Part part;
        const char* name;
    };
    // Inside a part, then into every other part from each of the three, and inside a part again after an arrival.
    const Leg legs[] = {{Part::central, "Bank Keeper"},   {Part::central, "Digi-Lab"},       {Part::shops, "Weapon Shop"}, {Part::terminal, "Call Keeper"},
                        {Part::central, "Card Keeper"},   {Part::terminal, "Heal Circle"},   {Part::shops, "Junk Shop"},   {Part::shops, "Disk Shop"},
                        {Part::central, "X-Data Keeper"}, {Part::central, "Save Keeper"}};
    int same = 0, other = 0;
    for (const auto& leg : legs) {
        const auto from = travel::part_of(rig.engine->stage_name());
        const auto flags = flags_on(rig);
        const std::string what = std::string("to ") + travel::part_title(leg.part) + ", " + leg.name;
        const auto* place = place_named(leg.part, leg.name);
        if (!go(rig, what, place)) return;
        // (Inside a part somebody may stand there: 2, then 4 units further back.)
        const bool inside = from == leg.part;
        check(stands_on(rig, place->spots[0], 0, inside ? 6.5f : 1.0f), what + ": at the place");
        check(std::fabs(std::remainder(rig.yaw() - place->spots[0].yaw, 360.0f)) < 3, what + ": facing its way");
        check(in_picture(rig), what + ": in the picture");
        if (inside) check(flags_on(rig) == flags, what + ": no flag of the story changed");
        ++(inside ? same : other);
    }
    check(same >= 3 && other >= 6, "both kinds of travel, every direction");
    // Travel to where one stands already does no harm.
    if (go(rig, "to the place one stands at", place_named(Part::central, "Save Keeper"))) check(in_picture(rig), "still in the picture");
    // Somebody of the lobby on the first spot, held there until the jump: the player gets another spot of the place.
    if (const auto* place = place_named(Part::central, "Card Keeper"); check(place != nullptr, "a taken spot: the place is in the table")) {
        const auto& spots = place->spots;
        ModelCtrlManager::ModelRam* other = nullptr;
        for (const auto& ram : rig.engine->get<ModelCtrlManager>()->rams()) {
            if (!ram->generated || !ram->node || !ram->info_name.starts_with("n_")) continue;
            const auto& m = ram->node->matrix;
            if (flat({m(3, 0), 0, m(3, 2)}, spots[0].position) > 60) other = ram.get();
        }
        if (check(other != nullptr, "a taken spot: somebody to put there") && check(point_at(rig, *place), "a taken spot: the window")) {
            for (int i = 0; i < 240 && !rig.engine->demo().running(); ++i) {
                auto& m = other->node->matrix;
                m(3, 0) = spots[0].position.x;
                m(3, 1) = spots[0].position.y;
                m(3, 2) = spots[0].position.z;
                rig.step(i < 3 ? b::a : 0u);
            }
            check(rig.settle(), "a taken spot: control is back");
            check(std::any_of(spots.begin() + 1, spots.end(), [&](const auto& spot) { return stands_on(rig, spot); }),
                  "a taken spot: the player stands on another one of the place");
        }
    }
    // Twice down in one step's reach: the second press belongs to the window.
    rig.press(b::down, 60, true);
    rig.press(b::down, 20, true);
    check(rig.window(), "one window");
    rig.press(b::b, 90);

    // The zone shuffle does not remap a travel.
    Rig shuffled(data, "travel_shuffle");
    shuffled.engine->cheats().randomizer = dw4::engine::randomizer::legacy_run(20261222, false, 0, 1);
    tell(shuffled, {"", 4, kSide, true});
    if (check(shuffled.enter("stagml12", 0), "zone shuffle: the Central Area") && go(shuffled, "zone shuffle: to the Weapon Shop", place_named(Part::shops, "Weapon Shop")))
        go(shuffled, "zone shuffle: to the Call Keeper", place_named(Part::terminal, "Call Keeper"));

    start_presses(data);
    figure_trips(data);
}

// What the keepers' signs show now: each player's arrow (number 4 is a lone
// player's) and where it stands, his panel, and the text lines in the picture.
std::string sign_of(Rig& rig) {
    std::string out;
    for (const char* name : {"i_pointcur", "i_stpnl06"})
        for (const auto& ram : rig.engine->get<ModelCtrlManager>()->rams()) {
            if (!ram->generated || !ram->node || ram->info_name != name) continue;
            if (ram->seq_name.starts_with("SQ_CLOSE") || ram->seq_name.starts_with("SQ_ERAS")) continue;
            const auto& m = ram->node->matrix;
            out += std::string(name) + "#" + std::to_string(ram->index) + " (" + std::to_string(std::lround(m(3, 0))) + ", " + std::to_string(std::lround(m(3, 2))) + ") ";
        }
    std::vector<DrawItem> items;
    FrameCamera camera;
    Vec4f clear;
    rig.engine->render(items, camera, clear);
    std::set<std::string> lines;
    const auto* text = rig.engine->get<TextCtlManager>();
    for (const auto& item : items)
        if (const auto line = text ? text->line_of(item.geometry) : std::nullopt; line && line->layer == "POINTFONT00") lines.emplace(line->name);
    for (const auto& line : lines) out += line + " ";
    return out;
}

// The signs are floor mats with one arrow, panel and text line per player for
// all of them. A jump from one to another has to leave the old one first:
// every way between the four shops, so both orders of MATCTRL's list.
void signs(const std::filesystem::path& data) {
    if (!travel::offered()) return;
    const char* shops[] = {"Weapon Shop", "Armor Shop", "Weapon Shop", "Chip Shop", "Weapon Shop", "Disk Shop", "Armor Shop", "Chip Shop", "Armor Shop", "Disk Shop", "Chip Shop", "Disk Shop", "Weapon Shop"};
    // (The barrier to the Junk Shop closed: nothing but the shops is left to wait at.)
    const std::vector<int> quests{89, 90, 91, 92, 93, 94, 95, 96};
    for (const int joined : {1, 2}) {
        const std::string who = "signs, " + std::to_string(joined) + (joined == 1 ? " player" : " players");
        std::map<std::string, std::string> arrival;
        for (const char* name : {"Weapon Shop", "Armor Shop", "Chip Shop", "Disk Shop"}) {
            const auto* place = place_named(Part::shops, name);
            Rig rig(data, "travel_signs", joined);
            tell(rig, {"", 4, quests, false});
            if (!check(place && rig.enter("stagml13", travel::kFirstPoint + place->id), who + ": the arrival at the " + name)) return;
            rig.idle(90);
            arrival[name] = sign_of(rig);
            check(arrival[name].find("i_pointcur") != std::string::npos && arrival[name].find("font0") != std::string::npos,
                  who + ": the " + name + " has a sign (" + arrival[name] + ")");
        }
        Rig rig(data, "travel_signs", joined);
        tell(rig, {"", 4, quests, false});
        if (!check(rig.enter("stagml13", 0), who + ": the Shop Area")) return;
        for (const char* name : shops) {
            const std::string what = who + ": to the " + name;
            const auto* place = place_named(Part::shops, name);
            if (!go(rig, what, place)) return;
            rig.idle(90);
            // (Somebody walking by may have moved the player a little back; the sign is the same.)
            check(sign_of(rig) == arrival[name], what + ": its sign (" + sign_of(rig) + ") is the arrival's (" + arrival[name] + ")");
        }
    }
}

void states(const std::filesystem::path& data) {
    if (!travel::offered()) return;
    Rig rig(data, "travel_states");
    rig.keep_prints = true;
    tell(rig, {"", 4, kSide, true});
    if (!check(rig.enter("stagml12", 0), "states: the Central Area")) return;
    const auto permission = [](const std::vector<Rig::Step>& log) { return std::any_of(log.begin(), log.end(), [](const auto& s) { return s.travel; }); };
    const auto version = [&](Rig& r) { return dw4::game::state_file_version(permission(r.log), r.engine->stage_snapshot()->point_no); };
    check(version(rig) == 2, "states: before any travel 0.3.1 reads the file");
    // A state in the open window, and one after a jump inside the part.
    rig.press(b::down, 60, true);
    check(rig.window(), "states: the window is open");
    {
        const auto snapshot = *rig.engine->stage_snapshot();
        const auto log = rig.log;
        const bool drawn = rig.load_drawn;
        Rig again(data, "travel_states_again");
        check(again.replay_differences(snapshot, log, drawn) == 0, "states: replayed up to the open window, every step the same");
        check(again.window(), "states: the replayed window is open");
        auto shut = log;
        for (auto& step : shut) step.travel = false;
        again.replay_differences(snapshot, shut, drawn);
        check(!again.window(), "states: without the recorded permission it would not open (what a version 2 file means)");
    }
    rig.press(b::b, 90);
    if (!go(rig, "states: to the Bank Keeper", place_named(Part::central, "Bank Keeper"))) return;
    check(version(rig) == 3, "states: a travel press in the log, 0.3.1 refuses the file");
    {
        const auto snapshot = *rig.engine->stage_snapshot();
        const auto log = rig.log;
        const auto at = rig.position();
        const bool drawn = rig.load_drawn;
        Rig again(data, "travel_states_again");
        check(again.replay_differences(snapshot, log, drawn) == 0, "states: a jump inside the part replayed, every step the same");
        check(flat(again.position(), at) < 0.01f, "states: at the same place");
    }
    // From one sign to another, with the stop in the dark between them.
    if (!go(rig, "states: to the Card Keeper", place_named(Part::central, "Card Keeper"))) return;
    {
        const auto snapshot = *rig.engine->stage_snapshot();
        const auto log = rig.log;
        const bool drawn = rig.load_drawn;
        Rig again(data, "travel_states_again");
        check(again.replay_differences(snapshot, log, drawn) == 0, "states: a jump from sign to sign replayed, every step the same");
    }
    // After an arrival in another part: the new stage's log holds no travel press, its snapshot the point.
    if (!go(rig, "states: to the Weapon Shop", place_named(Part::shops, "Weapon Shop"))) return;
    check(!permission(rig.log) && rig.engine->stage_snapshot()->point_no >= travel::kFirstPoint && version(rig) == 3,
          "states: made after an arrival, 0.3.1 refuses it by the point");
    {
        const auto snapshot = decode_snapshot(rig.engine->snapshot_bytes(SnapshotForm::raw));
        const auto log = rig.log;
        const auto at = rig.position();
        const bool drawn = rig.load_drawn;
        Rig again(data, "travel_states_again");
        check(again.replay_differences(snapshot, log, drawn) == 0, "states: an arrival replayed from the file's bytes, every step the same");
        check(flat(again.position(), at) < 0.01f && again.settled(), "states: standing there with control");
    }
    // Back through an exit of the stage's own the point is the disc's again.
    rig.engine->get<PlayerPointManager>()->set_point_no(0);
    rig.engine->request_stage("stagml12");
    rig.step();
    if (check(rig.settle(), "states: a stage change as on foot")) check(version(rig) == 2, "states: from then on a file 0.3.1 reads");
}

void couch(const std::filesystem::path& data) {
    if (!travel::offered()) return;
    for (int joined = 2; joined <= 4; ++joined) {
        const std::string who = std::to_string(joined) + " players";
        Rig rig(data, "travel_couch", joined);
        tell(rig, {"", 4, kSide, true});
        if (!check(rig.enter("stagml12", 0), who + ": the Central Area")) continue;
        const auto together = [&](const std::string& what, const travel::Place& place) {
            auto* land = rig.engine->get<HitLandManager>();
            for (int slot = 0; slot < joined; ++slot) {
                const auto at = rig.position(slot);
                const std::string p = what + ": player " + std::to_string(slot + 1);
                check(std::any_of(place.spots.begin(), place.spots.end(), [&](const auto& spot) { return flat(at, spot.position) <= 6.5f; }), p + " came along");
                const auto shape = land->delivery_shape(rig.model(slot)->info_name, slot);
                if (check(shape.has_value(), p + " has his collision")) {
                    const auto floor = land->world().check_land(at, shape->width, shape->up, shape->down);
                    check(floor.found && std::fabs(floor.position.y - at.y) <= 1, p + " on the floor");
                    const dw4::game::WithoutLimitCircle without(*land);
                    check(!land->world().check_wall(at, {1, 0, 0}, shape->width, shape->down, shape->flags, false).hit &&
                              !land->world().check_wall(at, {0, 0, 1}, shape->width, shape->down, shape->flags, false).hit,
                          p + " in no wall");
                }
                check(in_picture(rig, slot), p + " in the picture");
                for (int other = 0; other < slot; ++other) {
                    const float gap = flat(at, rig.position(other));
                    check(gap >= 3 && gap < 40, p + " beside player " + std::to_string(other + 1) + ", inside the ring (" + std::to_string(gap) + ")");
                }
            }
        };
        const auto* bank = place_named(Part::central, "Bank Keeper");
        if (go(rig, who + ", inside the part", bank)) together(who + ", inside the part", *bank);
        const auto* weapons = place_named(Part::shops, "Weapon Shop");
        if (go(rig, who + ", into another part", weapons)) together(who + ", into another part", *weapons);
        // The last player opens the window himself: everybody travels.
        rig.press(b::down, 60, true, joined - 1);
        if (check(rig.window(), who + ": every player may open it")) {
            const auto list = travel::open_places(*rig.engine, Part::shops);
            const auto armor = std::find_if(list.begin(), list.end(), [](const auto* p) { return std::string_view(p->name).starts_with("Armor Shop"); });
            for (auto line = list.begin(); line != list.end() && line != armor; ++line) rig.press(b::down, 15, false, joined - 1);
            rig.press(b::a, 0, false, joined - 1);
            if (check(rig.settle() && armor != list.end(), who + ": the last player's travel")) together(who + ", the last player's travel", **armor);
        }
        // Somebody busy (in the air): nobody is torn out of it, no window opens.
        for (int i = 0; i < 3; ++i) rig.step(b::x, false, 1);
        rig.idle(5);
        check(rig.model(1)->seq_name == "SQ_JUMP", who + ": player 2 jumps");
        check(travel::would_open(*rig.engine, 0) == travel::Answer::busy, who + ": the menu's row waits for player 2");
        press_down(rig, true);
        check(!rig.window(), who + ": refused while player 2 is in the air");
        rig.idle(60);
        press_down(rig, true);
        check(rig.window(), who + ": open once he stands again");
    }
}

// Every way inside a part, from standing at one place to standing at another,
// and nobody presses anything on the way: settle() would page a scene through
// that a floor trigger started. The wait before the next trip differs, so the
// old sign's arrow is just coming, there, or long there.
void ways(const std::filesystem::path& data) {
    if (!travel::offered()) return;
    const std::array<int, 3> waits{0, 12, 90};
    int trips = 0;
    for (const auto part : {Part::terminal, Part::central, Part::shops}) {
        for (const int wait : waits) {
            Rig rig(data, "travel_ways");
            tell(rig, {"", 4, kSide, true});
            const std::string start = std::string("ways, ") + travel::part_title(part) + ", " + std::to_string(wait) + " steps";
            if (!check(rig.enter(travel::part_stage(part), travel::script_point(travel::part_stage(part), travel::kFirstPoint)), start + ": the part")) continue;
            const auto list = travel::open_places(*rig.engine, part);
            // (Every ordered pair once: a walk along all edges.)
            std::vector<const travel::Place*> route;
            for (std::size_t a = 0; a < list.size(); ++a)
                for (std::size_t b = a + 1; b < list.size(); ++b) {
                    route.push_back(list[a]);
                    route.push_back(list[b]);
                    route.push_back(list[a]);
                }
            const travel::Place* from = nullptr;
            for (const auto* to : route) {
                if (to == from) continue;
                const std::string what = start + ": " + (from ? from->name : "the entrance") + " to " + to->name;
                if (!check(choose(rig, *to), what + ": the window opened and lists it")) return;
                int calm = 0, steps = 0;
                for (; steps < 900 && calm < 30; ++steps) {
                    rig.step();
                    calm = rig.settled() ? calm + 1 : 0;
                }
                const auto at = rig.position();
                if (!check(calm >= 30, what + ": control is back by itself (demo " + std::to_string(rig.engine->demo().running()) + ", pads " +
                                           std::to_string(rig.engine->pad_input_enabled()) + ", " + rig.model()->seq_name + ", at " + std::to_string(at.x) + " " +
                                           std::to_string(at.y) + " " + std::to_string(at.z) + ")"))
                    return;
                check(stands_on(rig, to->spots[0], 0, 6.5f), what + ": at the place");
                ++trips;
                rig.idle(wait);
                from = to;
            }
        }
    }
    check(trips > 400, "ways: " + std::to_string(trips) + " trips");
}

// The window freezes the stage. Opened in the very step in which the light of
// the last trip had ended, it met the fade between its end and its removal,
// and the fade stayed frozen: the next trip waited for it without end, the
// pads off (0.3.2; one wait of all of these).
void quick_presses(const std::filesystem::path& data) {
    if (!travel::offered()) return;
    const auto *room = place_named(Part::terminal, "Commander Room Gate"), *heal = place_named(Part::terminal, "Heal Circle");
    if (!check(room && heal, "quick presses: the places")) return;
    std::string bad;
    bool before = false, after = false;
    for (int wait = 0; wait < 30; ++wait) {
        Rig rig(data, "travel_quick");
        tell(rig, {"", 4, kSide, true});
        const auto trip = [&](const travel::Place& place) {
            if (!choose(rig, place)) return false;
            for (int i = 0; i < 200 && rig.window(); ++i) rig.step();
            rig.idle(5);
            for (int i = 0; i < 600; ++i, rig.step())
                if (!rig.window() && !rig.engine->demo().running() && rig.engine->pad_input_enabled()) return true;
            return false;
        };
        if (!check(rig.enter("stagml11", 1) && trip(*room), "quick presses: the first trip")) return;
        rig.idle(wait);
        const auto* fade = rig.engine->get<ModelCtrlManager>()->find("i_fadewn01", 0);
        if (!check(fade != nullptr, "quick presses: the fade")) return;
        (fade->generated ? before : after) = true;
        if (!trip(*heal)) {
            bad += " " + std::to_string(wait);
            continue;
        }
        rig.idle(120);
        check(stands_on(rig, heal->spots[0], 0, 6.5f), "quick presses: at the Heal Circle after a wait of " + std::to_string(wait));
    }
    check(bad.empty(), "quick presses: control is back after the second trip; not after a wait of" + bad);
    check(before && after, "quick presses: the waits reach from before the fade's removal to after it");

    // The repair itself: an action left frozen by a model that is gone thaws
    // with the window in shared steps too (LAN 53 and online 63). A state's
    // log made before the repairs still replays with the original behaviour.
    const auto thaws = [&](const char* stage, std::uint8_t present, bool repairs) {
        Rig rig(data, "travel_quick");
        tell(rig, {"", 4, kSide, true});
        if (!check(rig.enter(stage, 0), std::string("quick presses: ") + stage)) return false;
        auto& engine = *rig.engine;
        // (Any model of the stage that is not there, its action as the window left it.)
        ActionManager::ActionRam* action = nullptr;
        for (const auto& ram : engine.get<ModelCtrlManager>()->rams()) {
            if (ram->generated) continue;
            if ((action = const_cast<ActionManager::ActionRam*>(engine.get<ActionManager>()->find(ram->info_name, ram->index)))) break;
        }
        if (!check(action != nullptr, std::string("quick presses: a model that is gone in ") + stage)) return false;
        engine.step({}, false, false, repairs);
        if (present) {
            OnlineRules rules;
            rules.enabled = true;
            rules.present = present;
            engine.set_online(rules);
        }
        action->frozen = true;
        Packet packet;
        engine.messenger().send(engine, "MODELCTRL", std::nullopt, -1, "OFFREEZE", packet);
        const bool still = action->frozen;
        if (present) engine.set_online({});
        return !still;
    };
    check(thaws("stagml11", 0, true), "thaw: offline or LAN");
    check(thaws("stagml11", 1, true), "thaw: online, alone in the lobby");
    check(thaws("stag0101", 0, true), "thaw: offline in a field");
    check(thaws("stagml11", 3, true), "thaw with two members");
    check(thaws("stag0101", 1, true), "thaw in an online field before another player joins");
    check(thaws("stag0101", 15, true), "thaw in a full online field");
    check(!thaws("stagml11", 0, false), "no thaw in the log of a state before the repairs");
}

} // namespace

int main(int argc, char** argv) {
    numbers();
    parts();
    const auto data = test_data(argc, argv);
    const std::string only = argc > 2 ? argv[2] : "";
    if (data.empty()) {
        std::cout << "lobby_travel: the places skipped, no game data (argument 1 or DW4_TEST_DATA)\n";
        return finish("lobby_travel");
    }
    if (!travel::offered()) check(false, "the table of places is empty: this build offers no travel");
    const std::pair<const char*, void (*)(const std::filesystem::path&)> sections[] = {
        {"rules", rules}, {"places", places}, {"arrive", arrive}, {"keeper", keeper}, {"buttons", buttons}, {"window", window}, {"signs", signs}, {"ways", ways}, {"quick", quick_presses}, {"states", states}, {"couch", couch}};
    try {
        for (const auto& [name, run] : sections) {
            if (!only.empty() && only != name) continue;
            const int before = failures;
            run(data);
            std::cout << "lobby_travel, " << name << ": " << (failures == before ? "passed" : std::to_string(failures - before) + " failed") << std::endl;
        }
    } catch (const std::exception& e) {
        check(false, std::string("stopped: ") + e.what());
    }
    return finish("lobby_travel");
}
