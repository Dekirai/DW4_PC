// Ghost figures of the hub stages (docs/SEAMLESS.md 12, round 60): the
// figure's placement and facing, where its items go in a frame's draw list,
// the camera fade, and with the game data (argument 1) a form's figure end to
// end: loaded in the background, faded in, posed (idle, then running),
// drawn with its shadow proxy, faded near the camera without showing its
// inside, a form change and a jump faded over, the cap of nine; a member's
// gesture over its idle and back, and the towns' relaxed idle.
#include "gesture_pose.hpp"
#include "ghost_figures.hpp"
#include "lobby_looks.hpp"

#include "dw4/engine/scene_graph.hpp"
#include "dw4/resources.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace dw4::game;
using dw4::engine::DrawItem;
using dw4::engine::Mat4;
using dw4::engine::Vec3f;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
bool near(float a, float b, float tolerance = 1e-4f) { return std::abs(a - b) <= tolerance; }

void placement() {
    for (const float yaw : {0.0f, 0.5f, 1.5707963f, -2.0f, 3.0f}) {
        const Mat4 m = ghost_matrix({10, 20, 30}, yaw);
        // The sender takes its yaw as atan2 of the node's Z row (engine_adapter.cpp).
        check(near(std::atan2(m(2, 0), m(2, 2)), yaw), "the Z row gives back the yaw " + std::to_string(yaw));
        check(near(m(1, 1), 1) && near(m(0, 1), 0) && near(m(2, 1), 0), "upright");
        const float det = m(0, 0) * (m(1, 1) * m(2, 2) - m(1, 2) * m(2, 1)) - m(0, 1) * (m(1, 0) * m(2, 2) - m(1, 2) * m(2, 0)) +
                          m(0, 2) * (m(1, 0) * m(2, 1) - m(1, 1) * m(2, 0));
        check(near(det, 1), "a rotation (no mirror, no scale)");
        check(m(3, 0) == 10 && m(3, 1) == 20 && m(3, 2) == 30, "at the position");
    }
    // Facing +X at yaw pi/2: the model's forward (+Z) goes to world +X.
    const auto forward = dw4::engine::transform_point({0, 0, 1}, ghost_matrix({0, 0, 0}, std::numbers::pi_v<float> / 2));
    check(near(forward.x, 1) && near(forward.z, 0, 1e-4f), "yaw pi/2 faces +X");
    check(same_stage("stagML11", "stagml11") && !same_stage("stagml11", "stagml12") && !same_stage("stagml1", "stagml11"),
          "stage names compare without letter case");
}

DrawItem item(bool blended, bool layer_2d) {
    DrawItem i;
    i.state.blend_enabled = blended;
    if (layer_2d) i.state.projection = Mat4{};
    return i;
}

void insert_points() {
    // Opaque: 3D, 3D, 2D; blended: 3D, 2D (Engine::render's order).
    std::vector<DrawItem> items{item(false, false), item(false, false), item(false, true), item(true, false), item(true, true)};
    auto at = ghost_insert_points(items);
    check(at.opaque == 2 && at.blended == 4, "after the last opaque and the last blended 3D item");
    items = {item(false, false), item(false, true)};
    at = ghost_insert_points(items);
    check(at.opaque == 1 && at.blended == 2, "no blended item: the blended figures go last");
    items = {item(false, false), item(false, true), item(true, true)};
    at = ghost_insert_points(items);
    check(at.opaque == 1 && at.blended == 2, "only 2D blended items: before them");
    check(ghost_insert_points({}).opaque == 0 && ghost_insert_points({}).blended == 0, "an empty list");
}

void camera_fade() {
    const Vec3f eye{0, 50, 0};
    const Vec3f own{0, 10, 150};
    check(ghost_camera_alpha(eye, {80, 10, 60}, own, 10) == 1.0f, "away from the eye and the line of sight: no fade");
    check(near(ghost_camera_alpha(eye, {0, 45, 10}, own, 10), kCameraAlpha), "at the eye: faint");
    check(near(ghost_camera_alpha(eye, {0, 30, 75}, own, 10), kCameraAlpha), "between the eye and the own player: faint");
    check(ghost_camera_alpha(eye, {0, 5, 200}, own, 10) == 1.0f, "behind the own player: no fade");
    check(ghost_camera_alpha(eye, {30, 30, 75}, own, 10) == 1.0f, "beside the line of sight: no fade");
    const float edge = ghost_camera_alpha(eye, {0, 30 + 8.5f, 75}, own, 10);
    check(edge > kCameraAlpha && edge < 1.0f, "the line's edge fades part of the way");
    check(ghost_camera_alpha(eye, {0, 30, 75}, std::nullopt, 10) == 1.0f, "no own player: only the eye distance");
    check(near(ghost_camera_alpha(eye, {3, 12, 152}, own, 10), kCameraAlpha), "standing in the own player: faint");
    const float beside = ghost_camera_alpha(eye, {11, 12, 150}, own, 10);
    check(beside > kCameraAlpha && beside < 1.0f, "close beside it: part of the way");
    check(ghost_camera_alpha(eye, {2, 80, 150}, own, 10) == 1.0f, "another floor above: no fade");
}

// ---- with the game data
struct Clock {
    double now = 100.0;
};

std::vector<DrawItem> draw(GhostFigures& ghosts, const dw4::engine::FrameCamera& camera, double now, dw4::engine::ShadowFrame* shadow = nullptr,
                           std::size_t scene = 0) {
    std::vector<DrawItem> items(scene, item(false, false));
    ghosts.draw(items, shadow, camera, std::nullopt, now);
    return items;
}

void figures(const std::string& data) {
    const auto resources = dw4::MountedResources::open(data);
    GhostFigures ghosts;
    ghosts.set_resources(resources);
    Clock clock;
    GhostTarget agumon;
    agumon.key = 3;
    agumon.position = {100, 0, 50};
    agumon.yaw = 0.7f;
    agumon.species = 0;
    dw4::engine::FrameCamera camera;
    camera.view = dw4::engine::look_at({100, 80, 250}, {100, 10, 50}, {0, 1, 0});
    camera.projection = dw4::engine::perspective(0.8f, 4.0f / 3.0f, 1.0f, 4000.0f);
    // Loading runs in the background; until it is done the figure waits unseen.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (ghosts.loaded_forms() == 0 && std::chrono::steady_clock::now() < deadline) {
        ghosts.update({agumon}, std::nullopt, clock.now);
        check(draw(ghosts, camera, clock.now).empty() || ghosts.loaded_forms() == 1, "nothing drawn before the form is loaded");
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(ghosts.loaded_forms() == 1, "Agumon's package loaded");
    // Fade in over kFadeSeconds.
    ghosts.update({agumon}, std::nullopt, clock.now += 0.1);
    auto items = draw(ghosts, camera, clock.now);
    check(!items.empty() && ghosts.drawn() == 1, "the figure is drawn while it fades in");
    bool faded = false, depth_first = false;
    for (const auto& i : items) {
        faded |= i.state.blend_enabled && i.state.modulate && i.state.modulate->w < 0.5f;
        depth_first |= !i.state.color_write;
    }
    check(faded && depth_first, "fading in: the depth first, then the colour at a fraction");
    for (int k = 0; k < 6; ++k) ghosts.update({agumon}, std::nullopt, clock.now += 0.1);
    dw4::engine::ShadowFrame shadow;
    shadow.active = true;
    items = draw(ghosts, camera, clock.now, &shadow, 2);
    std::size_t skinned = 0, blended = 0;
    for (std::size_t k = 2; k < items.size(); ++k) {
        skinned += items[k].palette && items[k].palette->size() > 1 ? 1 : 0;
        blended += items[k].state.blend_enabled ? 1 : 0;
    }
    check(items.size() > 2 && skinned > 0 && blended == 0, "faded in: opaque skinned items after the scene's opaque ones");
    check(!shadow.casters.empty(), "its shadow proxy joins the shadow casters");
    check(ghosts.describe().size() == 1 && ghosts.describe()[0].find("clip=waitD") != std::string::npos, "standing: the wait clip (" +
                                                                                                         ghosts.describe()[0] + ")");
    // Running: from its speed (no clip sent), then the clip the member plays.
    agumon.speed = 120;
    ghosts.update({agumon}, std::nullopt, clock.now += 0.05);
    draw(ghosts, camera, clock.now);
    check(ghosts.describe()[0].find("clip=runD") != std::string::npos, "moving without a clip: the run clip (" + ghosts.describe()[0] + ")");
    agumon.clip = "waitS";
    ghosts.update({agumon}, std::nullopt, clock.now += 0.05);
    draw(ghosts, camera, clock.now);
    check(ghosts.describe()[0].find("clip=waitS") != std::string::npos, "the member's clip wins");
    agumon.clip = "noSuchClip";
    agumon.speed = 0;
    ghosts.update({agumon}, std::nullopt, clock.now += 0.05);
    draw(ghosts, camera, clock.now);
    check(ghosts.describe()[0].find("clip=waitD") != std::string::npos, "an unknown clip: the wait clip");
    // The camera right at the figure: it turns faint (eased), depth first.
    dw4::engine::FrameCamera close = camera;
    close.view = dw4::engine::look_at({100, 15, 62}, {100, 10, 0}, {0, 1, 0});
    for (int k = 0; k < 10; ++k) {
        ghosts.update({agumon}, std::nullopt, clock.now += 0.05);
        items = draw(ghosts, close, clock.now);
    }
    float least = 1;
    for (const auto& i : items)
        if (i.state.modulate) least = std::min(least, i.state.modulate->w);
    check(near(least, kCameraAlpha, 0.02f), "at the camera: faint (" + std::to_string(least) + ")");
    // A jump: the old figure fades out where it was, a new one in.
    agumon.segment = 1;
    agumon.position = {400, 0, 50};
    ghosts.update({agumon}, std::nullopt, clock.now += 0.1);
    auto lines = ghosts.describe();
    check(lines.size() == 2 && lines[0].find("leaving") != std::string::npos && lines[1].find("segment=1") != std::string::npos,
          "a jump fades over instead of gliding");
    for (int k = 0; k < 6; ++k) ghosts.update({agumon}, std::nullopt, clock.now += 0.1);
    check(ghosts.describe().size() == 1, "the old figure is gone after its fade");
    // Another form: a crossfade once Veemon's package is in.
    agumon.species = 1;
    for (int k = 0; k < 400 && ghosts.loaded_forms() < 2; ++k) {
        ghosts.update({agumon}, std::nullopt, clock.now += 0.01);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(ghosts.loaded_forms() == 2, "Veemon's package loaded");
    for (int k = 0; k < 6; ++k) ghosts.update({agumon}, std::nullopt, clock.now += 0.1);
    lines = ghosts.describe();
    check(lines.size() == 1 && lines[0].find("form=1") != std::string::npos, "the new form stands alone after the crossfade");
    // Leaving: fades out, then gone.
    ghosts.update({}, std::nullopt, clock.now += 0.1);
    check(ghosts.active() && ghosts.describe()[0].find("leaving") != std::string::npos, "a member that left fades out");
    // (Round I1a's integration, W19: a fading figure counts as shown, not as staying.)
    check(ghosts.shown() == 1 && ghosts.staying() == 0, "the fading figure is shown, not staying");
    for (int k = 0; k < 5; ++k) ghosts.update({}, std::nullopt, clock.now += 0.1);
    check(!ghosts.active(), "and is gone");
    // The cap: the nearest thirty of thirty-five (round I1a, 19.13).
    std::vector<GhostTarget> crowd;
    for (int k = 0; k < 35; ++k) {
        GhostTarget t;
        t.key = std::uint64_t(10 + k);
        t.species = 0;
        t.position = {float(k * 30), 0, 0};
        crowd.push_back(t);
    }
    ghosts.update(crowd, Vec3f{0, 0, 0}, clock.now += 0.1);
    lines = ghosts.describe();
    check(GhostFigures::kMaxFigures == 30 && lines.size() == GhostFigures::kMaxFigures, "at most thirty figures");
    for (const auto& line : lines)
        check(line.find("member=40") == std::string::npos && line.find("member=44") == std::string::npos, "the nearest ones");
    ghosts.clear();
    check(!ghosts.active(), "clear drops every figure at once");
}

// The weapon names of the network (the round 60 review): any package name
// was loaded and kept as a "weapon" (model packages too), and the maps grew
// with every name. Only weapon packages (w_*) load now, at most kMaxWeapons
// are kept, and the one a figure holds stays.
void weapons(const std::string& data) {
    const auto resources = dw4::MountedResources::open(data);
    GhostFigures ghosts;
    ghosts.set_resources(resources);
    Clock clock;
    dw4::engine::FrameCamera camera;
    camera.view = dw4::engine::look_at({100, 80, 250}, {100, 10, 50}, {0, 1, 0});
    camera.projection = dw4::engine::perspective(0.8f, 4.0f / 3.0f, 1.0f, 4000.0f);
    for (const char* name : {"p_agumon", "stagml11", "", "w_", "W_sword01", "w_sword01.igb", "w_../p_agumon"}) ghosts.preload(0, name);
    check(ghosts.weapon_packages() == 0 && ghosts.requested_packages() == 1, "only the form is asked for: no package that is not a weapon");
    GhostTarget agumon;
    agumon.key = 3;
    agumon.position = {100, 0, 50};
    agumon.species = 0;
    agumon.weapon = "p_agumon"; // (a model package as the weapon: none drawn)
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (ghosts.loaded_forms() == 0 && std::chrono::steady_clock::now() < deadline) {
        ghosts.update({agumon}, std::nullopt, clock.now += 0.01);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    for (int k = 0; k < 6; ++k) ghosts.update({agumon}, std::nullopt, clock.now += 0.1);
    const auto bare = draw(ghosts, camera, clock.now).size();
    check(bare > 0 && ghosts.weapon_packages() == 0, "a figure without a weapon package");
    // Its sword: loaded in the background, then drawn with the figure.
    agumon.weapon = "w_sword01";
    std::size_t armed = 0;
    while (armed <= bare && std::chrono::steady_clock::now() < deadline) {
        ghosts.update({agumon}, std::nullopt, clock.now += 0.01);
        armed = draw(ghosts, camera, clock.now).size();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(armed > bare && ghosts.weapon_packages() == 1, "the sword's parts are drawn (" + std::to_string(bare) + " -> " + std::to_string(armed) + ")");
    // A flood of other names (a member that sends a new one every packet):
    // the packages kept stay bounded, the sword in use stays.
    std::size_t most = 0, most_requested = 0;
    for (int k = 0; k < 200; ++k) {
        ghosts.preload(1, "w_flood" + std::to_string(k));
        ghosts.update({agumon}, std::nullopt, clock.now += 0.01);
        most = std::max(most, ghosts.weapon_packages());
        most_requested = std::max(most_requested, ghosts.requested_packages());
    }
    check(most <= GhostFigures::kMaxWeapons && most_requested <= GhostFigures::kMaxWeapons + 2,
          "at most kMaxWeapons weapon packages (" + std::to_string(most) + ", " + std::to_string(most_requested) + " packages asked for)");
    check(draw(ghosts, camera, clock.now).size() == armed, "the sword a figure holds is never dropped");
}
// ---- gestures and the towns' idle

constexpr double kPicture = 1001.0 / 60000.0;

dw4::engine::FrameCamera watching() {
    dw4::engine::FrameCamera camera;
    camera.view = dw4::engine::look_at({100, 80, 250}, {100, 10, 50}, {0, 1, 0});
    camera.projection = dw4::engine::perspective(0.8f, 4.0f / 3.0f, 1.0f, 4000.0f);
    return camera;
}

GhostTarget standing(int species) {
    GhostTarget t;
    t.key = 3;
    t.position = {100, 0, 50};
    t.species = species;
    t.clip = "waitD";
    return t;
}

// The form's package read and parsed: from here on a figure depends on the
// given times alone.
GestureForm* load(GhostFigures& ghosts, const dw4::MountedResources& resources, int species) {
    ghosts.set_resources(resources);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (!ghosts.gesture_form(species) && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    return ghosts.gesture_form(species);
}

// The figure's picture at `now`: the bone matrices its mesh is skinned with.
std::vector<Mat4> picture(GhostFigures& ghosts, const GhostTarget& target, double now) {
    ghosts.update({target}, std::nullopt, now);
    std::vector<Mat4> bones;
    for (const auto& i : draw(ghosts, watching(), now))
        if (i.palette && i.palette->size() > 1) bones.insert(bones.end(), i.palette->begin(), i.palette->end());
    return bones;
}
// The largest difference of two pictures' matrices (turns: up to 2, places: in units).
float difference(const std::vector<Mat4>& a, const std::vector<Mat4>& b) {
    if (a.size() != b.size() || a.empty()) return std::numeric_limits<float>::infinity();
    float most = 0;
    for (std::size_t k = 0; k < a.size(); ++k)
        for (std::size_t i = 0; i < 16; ++i) most = std::max(most, std::abs(a[k].m[i] - b[k].m[i]));
    return most;
}
bool says(const GhostFigures& ghosts, const std::string& text) {
    const auto lines = ghosts.describe();
    return lines.size() == 1 && lines[0].find(text) != std::string::npos;
}

void shared_package(const dw4::MountedResources& resources) {
    // The gestures' clips first, then the figure.
    GhostFigures first;
    check(!first.gesture_form(0), "no resources yet: no clips");
    auto* form = load(first, resources, 0);
    check(form && form->valid() && form->species() == 0, "Agumon's clips for gestures");
    first.update({standing(0)}, std::nullopt, 1.0);
    check(first.loaded_forms() == 1 && first.requested_packages() == 1, "the figure takes the same package: one request");
    check(first.gesture_form(0) == form, "and they are kept");
    check(!first.gesture_form(-1) && first.gesture_form(16) == form && first.requested_packages() == 1,
          "a missing extra pack uses its driver's gestures without an extra request");
    first.set_extra([](auto&&...) {});
    check(!first.gesture_form(16) && first.gesture_form(0) == form, "the loaded extra pack takes over only its own gestures");
    // The figure first, then the clips.
    GhostFigures second;
    second.set_resources(resources);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    for (double now = 1.0; second.loaded_forms() == 0 && std::chrono::steady_clock::now() < deadline; now += 0.01) {
        second.update({standing(0)}, std::nullopt, now);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    check(second.loaded_forms() == 1 && second.gesture_form(0) && second.requested_packages() == 1, "the other way round: there at once, one request");
}

void gestures(const dw4::MountedResources& resources) {
    // Three times the same member: one only stands, one shows the gesture
    // from its start, one comes to it in the middle.
    GhostFigures still, early, late;
    for (auto* g : {&still, &early, &late}) check(load(*g, resources, 0) != nullptr, "Agumon's package loaded");
    GhostTarget a = standing(0), b = a, c = a;
    double now = 100.0;
    std::vector<Mat4> of_still, of_early, of_late, before;
    const auto pass = [&] {
        now += kPicture;
        before = of_early;
        of_still = picture(still, a, now);
        of_early = picture(early, b, now);
        of_late = picture(late, c, now);
    };
    const auto show = [](GhostTarget& t, int gesture, double frame, double up = -1) {
        t.gesture = gesture;
        t.gesture_frame = frame;
        t.gesture_up = up;
        t.clip = gesture ? "" : "waitD"; // (as PresenceTracks gives it)
    };
    for (int k = 0; k < 30; ++k) pass();
    check(difference(of_early, of_still) == 0 && difference(of_late, of_still) == 0, "all three stand alike");
    // Wave (2).
    for (int k = 0; k <= 70; ++k) {
        show(b, 2, k);
        if (k >= 60) show(c, 2, k);
        pass();
        if (k == 40) {
            check(difference(of_early, of_still) > 0.1f, "the gesture shows (" + std::to_string(difference(of_early, of_still)) + ")");
            check(says(early, "gesture=2 frame=40") && says(early, "clip=waitD"), "over its idle, which goes on");
        }
        if (k == 60) check(difference(of_late, of_still) < 1e-3f, "one that comes in its middle starts from the idle");
        if (k == 70) check(difference(of_late, of_early) < 1e-2f, "and shows the same picture after its blend");
    }
    // Its end: from the last picture back to the idle.
    show(b, 0, 0);
    show(c, 0, 0);
    pass();
    check(difference(of_early, before) < 0.05f, "the way back starts at the last picture (" + std::to_string(difference(of_early, before)) + ")");
    for (int k = 0; k < 5; ++k) pass();
    check(difference(of_early, of_still) > 0.02f, "half way back");
    for (int k = 0; k < kGestureEndBlend; ++k) pass();
    check(difference(of_early, of_still) == 0 && difference(of_late, of_still) == 0, "then the idle, as if nothing had been");
    check(!says(early, "gesture="), "no gesture left");
    // Walking off: a shorter way.
    for (int k = 0; k <= 40; ++k) {
        show(b, 2, k);
        pass();
    }
    show(b, 0, 0);
    a.clip = b.clip = "runD";
    a.speed = b.speed = 120;
    for (int k = 0; k < 3; ++k) pass();
    check(difference(of_early, of_still) > 0.02f, "a blend into the walk");
    for (int k = 0; k < kGestureWalkBlend; ++k) pass();
    check(difference(of_early, of_still) == 0, "the walk after its frames");
    a = b = standing(0);
    for (int k = 0; k < 20; ++k) pass();
    // One whose member never says it is over ends by itself.
    for (int k = 100; k < 320; ++k) {
        show(b, 2, k);
        pass();
        if (k == 120) check(difference(of_early, of_still) > 0.02f, "still waving");
    }
    check(difference(of_early, of_still) == 0 && !says(early, "gesture="), "over by itself: the idle");
    // The same again: its age falls back.
    show(b, 2, 0);
    pass();
    check(says(early, "gesture=2 frame=0"), "a second start of the same gesture");
    for (int k = 1; k <= 100; ++k) {
        show(b, 2, k <= 50 ? k : k - 51);
        pass();
    }
    check(says(early, "gesture=2 frame=49") && difference(of_early, of_still) > 0.1f, "and a third, while the second still runs");
    show(b, 0, 0);
    for (int k = 0; k < 20; ++k) pass();
    // Help! (8) stays and gets up; Dance (3) has no get-up: it blends back at once.
    for (const int id : {8, 3}) {
        for (int k = 0; k < 20; ++k) {
            show(b, id, 200 + k);
            pass();
        }
        check(difference(of_early, of_still) > 0.1f, "it stays");
        for (int k = 0; k < 150; ++k) {
            show(b, id, 220, k);
            pass();
            if (k == 5) check(says(early, " up=5") == (id == 8), "getting up only where there is a way");
            if (k == 20 && id == 3) check(difference(of_early, of_still) == 0, "without one the idle, after the blend");
        }
        check(difference(of_early, of_still) == 0, "up again: the idle");
        show(b, 0, 0);
        pass();
    }
    // A number this version does not know: the member stands.
    for (int k = 0; k < 20; ++k) {
        show(b, 77, k);
        pass();
        check(difference(of_early, of_still) == 0, "an unknown gesture shows nothing");
    }
    // A member that leaves meanwhile fades out in its gesture, then is gone.
    for (int k = 0; k < 20; ++k) {
        show(b, 2, k);
        pass();
    }
    for (int k = 0; k < 30; ++k) {
        early.update({}, std::nullopt, now += kPicture);
        draw(early, watching(), now);
    }
    check(!early.active(), "gone after its fade");
}

void hidden_weapon(const dw4::MountedResources& resources) {
    GhostFigures ghosts;
    check(load(ghosts, resources, 0) != nullptr, "Agumon's package loaded");
    double now = 100.0;
    auto t = standing(0);
    struct Count {
        std::size_t items{}, casters{};
        bool operator==(const Count&) const = default;
    };
    const auto count = [&](int passes) {
        Count n;
        for (int k = 0; k < passes; ++k) {
            now += kPicture;
            if (t.gesture) t.gesture_frame += 1;
            ghosts.update({t}, std::nullopt, now);
            dw4::engine::ShadowFrame shadow;
            shadow.active = true;
            n.items = draw(ghosts, watching(), now, &shadow).size();
            n.casters = shadow.casters.size();
        }
        return n;
    };
    const auto bare = count(40);
    t.weapon = "w_sword01";
    auto armed = bare;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (armed.items == bare.items && std::chrono::steady_clock::now() < deadline) {
        armed = count(1);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    check(armed.items > bare.items, "the sword is drawn");
    const auto show = [&](int gesture) {
        t.gesture = gesture;
        t.gesture_frame = 0;
        t.clip = gesture ? "" : "waitD";
    };
    show(2);
    check(find_gesture(2)->weapon_hidden && count(10) == bare, "Wave: no sword, none in its shadow either");
    show(1);
    check(!find_gesture(1)->weapon_hidden && count(10) == armed, "Victory: with the sword");
    show(2);
    count(5);
    show(0);
    check(count(1) == armed, "the sword is back with the gesture's end");
}

void relaxed_idle(const dw4::MountedResources& resources) {
    GhostFigures plain, town;
    for (auto* g : {&plain, &town}) check(load(*g, resources, 0) != nullptr, "Agumon's package loaded");
    town.set_relaxed(true);
    double now = 100.0;
    auto t = standing(0);
    std::vector<Mat4> of_plain, of_town;
    const auto pass = [&](int passes) {
        for (int k = 0; k < passes; ++k) {
            now += kPicture;
            of_plain = picture(plain, t, now);
            of_town = picture(town, t, now);
        }
    };
    pass(2); // (the first one only begins the fade in)
    check(town.drawn() == 1 && difference(of_town, of_plain) == 0, "the figure shows at once, as elsewhere until the towns' package is in");
    check(town.requested_packages() == 2 && plain.requested_packages() == 1, "one package more, only in a town");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (!says(town, " town") && std::chrono::steady_clock::now() < deadline) {
        pass(1);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    check(says(town, " town") && says(town, "clip=waitD"), "then the idle of the towns' model");
    pass(20);
    check(difference(of_town, of_plain) > 0.1f, "another stand than the battle stance (" + std::to_string(difference(of_town, of_plain)) + ")");
    // A gesture lies on it as on any idle, and goes back to it.
    t.gesture = 2;
    t.clip.clear();
    for (int k = 0; k < 40; ++k) {
        t.gesture_frame = k;
        pass(1);
    }
    check(says(town, " town") && says(town, "gesture=2"), "a gesture over the towns' idle");
    t = standing(0);
    pass(20);
    check(says(town, " town") && difference(of_town, of_plain) > 0.1f, "and back to it");
    t.clip = "runD";
    t.speed = 120;
    pass(20);
    check(says(town, " town") && says(town, "clip=runD"), "the towns' run");
    // Any other clip is the p_ package's: the same as elsewhere, once the blend into it is through.
    t.clip = "guardD";
    t.speed = 0;
    pass(20);
    check(!says(town, " town") && difference(of_town, of_plain) < 1e-3f, "a clip the towns' model has not: as elsewhere");
    town.set_relaxed(false);
    t.clip = "waitD";
    pass(20);
    check(!says(town, " town") && difference(of_town, of_plain) < 1e-3f, "off: the battle stance");
}

// Packages that cannot be read: the towns' one leaves the figure as it is
// elsewhere, the form's own one leaves no figure and no gestures; neither is
// asked for again.
void broken_packages(dw4::MountedResources resources) {
    const auto folder = std::filesystem::temp_directory_path() /
                        ("dw4_ghosts_tests_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Remove {
        const std::filesystem::path& folder;
        ~Remove() {
            std::error_code ignored;
            std::filesystem::remove_all(folder, ignored);
        }
    } remove{folder};
    std::filesystem::create_directories(folder / "_common");
    for (const char* name : {"m_agumon.igb", "p_vmon.igb"}) std::ofstream(folder / "_common" / name, std::ios::binary) << "not a package";
    GhostFigures plain, town;
    check(load(plain, resources, 0) != nullptr, "Agumon's package loaded");
    resources.set_overrides({folder});
    check(load(town, resources, 0) != nullptr, "Agumon's package loaded");
    town.set_relaxed(true);
    double now = 100.0;
    const auto t = standing(0);
    for (int k = 0; k < 100; ++k) {
        now += kPicture;
        const auto elsewhere = picture(plain, t, now), here = picture(town, t, now);
        if (k > 0) // (the first pass only begins the fade in)
            check(difference(here, elsewhere) == 0 && !says(town, " town"), "no towns' package: the battle stance, all the time");
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    check(town.requested_packages() == 2, "asked for once");
    auto veemon = standing(1);
    for (int k = 0; k < 100; ++k) {
        now += kPicture;
        town.update({veemon}, std::nullopt, now);
        draw(town, watching(), now);
        check(!town.gesture_form(1), "no clips for gestures");
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    check(town.loaded_forms() == 1 && town.drawn() == 0 && town.requested_packages() == 3, "no figure, asked for once");
}
void lobby_looks() {
    using namespace online::look;
    LobbyLooks looks;
    check(town("stagML02") && town("stagml11") && town("stagML14") && !town("stagIS08") && !town("stagML15"), "town floor stages");
    const auto ring = [](auto) { return 0x52u; };
    const auto path = [](auto) { return 0x92u; };
    const auto plain = [](auto) { return 1u; };
    const Vec3f p{0, 0, 0};
    std::vector<LobbyLooks::Figure> figures;
    for (std::uint32_t n = 2; n <= 35; ++n) figures.push_back({n, {float(n), 0, 0}});
    check(!looks.draw("stagIS08", 1, p, figures, {}, ring, true, false, 1), "no floor behind the menus");
    check(!looks.draw("stagML02", 1, p, figures, {}, plain, true, false, 1), "no floor for R alone");
    const auto one = looks.draw("stagML02", 1, p, figures, {}, ring, false, false, 2);
    check(one && !one->state.depth_write && one->state.depth_test && one->state.blend_enabled && one->geometry->streamed, "a single depth-tested ring");
    const auto size = one->geometry->positions.size();
    const std::array<LobbyLooks::Figure, 2> party{{{1, p}, {2, {5, 0, 0}}}};
    for (const auto* stage : {"stag0101", "DNG101B1"}) {
        const auto all = looks.draw(stage, 1, p, party, {}, ring, true, false, 2);
        check(all && all->geometry->positions.size() == 2 * size, "field and dungeon show the local party once");
        const auto mine = looks.draw(stage, 1, p, party, {}, ring, false, true, 2);
        check(mine && mine->geometry->positions.size() == size, "my ring remains when other looks are off");
    }
    // StreamPack skips the upload if the same geometry still has the same serial.
    // Moving the player leaves the vertex count unchanged.
    const auto ring_serial = one->geometry->serial.value;
    const auto moved = looks.draw("stagML02", 1, Vec3f{45, 0, 0}, figures, {}, ring, false, false, 2.1);
    check(moved && moved->geometry->positions.size() == size && size > 0 && moved->geometry->positions.front().x > 39 &&
          moved->geometry->serial.value != ring_serial, "the ring's new position reaches the renderer");
    check(size && one->geometry->colors.size() == size && (one->geometry->colors[0] & 0xFFFFFF) == 0xA8C060, "Jade in RGBA memory order");
    check(looks.draw("stagML02", 1, p, figures, {}, ring, true, false, 3)->geometry->positions.size() == size * 31, "own and thirty guests");
    check(looks.draw("stagML02", 1, p, figures, {}, ring, true, true, 4)->geometry->positions.size() == size * 11, "own and ten on handheld");
    auto trail = [&](double now, float x, std::string_view stage = "stagML02") {
        return looks.draw(stage, 1, Vec3f{x, 0, 0}, {}, {}, path, true, false, now)->geometry->positions.size();
    };
    check(trail(5, 0) == 4 && trail(5.2, 3) == 8 && trail(5.4, 80) == 4 && trail(5.6, 82, "stagML11") == 4 && trail(7, 85, "stagML11") == 4,
          "one second, no line after warp or stage change");
    const auto arrival = [](auto) { return 0x12u; };
    const std::vector<std::uint32_t> ids{2, 3, 4, 5};
    check(!looks.draw("stagML02", 1, p, {}, ids, arrival, true, false, 10), "wait for the actual figure");
    (void)looks.draw("stagML02", 1, p, figures, {}, arrival, true, false, 11);
    auto active = looks.draw("stagML02", 1, p, figures, {}, arrival, true, false, 11.5);
    check(active && active->geometry->positions.size() == 3 * 18 * 4, "only three arrivals together");
    check(!looks.draw("stagML02", 1, p, figures, {}, arrival, true, false, 13), "no replay");
    (void)looks.draw("stagML02", 1, p, {}, ids, arrival, true, false, 14);
    (void)looks.draw("stagML02", 1, p, figures, {}, arrival, true, false, 17.1);
    check(!looks.draw("stagML02", 1, p, figures, {}, arrival, true, false, 17.5), "the three-second wait is bounded");
}

void staff_lobby_looks() {
    using namespace online::look;
    LobbyLooks looks;
    const Vec3f p{};
    const auto solar = [](auto) { return 0xFEu; };   // Crown, Solar, Solar Orbit
    const auto storm = [](auto) { return 0x1C00u; }; // Wings, Arc, Storm Wake
    const auto bloom = [](auto) { return 0x1452u; }; // Comet, Jade, Data Bloom
    const auto mesh_size = [](const std::optional<DrawItem>& item) {
        check(item && item->geometry && item->geometry->streamed && item->state.depth_test &&
              !item->state.depth_write && item->state.blend_enabled, "the effect is a single blended, depth-tested mesh");
        const auto& mesh = *item->geometry;
        const auto n = mesh.positions.size();
        check(n && mesh.colors.size() == n && mesh.indices.size() == n / 4 * 6 &&
              std::all_of(mesh.indices.begin(), mesh.indices.end(), [n](auto i) { return i < n; }), "all quads reference live vertices");
        check(std::all_of(mesh.positions.begin(), mesh.positions.end(), [](const auto& v) {
            return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
        }), "no invalid vertices in the effects");
        return n;
    };
    const auto first = looks.draw("stagML11", 1, p, {}, {}, solar, false, false, 1);
    const auto corona = mesh_size(first);
    const auto x = first->geometry->positions.front().x;
    const auto next = looks.draw("stagML11", 1, p, {}, {}, solar, false, false, 1.3);
    check(mesh_size(next) == corona && !near(x, next->geometry->positions.front().x), "the orbit moves around a stationary player");
    check(mesh_size(looks.draw("stag0101", 1, p, {}, {}, storm, true, false, 2)) > 0, "Storm Wake reaches the field");
    check(mesh_size(looks.draw("stag0101", 1, p, {}, {}, bloom, true, false, 2.1)) > 0, "Data Bloom reaches the field");
    check(mesh_size(looks.draw("dng101b1", 1, p, {}, {}, storm, true, false, 2.2)) > 0, "Storm Wake reaches the dungeon");
    const auto wake = [&](float distance, double now) {
        return mesh_size(looks.draw("stagML11", 1, Vec3f{distance, 0, 0}, {}, {}, storm, false, false, now));
    };
    const auto idle = wake(0, 3);
    check(idle != corona && wake(3, 3.1) > idle && wake(100, 3.2) == idle && wake(102, 3.3) > idle && wake(102, 4.4) == idle,
          "Storm Wake trails movement, cuts at a warp and fades back to the two idle bolts");
    check(wake(104, 4.5) > idle, "the wake resumes");
    const auto trail = [](auto) { return 0x92u; };
    check(mesh_size(looks.draw("stagML11", 1, Vec3f{105, 0, 0}, {}, {}, trail, true, false, 4.6)) == 4, "switching to Trail starts a clean path");

    const std::vector<std::uint32_t> arrived{2};
    const std::vector<LobbyLooks::Figure> figures{{2, p}}, moved{{2, {40, 0, 0}}};
    const auto entrance_size = [&](std::uint32_t bits) {
        looks.clear();
        const auto chosen = [bits](auto id) { return id == 2 ? bits : 0u; };
        check(!looks.draw("stagML02", 1, p, figures, {}, chosen, true, false, 6), "a style alone never starts an arrival");
        (void)looks.draw("stagML02", 1, p, figures, arrived, chosen, true, false, 7);
        const auto active = looks.draw("stagML02", 1, p, moved, {}, chosen, true, false, 7.5);
        const auto n = mesh_size(active);
        check(std::all_of(active->geometry->positions.begin(), active->geometry->positions.end(),
                          [](const Vec3f& v) { return std::abs(v.x) < 11; }), "an arrival stays at the landing point");
        check(!looks.draw("stagML02", 1, p, figures, {}, chosen, true, false, 8.5), "the arrival ends");
        (void)looks.draw("stagML02", 1, p, figures, arrived, chosen, true, false, 9);
        check(!looks.draw("stagML02", 1, p, figures, {}, chosen, false, false, 9.2) &&
              !looks.draw("stagML02", 1, p, figures, {}, chosen, true, false, 9.5), "hiding another member cancels their arrival");
        return n;
    };
    const auto normal = entrance_size(0x12u);
    check(entrance_size(0x2012u) == normal, "the original entrance works with and without a variant");
    const auto burst = entrance_size(0x403Eu), gate = entrance_size(0x6C00u);
    check(burst > normal && gate > normal && burst != gate, "Sunburst and Thunder Gate have distinct geometry");
}
} // namespace

int main(int argc, char** argv) {
    try {
        lobby_looks();
        staff_lobby_looks();
        placement();
        insert_points();
        camera_fade();
        if (argc > 1 && argv[1] && *argv[1]) {
            figures(argv[1]);
            weapons(argv[1]);
            const auto resources = dw4::MountedResources::open(argv[1]);
            shared_package(resources);
            gestures(resources);
            hidden_weapon(resources);
            relaxed_idle(resources);
            broken_packages(resources);
        } else {
            std::cout << "(no game data: the figure checks are skipped)\n";
        }
        std::cout << checks << " ghost figure checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Ghost figure test failure: " << error.what() << '\n';
        return 1;
    }
}
