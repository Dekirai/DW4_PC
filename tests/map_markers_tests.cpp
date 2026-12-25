// The global map observes a local picture. In particular switching the
// viewer or reading the marker list must not affect a replay or a peer.
#include "map_markers.hpp"
#include "map_placement.hpp"
#include "online/presence.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/scene_graph.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace dw4::engine;
using namespace dw4::game;

int checks{};
void check(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

// The minimap as GlobalMap::draw asks for it, in a viewport of width x height.
struct Picture {
    std::optional<MapView> view;
    bool built = false; // the floor was asked for
};
Picture picture(Engine& engine, MapMarkers& map, std::vector<MapMarker>& markers, float width, float height, int own_slot = 0,
                const std::optional<HudPart>& results = {}) {
    static const MapFloor floor{-300, 20, 2, 800, 400, {}};
    Picture out;
    out.view = map_placement(engine, own_slot, {}, MapOptions{}, width, height, map, markers, [&] {
        out.built = true;
        return &floor;
    }, results);
    return out;
}

// Two players on one screen.
struct World {
    Engine engine;
    ModelCtrlManager* models{};
    std::array<dw4::PadSample, 4> pads{};

    explicit World(const std::filesystem::path& data) : engine(data) {
        engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_map_markers_test_cards");
        CardSetting none;
        none.mode = CardSetting::Mode::none;
        engine.set_card_setting(0, none);
        engine.set_card_setting(1, none);
        engine.cheats().fast_loading = true;
        auto* sys = engine.get<GameSystem>();
        sys->direct_start = true;
        sys->players[0].joined = sys->players[1].joined = true;
        sys->ninzu = 2;
        models = engine.get<ModelCtrlManager>();
        pads[0].connected = pads[1].connected = true;
    }

    void step(int count = 1) {
        for (int i = 0; i < count; ++i) {
            engine.step(pads);
            if (!engine.held()) engine.traverse_scene();
        }
    }
    // The requested stage, until both players stand in it.
    void arrive() {
        for (int i = 0; i < 2000; ++i) {
            step();
            if (!engine.loading() && engine.stage_active() && models->player(0) && models->player(1)) break;
        }
    }
    // A command as the scripts send it.
    void send(const char* category, std::optional<std::string_view> name, int index, const char* command, std::vector<std::string> strings = {}) {
        const Messenger::PortOnly scope(engine.messenger());
        Packet packet;
        for (auto& text : strings) packet.strings.emplace_back(std::move(text));
        engine.messenger().send(engine, category, name, index, command, packet);
    }
};

void stages(const std::filesystem::path& data) {
    MapMarkers map;
    std::vector<MapMarker> markers;
    auto count = [&](MapKind kind) {
        return std::count_if(markers.begin(), markers.end(), [=](const auto& m) { return m.kind == kind; });
    };
    World world(data);
    auto& engine = world.engine;
    auto* models = world.models;
    auto& pads = world.pads;
    auto step = [&] { world.step(); };
    bool scene = false; // a scene had the picture after the arrival
    auto enter = [&](const char* stage) {
        engine.request_stage(stage);
        check(!map.collect(engine, 0, {}, markers) && markers.empty(), "pending change drops the previous stage");
        world.arrive();
        scene = false;
        for (int i = 0; i < 240; ++i) {
            step();
            scene |= map_scene(engine);
        }
        check(engine.stage_name() == stage, "entered the requested stage");
        const auto before = engine.net_fingerprint();
        const auto place = map.collect(engine, 0, {}, markers);
        (void)map_scene(engine);
        (void)boss_bar(engine);
        check(before == engine.net_fingerprint(), "reading the map leaves the simulation unchanged");
        check(place && place->x == markers.back().x && place->z == markers.back().z, "the map follows the own player");
        check(count(MapKind::Own) == 1 && count(MapKind::Team) == 1 && markers.back().slot == 0, "two local players");
    };

    enter("stagml12");
    check(count(MapKind::Save) == 1 && !count(MapKind::Npc), "only the save Digi-Elf, no hidden NPCs");
    check(count(MapKind::Exit) == 7, "three floor exits and four stage-changing consoles");
    std::array<online::RemoteSample, 4> remote{};
    for (auto& sample : remote) {
        sample.stage = "stagML12";
        sample.x = 150;
        sample.z = 42;
        sample.yaw = -0.5f;
        sample.hp = 75;
    }
    remote[1].stage = "stagml11";
    remote[2].x = std::numeric_limits<float>::quiet_NaN();
    remote[3].yaw = std::numeric_limits<float>::infinity();
    map.collect(engine, 1, remote, markers);
    check(count(MapKind::Remote) == 1, "only a finite sample in this stage");
    const auto& own = markers.back();
    const auto& actor = models->player(1)->node->matrix;
    check(own.kind == MapKind::Own && own.slot == 1 && own.x == actor(3, 0) && own.z == actor(3, 2) &&
              own.yaw == std::atan2(actor(2, 0), actor(2, 2)), "second player's position and facing");
    check(!map.collect(engine, -1, remote, markers) && markers.empty(), "a viewer without a character has no map");

    enter("dng101b1");
    check(count(MapKind::Exit) == 2 && count(MapKind::Box) == 5 && !count(MapKind::Save), "the floor, no stale lobby markers");
    check(count(MapKind::Interactive) == 1, "the map recorder");
    check(!count(MapKind::Item), "no inactive item pool entries");
    check(!boss_bar(engine), "no boss bar without a boss");
    // Same drop and pickup as pause_loadout_tests.cpp (full).
    {
        const Messenger::PortOnly scope(engine.messenger());
        Packet space;
        engine.messenger().send(engine, "MODELCTRL", "g_000item", -1, "FIND_SPACE", space);
        check(!space.ints.empty(), "available item slot");
        const auto& m = models->player(0)->node->matrix;
        Packet drop;
        drop.vectors.push_back({m(3, 0) + 0.5f, m(3, 1), m(3, 2)});
        drop.ints = {0, 0};
        engine.messenger().send(engine, "MODELCTRL", "g_000item", space.ints[0], "GENERATE", drop);
    }
    for (int i = 0; i < 45; ++i) step();
    map.collect(engine, 0, {}, markers);
    check(count(MapKind::Item) == 1, "live drop");
    for (int i = 0; i < 30; ++i) {
        pads[0].buttons = i < 3 ? dw4::pad_button::a : 0;
        step();
    }
    map.collect(engine, 0, {}, markers);
    check(!count(MapKind::Item), "picked up item disappears");

    enter("stag0101");
    check(count(MapKind::Enemy) > 0 && count(MapKind::Interactive) > 0 && count(MapKind::Exit) == 3, "Goblin Pass landmarks");
    check(count(MapKind::Spawner) > 0, "waiting radar generators");

    enter("stagml11");
    check(count(MapKind::Npc) > 0 && !count(MapKind::Save) && !count(MapKind::Enemy), "terminal area NPCs");

    enter("stagbs06");
    check(count(MapKind::Boss) == 1, "Daemon's final form, no boss markers for its scenery");
    bool hidden = true; // no picture of the scene had the map
    const auto watch = [&] {
        if (!map_scene(engine)) return;
        scene = true;
        const auto shot = picture(engine, map, markers, 1024, 768);
        hidden &= !shot.view && !shot.built;
    };
    // The bar comes 430 steps after the start (first.lua), the picture is the
    // players' again once the entry camera is through.
    auto bar = boss_bar(engine);
    for (int i = 0; i < 1500 && (!bar || map_scene(engine)); ++i) {
        watch();
        step();
        bar = boss_bar(engine);
    }
    check(scene && hidden, "the map leaves the boss' entry scene alone");
    check(!map_scene(engine) && bar, "the fight shows the boss bar");
    check(bar->top < 35 && bar->bottom > 35 && bar->left < 91 && bar->right > 549, "the bar at the top of the picture");
    // 1024 x 768 is 1.6 times the HUD's 640 x 480. The corner's margin is 17
    // there, 24 in 1920 x 1080, where the bar ends left of the map.
    auto narrow = picture(engine, map, markers, 1024, 768).view;
    check(narrow && narrow->top > bar->bottom * 1.6f && narrow->top < bar->bottom * 1.6f + 20 && narrow->left < bar->right * 1.6f,
          "in 4:3 the map stands right below the boss bar");
    const HudPart results{93.5f, 9, 546.5f, 107}; // (four players', hud_results.hpp)
    check(picture(engine, map, markers, 1024, 768, 0, results).view->top == narrow->top, "a new boss's bar comes first");
    const auto wide = picture(engine, map, markers, 1920, 1080).view;
    check(wide && wide->top == 24, "in 16:9 the map keeps its corner beside the bar");
    world.send("MODELCTRL", "i_bosshp06", 0, "SQ_CLOSE");
    step();
    check(!boss_bar(engine), "a closed bar no longer moves the map");
    narrow = picture(engine, map, markers, 1024, 768).view;
    check(narrow && narrow->top == 17, "the map is back in its corner after the fight");
    const auto below = picture(engine, map, markers, 1024, 768, 0, results).view;
    check(below && below->top == 189 && below->left == narrow->left, "in 4:3 it makes room for the results after the boss");
    const auto beside = picture(engine, map, markers, 1920, 1080, 0, results).view;
    check(beside && beside->top == 24, "in 16:9 it stands beside them");
}

// Talks, scenes and a defeat on a dungeon floor, on one screen and online.
void scenes(const std::filesystem::path& data) {
    MapMarkers map;
    std::vector<MapMarker> markers;
    auto count = [&](MapKind kind) {
        return std::count_if(markers.begin(), markers.end(), [=](const auto& m) { return m.kind == kind; });
    };
    World world(data);
    auto& engine = world.engine;
    auto* models = world.models;
    engine.request_stage("dng101b1");
    world.arrive();
    world.step(60);
    for (int i = 0; i < 1500 && map_scene(engine); ++i) world.step();
    check(!map_scene(engine), "no scene while the players walk");

    // The map recorder's talk (hit_n_recorderdng.lua) takes both layers out,
    // Apocalymon's death scene (hit_f_apocaly.lua) WN00 alone, both without
    // locking the pad.
    const auto shown = [&](int own_slot = 0) {
        const auto shot = picture(engine, map, markers, 1024, 768, own_slot);
        check(shot.view.has_value() == shot.built, "the floor is built for a picture with a map only");
        return shot.built;
    };
    check(shown(), "a map while the players walk");
    for (const char* layer : {"WN00", "WN01"}) {
        world.send("LAYERCTL", {}, -1, "SWITCH", {layer, "CLR"});
        check(map_scene(engine) && engine.pad_input_enabled() && !shown(), "a talk hides the map without a pad lock");
        world.send("LAYERCTL", {}, -1, "SWITCH", {layer, "SET"});
        check(!map_scene(engine) && shown(), "the map comes back with the HUD");
    }
    engine.set_pad_input_enabled(false);
    check(!map_scene(engine) && !shown(), "no map while the pad is locked");
    engine.set_pad_input_enabled(true);
    check(shown(), "the map comes back with the pad");
    world.send("CAMERA", {}, -1, "SETDEMOCAMERA", {"entry"});
    world.step(3);
    check(map_scene(engine) && !shown(), "a demo camera has the picture");
    world.send("CAMERA", {}, -1, "SETBOXCAMERA");
    world.step(3);
    check(!map_scene(engine) && shown(), "the players' camera is back");

    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0011;
    rules.player_cameras = 0b0011;
    engine.set_online(rules);
    world.step(3);
    const auto own_talk = [&](const char* mode) {
        const Engine::SceneScope scope(engine, 1);
        for (const char* layer : {"WN01", "WN00"}) world.send("LAYERCTL", {}, -1, "SWITCH", {layer, mode});
    };
    own_talk("CLR");
    check(!map_scene(engine) && shown(), "another member's own talk leaves this picture alone");
    engine.set_view_slot(1);
    check(map_scene(engine) && !shown(1), "the own talk hides the map online");
    own_talk("SET");
    check(!map_scene(engine), "the map comes back after the own talk");
    engine.set_view_slot(0);

    // As in a fight: no HP left, then the death sequence, whose end leaves
    // the capsule.
    const auto defeat = [&](int slot) {
        const std::string name = models->player(slot)->info_name;
        {
            const Messenger::PortOnly scope(engine.messenger());
            Packet hp;
            hp.ints = {slot, 0, 0, 0};
            engine.messenger().send(engine, "GAMERAM", std::nullopt, 0, "ADDHP", hp);
        }
        world.send("PLAYER", name, slot, "SQ_DEAD");
        for (int i = 0; i < 900 && models->player(slot); ++i) world.step();
        check(!models->player(slot), "the defeated player is gone");
    };
    const auto follows_partner = [&](const char* message) {
        const auto place = map.collect(engine, 0, {}, markers);
        const auto* partner = models->player(1);
        check(partner && place && place->x == partner->node->matrix(3, 0) && place->z == partner->node->matrix(3, 2) &&
                  !count(MapKind::Own) && count(MapKind::Team) == 1 && count(MapKind::Item) >= 1,
              message);
        const auto view = picture(engine, map, markers, 1024, 768).view;
        check(view && view->x == place->x && view->z == place->z, "the picture's map stands over the partner");
    };
    defeat(0);
    check(engine.picture_slot() == 1 && !map_scene(engine), "the picture is the partner's");
    follows_partner("online a defeated member's map follows the watched partner and shows the capsule");
    engine.set_online(OnlineRules{});
    follows_partner("on one screen the map goes on without player 1");
    const auto place = map.collect(engine, 1, {}, markers);
    check(place && markers.back().kind == MapKind::Own && markers.back().slot == 1 && !count(MapKind::Team),
          "the partner's own map has no marker of the defeated player");
    defeat(1);
    check(!map.collect(engine, 0, {}, markers) && markers.empty() && !shown(), "no map over the game over");
}
} // namespace

int main(int argc, char** argv) {
    try {
        {
            // (An online engine has to be the only one: gone before scenes().)
            Engine empty{dw4::MountedResources{}};
            std::vector<MapMarker> markers{{MapKind::Own, 1, 2}};
            check(!MapMarkers{}.collect(empty, 0, {}, markers) && markers.empty(), "no markers before the first stage");
            check(!map_scene(empty) && !boss_bar(empty), "no scene and no boss before the first stage");
        }
        std::string data = argc > 1 ? argv[1] : "";
        if (data.empty())
            if (const char* path = std::getenv("DW4_TEST_DATA")) data = path;
        if (!data.empty() && std::filesystem::exists(data)) {
            stages(data);
            scenes(data);
        } else std::cout << "Map stage tests skipped (no game data: DW4_TEST_DATA)\n";
        std::cout << checks << " map marker checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Map marker test failed: " << error.what() << '\n';
        return 1;
    }
}
