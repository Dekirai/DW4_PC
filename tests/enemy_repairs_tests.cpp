// Repairs of the enemies in 0.3.2, with the game data:
//   merge     the last boss's saucer (stagBS04): three mechas walk to the
//             corner under it and turn into the boss's machine there. Their
//             point is a text "V<x,y,z>", which the port read as 0, 0, 0 up
//             to 0.3.1 (MDLsetWorldPosTarget, lua_host.cpp);
//   entrance  Mummymon climbs out of the ground (ClipReading, actor.hpp): the
//             picture only, the simulated pose stays 0.3.1's;
//   drop      nothing an enemy drops lies behind a barrier that only stops
//             players (GeneraterManager::drop_place).
// The first and the last change the simulation, so they run only where every
// machine that computes the step has them (Engine::repairs_allowed): offline,
// and in a stage group whose members' games all do.
// Usage: dw4_enemy_repairs_tests DATA_ROOT [merge|entrance|drop] (skipped
// without the data).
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

    // online: a stage group of that many; `newer` of them play 0.3.2, whose own
    // lobby gives the mark. It decides, whatever the caller passes.
    Stage(const std::filesystem::path& data, const char* stage, int players, bool with_repairs, bool online = false, int newer = 0)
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
            if (i < newer) sys->players[std::size_t(i)].downdata[kRepairsMark] = kRepairs;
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
    void step() {
        // (God mode is off online: they stay alive this way.)
        for (int slot = 0; slot < 4; ++slot)
            if (const auto* player = models->player(slot); player && player->hp > 0) const_cast<ModelCtrlManager::ModelRam*>(player)->hp = 1000000;
        engine.step(pads, false, false, repairs);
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
        check(o.targets_seen == std::set<int>{-1} && !o.merged, "a step without the switch is 0.3.1's: " + text_of(o));
    }
    for (const auto& [members, newer] : {std::pair{1, 1}, {2, 2}, {4, 4}, {1, 0}, {2, 1}, {4, 3}}) {
        Stage arena(data, "stagbs04", members, newer < members, true, newer); // (the caller's word does not count)
        const auto o = saucer(arena, 7919u);
        std::cout << "merge: online, " << newer << " of " << members << " with 0.3.2: " << text_of(o) << '\n';
        if (newer == members)
            check(o.merged && o.targets_seen == std::set<int>{o.corner}, "a group of 0.3.2 games: repaired: " + text_of(o));
        else
            check(!o.merged && o.targets_seen == std::set<int>{-1}, "with a 0.3.1 game: 0.3.1's step: " + text_of(o));
    }
}

// --- entrance ------------------------------------------------------------
void entrance(const std::filesystem::path& data) {
    Stage field(data, "stag0201", 1, true);
    // The player stands where it comes, so that the camera sees it.
    const Vec3f beside{-195, 200, 243};
    for (int i = 0; i < 300; ++i) field.place(0, beside), field.step();
    field.start("GENE-49");
    auto* actions = field.engine.get<ActionManager>();
    int steps = 0;
    for (; steps < 600 && !field.live("e_mummy", 0); ++steps) field.step();
    check(field.live("e_mummy", 0), "Mummymon comes");
    float first = 0, highest = -100, jump = 0, simulated_jump = 0, last_head = 0, last_simulated = 0;
    int seen = 0, waited = 0;
    for (int i = 0; i < 200 && waited < 30; ++i) {
        field.step();
        const auto* ram = actions->find("e_mummy", 0);
        check(ram && !ram->actors.empty() && ram->database, "its action");
        const auto* shown = actions->shown_pose(*ram->actors.front());
        if (ram->motion.clip == "trnsIN" || seen) {
            const auto& names = ram->database->skeleton().names;
            const auto head = std::size_t(std::find(names.begin(), names.end(), "atama") - names.begin());
            if (!seen && ram->pose.bone_world.empty()) continue; // (not drawn yet)
            check(shown && head < shown->bone_world.size() && ram->pose.bone_world.size() == shown->bone_world.size(), "its head");
            const float y = shown->bone_world[head](3, 1), simulated = ram->pose.bone_world[head](3, 1);
            if (!seen) first = y;
            else jump = std::max(jump, std::fabs(y - last_head)), simulated_jump = std::max(simulated_jump, std::fabs(simulated - last_simulated));
            last_head = y, last_simulated = simulated;
            highest = std::max(highest, y);
            ++seen;
            if (ram->motion.clip == "trnsIN") check(shown != &ram->pose, "the picture has a pose of its own while it climbs out");
            if (ram->motion.clip != "trnsIN") ++waited;
            if (waited == 30) check(shown == &ram->pose, "and the simulated one again afterwards");
        }
    }
    std::cout << "entrance: " << seen << " steps, head from " << first << " to " << highest << ", largest step " << jump << " (simulated " << simulated_jump
              << ")\n";
    check(seen > 60, "the whole entrance was seen");
    check(first < 0.0f, "it starts in the ground: " + std::to_string(first));
    check(highest > 10.0f, "it stands up: " + std::to_string(highest));
    check(jump < 1.5f, "it climbs, it does not pop up: " + std::to_string(jump));
}

// The clip itself, both ways.
void clip(const std::filesystem::path& data) {
    Stage field(data, "stag0201", 1, true);
    const auto* ram = field.engine.get<ActionManager>()->find("e_mummy", 0);
    check(ram && ram->database, "Mummymon's motions");
    auto& motions = *ram->database;
    const auto* way = motions.clip("trnsIN");
    const auto* wait = motions.clip("wait01");
    check(way && wait, "its clips");
    check(way->misread && !wait->misread, "only the clip without one bone was misread");
    check(way->bone_track.size() == 26 && way->bone_track[0] == 0 && way->bone_track[1] == -1 && way->bone_track[2] == 1 && way->bone_track[25] == 24,
          "one track per bone, none for the second bone");
    MotionState motion;
    motion.clip = "wait01";
    ActorPose old, original;
    std::vector<Mat4> a, b;
    check(evaluate_pose(motions, motion, 700000000, old, a) && evaluate_pose(motions, motion, 700000000, original, b, ClipReading::original), "wait01");
    for (std::size_t i = 0; i < old.bone_world.size(); ++i)
        check(old.bone_world[i].m == original.bone_world[i].m, "a clip with every bone reads the same both ways");
    // What the tick state holds stays 0.3.1's: every track one bone too early,
    // two before the one it belongs to. Members of 0.3.1 compare it.
    motion.clip = "trnsIN";
    check(evaluate_pose(motions, motion, 500000000, old, a) && evaluate_pose(motions, motion, 500000000, original, b, ClipReading::original), "trnsIN");
    for (std::size_t i = 1; i + 2 < a.size(); ++i)
        for (int row = 0; row < 3; ++row)
            for (int column = 0; column < 3; ++column)
                check(a[i](row, column) == b[i + 2](row, column), "the simulated pose is still the one of 0.3.1");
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
            check(!world.last_players_wall(HitSegment::between({along(20).x, lies.y + 3, along(20).z}, {lies.x, lies.y + 3, lies.z})), where + ": the player gets there");
            const Vec3f outside = along(12), stays = GeneraterManager::drop_place(stage.engine, outside);
            check(stays.x == outside.x && stays.y == outside.y && stays.z == outside.z, std::string(name) + ": a drop on the player's side stays");
            stage.repairs = false;
            stage.step();
            stage.place(0, along(20));
            const Vec3f original = GeneraterManager::drop_place(stage.engine, inside);
            check(original.x == inside.x && original.y == inside.y && original.z == inside.z, std::string(name) + ": without the switch as 0.3.1 and the original");
        }
        std::cout << "drop: " << name << ": " << here << " parts of barriers round the pots\n";
        niches += here;
    }
    check(niches >= 40, "the barriers were found: " + std::to_string(niches));
    // A stage group: only when every member's game has the repair.
    for (const int newer : {2, 1}) {
        Stage group(data, "dng206f2", 2, newer == 1, true, newer);
        for (int slot = 0; slot < 2; ++slot) group.place(slot, {90, 100, -138});
        const Vec3f spot{117, 100, -138}, lies = GeneraterManager::drop_place(group.engine, spot);
        check((lies.x < 105.0f) == (newer == 2) && (newer == 2 || lies.x == spot.x), std::to_string(newer) + " of 2 members with 0.3.2: at " + text(lies));
    }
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
    for (const auto& [name, run] : {std::pair{"merge", &merge}, {"entrance", &entrance}, {"clip", &clip}, {"drop", &drop}, {"fall", &fall}}) {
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
