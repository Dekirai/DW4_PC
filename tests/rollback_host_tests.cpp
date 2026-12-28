// The host's address keys, serial marks and the caches that use them
// (docs/ROLLBACK_D1.md). In every build: without rollback the counts stay 0 and
// the caches behave as they did with bare addresses and serials.
//
// Usage: dw4_rollback_host_tests [game data folder]
#include "address_key.hpp"
#include "interpolation.hpp"
#include "map_markers.hpp"
#include "online/presence.hpp"
#include "rollback_counts.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/math.hpp"
#include "dw4/engine/scene_graph.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <vector>

namespace {
using namespace dw4;
using namespace dw4::game;

int checks{};
void check(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
bool near(float a, float b) { return std::abs(a - b) < 1e-4f; }

// The counts are the process': every part leaves them as it found them.
struct CountsKept {
    RollbackCounts saved = rollback_counts();
    ~CountsKept() { rollback_counts() = saved; }
};

// Whether an object's bytes hold the address itself (what the root scan looks for).
template <class T> bool shows(const T& object, const void* address) {
    static_assert(sizeof(T) >= sizeof address);
    std::array<unsigned char, sizeof(T)> bytes;
    std::memcpy(bytes.data(), &object, sizeof(T));
    for (std::size_t i = 0; i + sizeof address <= bytes.size(); i += alignof(void*))
        if (std::memcmp(bytes.data() + i, &address, sizeof address) == 0) return true;
    return false;
}

void test_address_keys() {
    const std::array<int, 3> objects{};
    const AddressKey none, null(nullptr), a(&objects[0]), again(&objects[0]), b(&objects[1]);
    check(none.empty() && null.empty() && none == null, "no object: the empty key");
    check(!a.empty() && a != none, "an object's key is not empty");
    check(a == again && a.hash() == again.hash(), "one address, one key");
    check(a != b && (a < b) != (b < a), "two addresses, two keys in an order");
    check(std::hash<AddressKey>{}(a) == a.hash(), "the hash of the containers");
    check(!shows(a, &objects[0]) && !shows(b, &objects[1]), "a key never holds the address itself");
    std::unordered_set<AddressKey> set{a, b, again};
    check(set.size() == 2 && set.contains(AddressKey(&objects[1])) && !set.contains(AddressKey(&objects[2])), "keys in a hash set");
    std::map<std::pair<AddressKey, std::uint32_t>, int> map;
    map[{a, 1}] = 1;
    map[{a, 2}] = 2;
    map[{b, 1}] = 3;
    check(map.size() == 3 && map.at({again, 2}) == 2, "keys in a map, with a reference beside them");
}

void test_address_marks() {
    const std::array<int, 4> objects{};
    AddressMark mark;
    check(!mark && mark == nullptr, "no object: false");
    mark = &objects[2];
    check(mark && mark == &objects[2] && &objects[2] == mark && mark != &objects[1], "compared with a live pointer");
    check(!shows(mark, &objects[2]), "a mark never holds the address itself");
    // (The test drivers walk such tables, and their sums and first finds
    // depend on the order: it is the one of the bare pointers.)
    std::set<AddressMark> marks;
    std::set<const void*> bare;
    for (const int i : {2, 0, 3, 1}) marks.insert(&objects[std::size_t(i)]), bare.insert(&objects[std::size_t(i)]);
    check(std::equal(marks.begin(), marks.end(), bare.begin(), bare.end()), "in the order of the addresses");
    mark = nullptr;
    check(!mark, "taken back");
    std::vector<const void*> list(8, &objects[0]);
    release_list(list);
    check(list.empty() && list.capacity() == 0, "a released list keeps no memory");
}

void test_serial_marks() {
    const CountsKept kept;
    rollback_counts() = {};
    engine::Engine empty{MountedResources{}};
    check(stage_mark(empty) == SerialMark{} && movie_mark(0) == SerialMark{}, "nothing loaded: the empty mark");
    // Without rollback the counts stay 0: a mark compares like its serial.
    check(movie_mark(7) == movie_mark(7) && movie_mark(7) != movie_mark(8), "a serial and the next one");
    const auto before = movie_mark(7);
    const auto stage_before = stage_mark(empty);
    ++rollback_counts().movies;
    check(movie_mark(7) != before && stage_mark(empty) == stage_before, "an undone movie: the same serial is another movie");
    const auto movie_after = movie_mark(7);
    ++rollback_counts().loads;
    check(stage_mark(empty) != stage_before && movie_mark(7) == movie_after, "an undone load: the same serial is another load");
    const auto stage_after = stage_mark(empty);
    ++rollback_counts().restores;
    ++rollback_counts().packages;
    check(stage_mark(empty) == stage_after && movie_mark(7) == movie_after, "a restore that undid neither changes no mark");
}

engine::DrawItem item_at(const engine::Node* node, const engine::GeometryData* geometry, float x) {
    engine::DrawItem item;
    item.node = node;
    item.geometry = geometry;
    item.model = engine::translation(x, 0, 0);
    return item;
}

// One step from `before` to `after`, drawn halfway.
std::vector<engine::DrawItem> halfway(const std::vector<engine::DrawItem>& before, const std::vector<engine::DrawItem>& after) {
    engine::FrameCamera camera;
    engine::ShadowFrame shadow;
    MotionInterpolator interpolator;
    interpolator.capture(before, camera, shadow);
    interpolator.advance();
    interpolator.capture(after, camera, shadow);
    auto blended = after;
    interpolator.blend(blended, camera, shadow, 0.5f);
    return blended;
}

void test_interpolation() {
    engine::Node node, other_node;
    engine::GeometryData geometry, other_geometry;
    auto drawn = halfway({item_at(&node, &geometry, 0.0f)}, {item_at(&node, &geometry, 2.0f)});
    check(near(drawn[0].model(3, 0), 1.0f), "one item in both steps is blended");
    drawn = halfway({item_at(&node, &geometry, 0.0f)}, {item_at(&other_node, &geometry, 2.0f)});
    check(near(drawn[0].model(3, 0), 2.0f), "another node starts anew");
    drawn = halfway({item_at(&node, &geometry, 0.0f)}, {item_at(&node, &other_geometry, 2.0f)});
    check(near(drawn[0].model(3, 0), 2.0f), "a node with another geometry starts anew");
    drawn = halfway({item_at(&node, &geometry, 0.0f), item_at(&node, &geometry, 10.0f)},
                    {item_at(&node, &geometry, 2.0f), item_at(&node, &geometry, 14.0f)});
    check(near(drawn[0].model(3, 0), 1.0f) && near(drawn[1].model(3, 0), 12.0f), "two of one node blend in drawing order");
    // A geometry made again in place (a text line's new digits, an effect's
    // quads of every picture) has another serial and is still the same item:
    // the item's address counts, as with bare pointers.
    engine::FrameCamera camera;
    engine::ShadowFrame shadow;
    MotionInterpolator interpolator;
    interpolator.capture({item_at(&node, &geometry, 0.0f)}, camera, shadow);
    interpolator.advance();
    const auto serial = geometry.serial.value;
    geometry = engine::GeometryData{};
    check(geometry.serial.value != serial, "a geometry made again has a new serial");
    std::vector<engine::DrawItem> items{item_at(&node, &geometry, 2.0f)};
    interpolator.capture(items, camera, shadow);
    interpolator.blend(items, camera, shadow, 0.5f);
    check(near(items[0].model(3, 0), 1.0f), "a geometry made again in place goes on");
}

// With the game data: the markers read a stage's doors once per load.
void test_map_markers(const std::filesystem::path& data) {
    const CountsKept kept;
    rollback_counts() = {};
    engine::Engine engine(data);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_rollback_host_test_cards");
    engine::CardSetting none;
    none.mode = engine::CardSetting::Mode::none;
    engine.set_card_setting(0, none);
    engine.set_card_setting(1, none);
    engine.cheats().fast_loading = true;
    auto* sys = engine.get<engine::GameSystem>();
    sys->direct_start = true;
    sys->players[0].joined = true;
    sys->ninzu = 1;
    std::array<PadSample, 4> pads{};
    pads[0].connected = true;
    const auto* models = engine.get<engine::ModelCtrlManager>();
    const auto step = [&] {
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
    };
    engine.request_stage("stagml12");
    for (int i = 0; i < 2000; ++i) {
        step();
        if (!engine.loading() && engine.stage_active() && models->player(0)) break;
    }
    for (int i = 0; i < 240; ++i) step();
    check(engine.stage_name() == "stagml12" && models->player(0), "entered the lobby room");
    check(stage_mark(engine).serial != 0 && stage_mark(engine).undone == 0, "a loaded stage's mark");

    MapMarkers map;
    std::vector<MapMarker> markers;
    const auto exits = [&] {
        map.collect(engine, 0, {}, markers);
        check(!markers.empty(), "the map has its player");
        return std::count_if(markers.begin(), markers.end(), [](const MapMarker& m) { return m.kind == MapKind::Exit; });
    };
    const auto all = exits();
    // The doors come from the stage's mats. With the mats gone the markers can
    // tell whether the stage was read again.
    auto* mats = engine.get<engine::MatCtrlManager>();
    check(mats && !mats->mat_boxes().empty(), "the room has mats");
    mats->clear_stage(engine);
    check(exits() == all, "the same load is not read again");
    ++rollback_counts().restores;
    ++rollback_counts().packages;
    ++rollback_counts().movies;
    check(exits() == all, "nor after a restore that undid no load");
    ++rollback_counts().loads;
    const auto fewer = exits();
    check(fewer < all, "an undone load: the same stage and serial are read again");
    check(exits() == fewer, "once");
}
} // namespace

int main(int argc, char** argv) {
    try {
        test_address_keys();
        test_address_marks();
        test_serial_marks();
        test_interpolation();
        std::string data = argc > 1 ? argv[1] : "";
        if (data.empty())
            if (const char* path = std::getenv("DW4_TEST_DATA")) data = path;
        if (!data.empty() && std::filesystem::exists(data)) test_map_markers(data);
        else std::cout << "map marker part skipped (no game data: DW4_TEST_DATA)\n";
        std::cout << checks << " rollback host checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "rollback host test failed: " << error.what() << '\n';
        return 1;
    }
}
