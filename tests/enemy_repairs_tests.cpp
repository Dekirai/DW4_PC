// Repairs of the enemies in 0.3.2, with the game data:
//   merge     the last boss's saucer (stagBS04): three mechas walk to the
//             corner under it and turn into the boss's machine there. Their
//             point is a text "V<x,y,z>", which the port read as 0, 0, 0 up
//             to 0.3.1 (MDLsetWorldPosTarget, lua_host.cpp);
//   transfer  Daemon can only take over a machine that still has HP;
//   entrance  Mummymon climbs out of the ground: its clip leaves one bone out
//             (Clip::bone_track);
//   drop      nothing an enemy drops lies behind a barrier that only stops
//             players (GeneraterManager::drop_place);
//   open      wherever the player stands, and what lies in the room stays
//             where the enemy fell;
//   ledge     what falls below a ledge stays there;
//   fall      an enemy struck down beside such a pot.
// The steps of a save state a game up to 0.56.0 made replay without the merge
// and the drops' places (Engine::repairs).
// Usage: dw4_enemy_repairs_tests DATA_ROOT [merge|transfer|entrance|drop|open|ledge|fall]
// (skipped without the data).
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace dw4::engine;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

struct Stage {
    Engine engine;
    GameSystem* sys{};
    ModelCtrlManager* models{};
    std::array<dw4::PadSample, 4> pads{};
    bool repairs{};

    // online: a stage group of that many, else players on one machine.
    Stage(const std::filesystem::path& data, const char* stage, int players, bool with_repairs = true, bool online = false)
        : engine(data), repairs(with_repairs) {
        engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_enemy_repairs_test_cards");
        CardSetting none;
        none.mode = CardSetting::Mode::none;
        engine.set_card_setting(0, none);
        engine.set_card_setting(1, none);
        engine.cheats().fast_loading = true;
        engine.cheats().god = true;
        sys = engine.get<GameSystem>();
        models = engine.get<ModelCtrlManager>();
        sys->direct_start = true;
        for (int i = 0; i < players; ++i) {
            sys->players[std::size_t(i)].joined = true;
            pads[std::size_t(i)].connected = true;
        }
        if (online) {
            OnlineRules rules;
            rules.enabled = true;
            rules.present = std::uint8_t((1 << players) - 1);
            engine.set_online(rules);
        }
        engine.request_stage(stage);
        for (int i = 0; i < 4000 && !(engine.stage_active() && !engine.loading() && models->player(0)); ++i) step();
        check(engine.stage_active() && models->player(0), std::string(stage) + ": a player stands there");
    }
    void step(bool live_daemon_targets = true) {
        // (God mode is off online: they stay alive this way.)
        for (int slot = 0; slot < 4; ++slot)
            if (const auto* player = models->player(slot); player && player->hp > 0) const_cast<ModelCtrlManager::ModelRam*>(player)->hp = 1000000;
        engine.step(pads, false, false, repairs, live_daemon_targets);
        if (!engine.held()) engine.traverse_scene();
    }
    void send(const char* category, std::optional<std::string_view> name, int index, const char* command, Packet packet = {}) {
        const Messenger::PortOnly scope(engine.messenger());
        engine.messenger().send(engine, category, name, index, command, packet);
    }
    bool live(const char* name, int index) {
        if (!engine.messenger().count("MODELCTRL", name, index)) return false;
        Packet packet;
        engine.messenger().send(engine, "MODELCTRL", name, index, "ISRUN", packet);
        return !packet.bools.empty() && packet.bools[0];
    }
    const ModelCtrlManager::ModelRam* model(const char* name, int index) {
        const auto* ram = live(name, index) ? models->find(name, index) : nullptr;
        return ram && ram->node ? ram : nullptr;
    }
    void start(const std::string& generator) {
        Packet packet;
        packet.strings.emplace_back(generator);
        send("GENERATER", std::nullopt, -1, "START", std::move(packet));
    }
    // The first player's weapon meets the middle of the enemy.
    void strike(const ModelCtrlManager::ModelRam& target) {
        auto& stats = sys->players[0].stats;
        stats.meichuritsu = 100000;
        stats.tsuyosa = 100000;
        const auto* player = models->player(0);
        const auto& m = target.node->matrix;
        Vec3f at{m(3, 0), m(3, 1), m(3, 2)};
        if (target.hit && !target.hit->boxes.empty()) {
            const auto& [lo, hi] = target.hit->boxes.front();
            const float x = (lo.x + hi.x) * 0.5f, y = (lo.y + hi.y) * 0.5f, z = (lo.z + hi.z) * 0.5f;
            const auto world = [&](int j) { return x * m(0, j) + y * m(1, j) + z * m(2, j) + m(3, j); };
            at = {world(0), world(1), world(2)};
        }
        Packet packet;
        packet.ints = {10001, 0};
        packet.vectors = {Vec3f{at.x - 2, at.y - 2, at.z - 2}, Vec3f{at.x + 2, at.y + 2, at.z + 2}};
        packet.matrices.push_back(player->node->matrix);
        packet.strings.emplace_back(player->info_name);
        send("MODELCTRL", target.info_name, target.index, "CHKBULLET", std::move(packet));
    }
    void place(int slot, const Vec3f& at) {
        auto& m = models->player(slot)->node->matrix;
        m(3, 0) = at.x, m(3, 1) = at.y, m(3, 2) = at.z;
    }
};

Vec3f place_of(const Node& node) { return {node.matrix(3, 0), node.matrix(3, 1), node.matrix(3, 2)}; }
std::string text(const Vec3f& v) { return std::to_string(v.x) + ", " + std::to_string(v.y) + ", " + std::to_string(v.z); }

// --- merge ---------------------------------------------------------------
struct Outcome {
    int corner = -1;            // of the saucer (g_UFOPos)
    std::set<int> targets_seen; // the corners the mechas were sent to; -1: the middle, -2: another point
    bool merged = false;        // a machine f_devl1b stands there
    float merged_at = 1e9f;     // its distance to the corner when it came
};

int corner_of(float x, float z) {
    if (std::fabs(std::fabs(x) - 40.0f) > 0.01f || std::fabs(std::fabs(z) - 40.0f) > 0.01f) return x == 0 && z == 0 ? -1 : -2;
    return x > 0 ? (z < 0 ? 0 : 1) : (z > 0 ? 2 : 3);
}

Outcome saucer(Stage& arena, std::uint32_t seed) {
    Outcome out;
    // The boss's own entrance first, then its attack, as its AI starts it.
    for (int i = 0; i < 2000 && !arena.live("f_devl1", 0); ++i) arena.step();
    for (int i = 0; i < 900; ++i) arena.step();
    fight::generator().seed(seed);
    arena.send("MODELCTRL", "f_devl1", 0, "SQ_MAGIC");
    std::set<int> before;
    for (int i = 0; i < 4; ++i)
        if (arena.live("f_devl1b", i)) before.insert(i);
    for (int i = 0; i < 3000 && !out.merged; ++i) {
        arena.step();
        if (const auto* ufo = out.corner < 0 ? arena.model("f_devl1c", 0) : nullptr) out.corner = corner_of(ufo->node->matrix(3, 0), ufo->node->matrix(3, 2));
        for (int n = 0; n < 3; ++n)
            if (const auto* mecha = arena.model("e_mecha4bs", n); mecha && mecha->seq_name.rfind("SQ_WALK", 0) == 0)
                out.targets_seen.insert(corner_of(mecha->ai_world_target.x, mecha->ai_world_target.z));
        for (int n = 0; n < 4; ++n)
            if (const auto* machine = before.count(n) ? nullptr : arena.model("f_devl1b", n)) {
                out.merged = true;
                const float dx = machine->node->matrix(3, 0) - (out.corner <= 1 ? 40.0f : -40.0f);
                const float dz = machine->node->matrix(3, 2) - (out.corner == 0 || out.corner == 3 ? -40.0f : 40.0f);
                out.merged_at = std::sqrt(dx * dx + dz * dz);
            }
    }
    return out;
}

std::string text_of(const Outcome& o) {
    std::string targets;
    for (const int t : o.targets_seen) targets += " " + std::to_string(t);
    return "saucer at corner " + std::to_string(o.corner) + ", mechas sent to" + (targets.empty() ? " nothing" : targets) + ", " +
           (o.merged ? "merged " + std::to_string(o.merged_at) + " from it" : "not merged");
}

void merge(const std::filesystem::path& data) {
    std::set<int> corners;
    for (std::uint32_t seed = 1; seed <= 24 && corners.size() < 4; ++seed) {
        const int players = 1 + int(seed % 4);
        Stage arena(data, "stagbs04", players, true);
        const auto o = saucer(arena, seed * 7919u);
        std::cout << "merge: " << players << " players: " << text_of(o) << '\n';
        check(o.corner >= 0, "the saucer comes to one of its four corners");
        check(o.targets_seen == std::set<int>{o.corner}, "every mecha walks to the saucer's corner: " + text_of(o));
        check(o.merged && o.merged_at < 30.0f, "one that is there becomes the machine: " + text_of(o));
        corners.insert(o.corner);
    }
    check(corners.size() == 4, "all four corners were seen");
    {
        Stage arena(data, "stagbs04", 1, false);
        const auto o = saucer(arena, 7919u);
        std::cout << "merge: as 0.3.1: " << text_of(o) << '\n';
        check(o.targets_seen == std::set<int>{-1} && !o.merged, "an older save state's step is 0.3.1's: " + text_of(o));
    }
    for (const int members : {1, 2, 4}) {
        Stage arena(data, "stagbs04", members, true, true);
        const auto o = saucer(arena, 7919u);
        std::cout << "merge: online, " << members << " present: " << text_of(o) << '\n';
        check(o.merged && o.targets_seen == std::set<int>{o.corner}, "in a stage group too: " + text_of(o));
    }
}

// --- transfer ------------------------------------------------------------
void transfer(const std::filesystem::path& data) {
    // Keep only the last machine. For the live fallback, leave two and let
    // Daemon look past the dying one in the lower slot.
    const auto run = [&](int delay, bool survivor, bool legacy, int players) {
        Stage arena(data, "stagbs04", players, true, players > 1);
        check(saucer(arena, 7919u).merged, "the machines arrive");
        for (int i = 0; i < 310; ++i) arena.step();
        const auto kill = [&](const char* name, int slot) {
            auto* m = arena.models->find(name, slot);
            check(m && m->generated && m->hp > 0, std::string(name) + " is alive before the strike");
            m->hp = 1;
            arena.strike(*m);
            check(m->hp == 0, std::string(name) + " took a lethal hit");
        };
        kill("f_devl1b", 0);
        if (!survivor) kill("f_devl1b", 1);
        for (int i = 0; i < 230; ++i) arena.step(!legacy);
        const int last = survivor ? 1 : 2;
        check(!arena.live("f_devl1b", last - 1), "earlier machine has disappeared");
        kill("f_devl1b", last);
        for (int i = 0; i < delay; ++i) arena.step(!legacy);
        check(arena.live("f_devl1b", last) == (delay < 60), "dying machine stays generated until erase");
        arena.engine.set_port_events(true);
        kill("f_devl1", 0);
        const bool transfer_expected = legacy || survivor;
        const auto* chosen = arena.model("f_devl1b", 2);
        if (transfer_expected)
            check(chosen && chosen->seq_name == "SQ_CHADMG", "Daemon takes the correct machine");
        if (!legacy && delay < 60)
            check(arena.model("f_devl1b", last)->seq_name != "SQ_CHADMG", "a dying machine cannot receive Daemon");
        int defeats = 0;
        for (const auto& event : arena.engine.take_port_events())
            if (event.kind == PortEvent::Kind::enemy_defeated && event.text == "f_devl1") ++defeats;
        check(defeats == (transfer_expected ? 0 : 1), "only a real phase finish awards EXP");
        for (int i = 0; i < 350; ++i) arena.step(!legacy);
        const auto* boss = arena.model("f_devl1", 0);
        check(bool(boss && boss->hp > 0) == transfer_expected, "only a valid transfer restores HP");
    };
    run(0, false, false, 1);   // both hits in one step
    run(1, false, false, 1);   // one step apart
    run(30, false, false, 2);  // shared stage
    run(120, false, false, 1); // already erased
    run(1, true, false, 1);    // a later slot can still save him
    run(1, false, true, 1);    // replay of the old hit order
}

// --- entrance ------------------------------------------------------------
void entrance(const std::filesystem::path& data) {
    Stage field(data, "stag0201", 1);
    // The player stands where it comes, so that the camera sees it.
    const Vec3f beside{-195, 200, 243};
    for (int i = 0; i < 300; ++i) field.place(0, beside), field.step();
    field.start("GENE-49");
    auto* actions = field.engine.get<ActionManager>();
    int steps = 0;
    for (; steps < 600 && !field.live("e_mummy", 0); ++steps) field.step();
    check(field.live("e_mummy", 0), "Mummymon comes");
    float first = 0, highest = -100, jump = 0, last = 0;
    int seen = 0, waited = 0;
    for (int i = 0; i < 200 && waited < 30; ++i) {
        field.step();
        const auto* ram = actions->find("e_mummy", 0);
        check(ram && ram->database, "its action");
        if ((ram->motion.clip != "trnsIN" && !seen) || ram->pose.bone_world.empty()) continue; // (not drawn yet)
        const auto& names = ram->database->skeleton().names;
        const auto head = std::size_t(std::find(names.begin(), names.end(), "atama") - names.begin());
        check(head < ram->pose.bone_world.size(), "its head");
        const float y = ram->pose.bone_world[head](3, 1);
        if (!seen) first = y;
        else jump = std::max(jump, std::fabs(y - last));
        last = y;
        highest = std::max(highest, y);
        ++seen;
        if (ram->motion.clip != "trnsIN") ++waited;
    }
    std::cout << "entrance: " << seen << " steps, head from " << first << " to " << highest << ", largest step " << jump << '\n';
    check(seen > 60, "the whole entrance was seen");
    check(first < 0.0f, "it starts in the ground: " + std::to_string(first));
    check(highest > 10.0f, "it stands up: " + std::to_string(highest));
    check(jump < 1.5f, "it climbs, it does not pop up: " + std::to_string(jump));
    // The clip itself.
    auto& motions = *actions->find("e_mummy", 0)->database;
    const auto* way = motions.clip("trnsIN");
    const auto* wait = motions.clip("wait01");
    check(way && wait, "its clips");
    check(way->bone_track.size() == 26 && way->bone_track[0] == 0 && way->bone_track[1] == -1 && way->bone_track[2] == 1 && way->bone_track[25] == 24,
          "one track per bone, none for the second bone");
    for (std::size_t b = 0; b < wait->bone_track.size(); ++b) check(wait->bone_track[b] == int(b), "a clip with every bone");
}

// --- drop ----------------------------------------------------------------
void drop(const std::filesystem::path& data) {
    int niches = 0;
    for (const char* name : {"dng204b2", "dng205b1", "dng205b2", "dng206f1", "dng206f2"}) {
        Stage stage(data, name, 1, true);
        for (int i = 0; i < 300; ++i) stage.step();
        const auto& world = stage.engine.get<HitLandManager>()->world();
        int here = 0;
        for (const auto& t : world.triangles()) {
            if ((t.kind & 0x1FFu) != 4u || !world.group_enabled(t.group) || std::fabs(t.normal.y) > 0.1f) continue;
            // The middle of this part of the barrier, at the floor.
            const Vec3f middle{(t.a.x + t.b.x + t.c.x) / 3, std::min({t.a.y, t.b.y, t.c.y}), (t.a.z + t.b.z + t.c.z) / 3};
            bool pot = false;
            for (int n = 0; n < 12; ++n)
                if (const auto* one = stage.model("g_dpot", n)) {
                    const auto at = place_of(*one->node);
                    pot = pot || std::hypot(at.x - middle.x, at.z - middle.z) < 30;
                }
            if (!pot) continue;
            ++here;
            const auto along = [&](float d) { return Vec3f{middle.x + t.normal.x * d, middle.y, middle.z + t.normal.z * d}; };
            stage.repairs = true;
            stage.step();
            stage.place(0, along(20));
            const Vec3f inside = along(-10), lies = GeneraterManager::drop_place(stage.engine, inside);
            const std::string where = std::string(name) + ": from " + text(inside) + " to " + text(lies);
            const float front = (lies.x - middle.x) * t.normal.x + (lies.z - middle.z) * t.normal.z;
            check(front > 2.5f && front < 8.0f, where + ": before the barrier");
            check(std::fabs(lies.y - middle.y) < 1.0f, where + ": on the floor");
            check(!world.stops_player(HitSegment::between({along(20).x, lies.y + 3, along(20).z}, {lies.x, lies.y + 3, lies.z})), where + ": the player gets there");
            const Vec3f outside = along(12), stays = GeneraterManager::drop_place(stage.engine, outside);
            check(stays.x == outside.x && stays.y == outside.y && stays.z == outside.z, std::string(name) + ": a drop on the player's side stays");
            stage.repairs = false;
            stage.step();
            stage.place(0, along(20));
            const Vec3f original = GeneraterManager::drop_place(stage.engine, inside);
            check(original.x == inside.x && original.y == inside.y && original.z == inside.z, std::string(name) + ": an older save state's step as 0.3.1 and the original");
        }
        std::cout << "drop: " << name << ": " << here << " parts of barriers round the pots\n";
        niches += here;
    }
    check(niches >= 40, "the barriers were found: " + std::to_string(niches));
    Stage group(data, "dng206f2", 2, true, true);
    for (int slot = 0; slot < 2; ++slot) group.place(slot, {90, 100, -138});
    const Vec3f lies = GeneraterManager::drop_place(group.engine, {117, 100, -138});
    check(lies.x < 105.0f, "in a stage group too: at " + text(lies));
}

// The niches lie in corners of their rooms, so a line between two places of
// the room often crosses one, and the nearest player may stand behind the
// room's wall. Every drop in a niche is taken out into the room, wherever the
// player stands, and every one in the room stays where it is.
void open_floor(const std::filesystem::path& data) {
    for (const char* name : {"dng204b2", "dng205b1", "dng206f2", "dngq2b1e", "dngq4b2e"}) {
        Stage stage(data, name, 1);
        for (int i = 0; i < 300; ++i) stage.step();
        const auto& world = stage.engine.get<HitLandManager>()->world();
        const auto line = [](const Vec3f& a, const Vec3f& b) { return HitSegment::between({a.x, a.y + 3, a.z}, {b.x, a.y + 3, b.z}); };
        long behind = 0, around = 0, open = 0, crossing = 0;
        int niches = 0;
        for (int n = 0; n < 12; ++n) {
            const auto* one = stage.model("g_dpot", n);
            if (!one) continue;
            const auto pot = place_of(*one->node);
            std::vector<Vec3f> before; // its barrier, seen from the room
            for (const auto& t : world.triangles()) {
                const Vec3f middle{(t.a.x + t.b.x + t.c.x) / 3, pot.y, (t.a.z + t.b.z + t.c.z) / 3};
                if ((t.kind & 0x1FFu) == 4u && std::hypot(middle.x - pot.x, middle.z - pot.z) < 30)
                    before.push_back({middle.x + t.normal.x * 6, pot.y, middle.z + t.normal.z * 6});
            }
            if (before.empty()) continue;
            ++niches;
            // Spots on the floor round the pot (a little beside its own lines,
            // so that none lies right on a wall and no line meets a corner exactly), and what one walks to from a
            // place there without crossing a wall in either direction.
            constexpr int reach = 14, side = 2 * reach + 1;
            constexpr float cell = 4.0f;
            const auto at = [&](int i) { return Vec3f{pot.x + 1.3f + float(i % side - reach) * cell, pot.y, pot.z + 0.8f + float(i / side - reach) * cell}; };
            const auto walk = [&](const std::vector<Vec3f>& starts) {
                std::vector<char> seen(std::size_t(side * side));
                std::vector<int> next;
                const auto reached = [&](const Vec3f& from, int i) {
                    if (seen[std::size_t(i)] || world.stops_player(line(from, at(i))) || world.stops_player(line(at(i), from))) return;
                    const auto land = world.check_land(at(i), 1.0f, 7.0f, 7.0f);
                    if (!land.found || !land.in_range || std::fabs(land.position.y - pot.y) >= 1.0f) return;
                    seen[std::size_t(i)] = 1;
                    next.push_back(i);
                };
                for (const auto& start : starts)
                    for (int i = 0; i < side * side; ++i)
                        if (std::hypot(at(i).x - start.x, at(i).z - start.z) < cell) reached(start, i);
                while (!next.empty()) {
                    const int i = next.back();
                    next.pop_back();
                    if (i % side > 0) reached(at(i), i - 1);
                    if (i % side < side - 1) reached(at(i), i + 1);
                    if (i / side > 0) reached(at(i), i - side);
                    if (i / side < side - 1) reached(at(i), i + side);
                }
                return seen;
            };
            const auto niche = walk({pot}), room = walk(before);
            const auto in_room = [&](const Vec3f& place) {
                for (int i = 0; i < side * side; ++i)
                    if (room[std::size_t(i)] && std::hypot(at(i).x - place.x, at(i).z - place.z) < cell && !world.stops_player(line(place, at(i)))) return true;
                return false;
            };
            for (int i = 0; i < side * side; ++i) check(!(niche[std::size_t(i)] && room[std::size_t(i)]), std::string(name) + ": the barrier is closed at " + text(at(i)));
            for (int p = 0; p < side * side; p += 5) {
                // (Every place with floor under both feet, the next rooms too.)
                const auto floor = [&](float x, float z) {
                    const auto land = world.check_land({at(p).x + x, pot.y, at(p).z + z}, 1.0f, 7.0f, 7.0f);
                    return land.found && land.in_range;
                };
                if (niche[std::size_t(p)] || !floor(-3, 0) || !floor(3, 0) || !floor(0, -3) || !floor(0, 3)) continue;
                stage.place(0, at(p));
                for (int i = 0; i < side * side; ++i) {
                    if (!niche[std::size_t(i)] && !room[std::size_t(i)]) continue;
                    const Vec3f from = at(i), lies = GeneraterManager::drop_place(stage.engine, from);
                    const std::string where = std::string(name) + ": player at " + text(at(p)) + ", drop from " + text(from) + " to " + text(lies);
                    if (niche[std::size_t(i)]) {
                        ++behind;
                        around += !room[std::size_t(p)];
                        check(in_room(lies), where + ": out of the niche, in the room");
                    } else {
                        ++open;
                        crossing += world.stops_player(line(at(p), from));
                        check(lies.x == from.x && lies.y == from.y && lies.z == from.z, where + ": in the room it stays");
                    }
                }
            }
        }
        std::cout << "open: " << name << ": " << niches << " niches, " << behind << " drops taken out of one, " << around << " with the player elsewhere, " << open
                  << " in the room stay, " << crossing << " of them out of the player's sight\n";
        check(niches >= 2 && behind > 1000 && crossing > 1000, std::string(name) + ": both kinds were seen");
    }
}

// The other barriers stand on ledges ("safewall") and open when all players
// have come there, so what falls below is not out of reach: it stays.
void ledge(const std::filesystem::path& data) {
    int seen = 0;
    for (const char* name : {"dng205b3", "dng310f3", "dngq4b2e", "dngq6b01"}) {
        Stage stage(data, name, 1);
        for (int i = 0; i < 300; ++i) stage.step();
        const auto& world = stage.engine.get<HitLandManager>()->world();
        int here = 0;
        for (const auto& t : world.triangles()) {
            if ((t.kind & 0x1FFu) != 4u || !world.group_enabled(t.group) || std::fabs(t.normal.y) > 0.1f) continue;
            const Vec3f middle{(t.a.x + t.b.x + t.c.x) / 3, std::min({t.a.y, t.b.y, t.c.y}), (t.a.z + t.b.z + t.c.z) / 3};
            const auto along = [&](float d) -> std::optional<Vec3f> {
                Vec3f at{middle.x + t.normal.x * d, middle.y, middle.z + t.normal.z * d};
                const auto land = world.check_land(at, 1.0f, 30.0f, 60.0f);
                if (!land.found) return std::nullopt;
                at.y = land.position.y;
                return at;
            };
            const auto above = along(10), below = along(-24), beside = along(-34);
            if (!above || !below || !beside || above->y - below->y < 15.0f) continue; // (a niche's)
            ++here;
            const std::string where = std::string(name) + ": drop from " + text(*below);
            for (const auto& player : {*above, *beside}) {
                stage.place(0, player);
                const Vec3f stays = GeneraterManager::drop_place(stage.engine, *below);
                check(stays.x == below->x && stays.y == below->y && stays.z == below->z, where + " with the player at " + text(player) + ": to " + text(stays));
            }
        }
        std::cout << "ledge: " << name << ": " << here << " parts of barriers\n";
        seen += here;
    }
    check(seen >= 10, "the ledges were found: " + std::to_string(seen));
}

// An enemy falls beside its pot, once with the repair and once without.
void fall(const std::filesystem::path& data) {
    for (const bool repairs : {true, false}) {
        bool dropped = false;
        for (std::uint32_t seed = 1; seed <= 40 && !dropped; ++seed) {
            Stage stage(data, "dng206f2", 1, repairs);
            for (int i = 0; i < 120; ++i) stage.step();
            fight::generator().seed(seed * 7919u);
            const ModelCtrlManager::ModelRam* enemy = nullptr;
            for (int g = 0; g < 60 && !enemy; ++g) {
                stage.start((g < 10 ? "GENE-0" : "GENE-") + std::to_string(g));
                for (int i = 0; i < 4 && !enemy; ++i) {
                    stage.step();
                    enemy = stage.model("e_minotaru", 0);
                }
            }
            check(enemy != nullptr, "a Minotarumon of the Virus Lab");
            const Vec3f pot{125, 100, -135}, spot{117, 100, -138}, before{90, 100, -138};
            const auto* first = stage.model("g_dpot", 0);
            check(first && std::fabs(place_of(*first->node).x - pot.x) < 0.1f && std::fabs(place_of(*first->node).z - pot.z) < 0.1f, "its pot");
            const auto items = [&] {
                std::vector<const ModelCtrlManager::ModelRam*> found;
                for (const auto& ram : stage.models->rams())
                    if (ram->generated && ram->node && ram->item_table >= 0) found.push_back(ram.get());
                return found;
            };
            for (int i = 0; i < 240; ++i) stage.step();
            const auto old = items();
            for (int i = 0; i < 600 && !dropped; ++i) {
                // Struck until it falls, held there while it does.
                if (enemy->generated && enemy->node) {
                    auto& m = enemy->node->matrix;
                    m(3, 0) = spot.x, m(3, 1) = spot.y, m(3, 2) = spot.z;
                    if (enemy->hp > 0 && enemy->muteki == 0.0f) stage.strike(*enemy);
                }
                stage.place(0, before);
                stage.step();
                for (const auto* item : items()) {
                    if (std::find(old.begin(), old.end(), item) != old.end()) continue;
                    const auto at = place_of(*item->node);
                    if (std::hypot(at.x - spot.x, at.z - spot.z) > 30) continue; // (another one's)
                    dropped = true;
                    std::cout << "fall: " << (repairs ? "repaired" : "as 0.3.1") << ": " << item->info_name << " at " << text(at) << '\n';
                    check((at.x < 105.0f) == repairs, "beside the pot behind the barrier only without the repair: " + text(at));
                }
            }
        }
        check(dropped, "it dropped something in one of the tries");
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2 || !std::filesystem::exists(argv[1])) {
        std::cout << "enemy_repairs: skipped (no game data)\n";
        return 0;
    }
    const std::string_view only = argc > 2 ? argv[2] : "";
    int failed = 0;
    for (const auto& [name, run] : {std::pair{"merge", &merge}, {"transfer", &transfer}, {"entrance", &entrance}, {"drop", &drop},
                                   {"open", &open_floor}, {"ledge", &ledge}, {"fall", &fall}}) {
        if (!only.empty() && only != name) continue;
        try {
            run(argv[1]);
        } catch (const std::exception& error) {
            std::cerr << "enemy_repairs: " << name << ": " << error.what() << '\n';
            ++failed;
        }
    }
    if (failed) return 1;
    std::cout << "enemy_repairs: ok (" << checks << " checks)\n";
    return 0;
}
