// The global map observes a local picture. In particular switching the
// viewer or reading the marker list must not affect a replay or a peer.
#include "map_markers.hpp"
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
#include <stdexcept>

namespace {
using namespace dw4::engine;
using namespace dw4::game;

int checks{};
void check(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void stages(const std::filesystem::path& data) {
    MapMarkers map;
    std::vector<MapMarker> markers;
    auto count = [&](MapKind kind) {
        return std::count_if(markers.begin(), markers.end(), [=](const auto& m) { return m.kind == kind; });
    };
    Engine engine(data);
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
    auto* models = engine.get<ModelCtrlManager>();
    std::array<dw4::PadSample, 4> pads{};
    pads[0].connected = pads[1].connected = true;
    auto step = [&] {
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
    };
    auto enter = [&](const char* stage) {
        engine.request_stage(stage);
        map.collect(engine, 0, {}, markers);
        check(markers.empty(), "pending change drops the previous stage");
        for (int i = 0; i < 2000; ++i) {
            step();
            if (!engine.loading() && engine.stage_active() && models->player(0) && models->player(1)) break;
        }
        for (int i = 0; i < 240; ++i) step();
        check(engine.stage_name() == stage, "entered the requested stage");
        const auto before = engine.net_fingerprint();
        map.collect(engine, 0, {}, markers);
        check(before == engine.net_fingerprint(), "reading the map leaves the simulation unchanged");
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
    map.collect(engine, -1, remote, markers);
    check(markers.empty(), "a viewer without a character has no map");

    enter("dng101b1");
    check(count(MapKind::Exit) == 2 && count(MapKind::Box) == 5 && !count(MapKind::Save), "the floor, no stale lobby markers");
    check(count(MapKind::Interactive) == 1, "the map recorder");
    check(!count(MapKind::Item), "no inactive item pool entries");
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
}
} // namespace

int main(int argc, char** argv) {
    try {
        Engine empty{dw4::MountedResources{}};
        std::vector<MapMarker> markers{{MapKind::Own, 1, 2}};
        MapMarkers{}.collect(empty, 0, {}, markers);
        check(markers.empty(), "no markers before the first stage");
        std::string data = argc > 1 ? argv[1] : "";
        if (data.empty())
            if (const char* path = std::getenv("DW4_TEST_DATA")) data = path;
        if (!data.empty() && std::filesystem::exists(data)) stages(data);
        else std::cout << "Map stage tests skipped (no game data: DW4_TEST_DATA)\n";
        std::cout << checks << " map marker checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Map marker test failed: " << error.what() << '\n';
        return 1;
    }
}
