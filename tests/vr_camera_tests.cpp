// Synthetic tracking only. No headset, runtime, renderer or game data.
#include "vr_camera.hpp"
#include "vr_performance.hpp"
#include "vr_controls.hpp"
#include "vr_wrist.hpp"
#include "vr_pose.hpp"
#include <limits>

#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>

namespace {
using namespace dw4::engine;
using namespace dw4::game;

int checks{};
void check(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

bool near_point(Vec3f a, Vec3f b) { return length(a - b) < .0001f; }

Mat4 pose(const FrameCamera& camera) {
    Mat4 result;
    check(invert(camera.view, result), "camera view is invertible");
    return result;
}

Mat4 angle(Vec3f axis, float degrees) {
    const float h = degrees * std::numbers::pi_v<float> / 360.f;
    return quaternion_matrix(axis.x * std::sin(h), axis.y * std::sin(h), axis.z * std::sin(h), std::cos(h));
}

void test_peer_tracking() {
    VrCamera camera;
    VrTracking raw;
    raw.head = angle({0, 1, 0}, -75) * translation(-2.2f, 1.62f, 7.f);
    camera.center(FrameCamera{}, raw, 9);
    const auto body = angle({0, 1, 0}, 180) * translation(200, 21, -28);
    const auto neutral = camera.world_pose(raw.head, vr_facing(translation(23, 45, 70), body), 1);
    check(near_point(transform_point({0, 0, -1}, neutral), {0, 0, -1}), "no room origin or height sent");
    for (float yaw : {-55.f, 55.f}) {
        const auto turn = angle({0, 1, 0}, yaw);
        const auto relative = camera.world_pose(raw.head, vr_facing(turn, body), 1);
        check(near_point(transform_point({0, 0, -1}, relative), transform_point({0, 0, -1}, turn)), "heading relative to body");
    }

    VrPose p;
    p.mask = 7;
    p.pose[0] = neutral;
    p.pose[1] = angle({0, 0, 1}, -38) * translation(-.231f, -.072f, -.355f);
    p.pose[2] = angle({1, 0, 0}, 149) * translation(.891f, .140f, -.123f);
    for (auto axis : {Vec3f{1, 0, 0}, Vec3f{0, 1, 0}, Vec3f{0, 0, 1}, normalize(Vec3f{1, -3, 5})}) {
        for (float degrees : {-180.f, -166.f, -10.f, 72.f, 125.f, 180.f}) {
            p.pose[0] = angle(axis, degrees);
            auto packet = encode_vr_pose(p);
            auto decoded = decode_vr_pose(packet);
            check(packet.size() == 37 && decoded && decoded->mask == 7, "three devices round trip");
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 16; ++j)
                    check(std::abs(decoded->pose[i].m[j] - p.pose[i].m[j]) < .017f, "rotation and signed millimetres");
        }
    }
    const auto good = encode_vr_pose(p);
    auto bad = good;
    bad.pop_back();
    check(!decode_vr_pose(bad), "truncated pose");
    for (auto mask : {0, 1, 2, 8, 255}) {
        bad = good;
        bad[0] = std::uint8_t(mask);
        check(!decode_vr_pose(bad), "invalid mask or hidden device");
    }
    bad = good;
    bad[1] = 9;
    bad[2] = 7;
    check(!decode_vr_pose(bad), "1801 mm out of range");
    bad = good;
    for (int i = 7; i < 13; i += 2) { bad[i] = 255; bad[i+1] = 127; }
    check(!decode_vr_pose(bad), "invalid orientation");
    p.pose[0](3, 0) = std::numeric_limits<float>::quiet_NaN();
    check(encode_vr_pose(p) == encode_vr_pose({}), "nonfinite sample withdraws tracking");

    VrPoseTrack track;
    check(!track.sample(1), "tracking absent until first pose");
    p.pose[0] = angle({0, 1, 0}, 170);
    track.push(p, 1);
    p.pose[0] = angle({0, 1, 0}, -170) * translation(.2f, 0, 0);
    track.push(p, 1.05);
    track.push(p, 1.05);
    auto half = track.sample(1.09);
    check(half && near_point(transform_point({0, 0, -1}, half->pose[0]), {.1f, 0, 1}), "short rotation across 180 degrees");
    p.mask = 5;
    track.push(p, 1.10);
    check(track.sample(1.10) && track.sample(1.10)->mask == 5, "lost left grip is not interpolated");
    check(!track.sample(1.56), "no frozen pose after disconnect");
    track.push(p, 2);
    track.push({}, 2.01);
    check(!track.sample(2.01), "immediate return to animation");
}

void test_runtime_matrices() {
    const float raw[3][4]{{0, 0, 1, 2}, {0, 1, 0, 3}, {-1, 0, 0, 4}};
    const auto head = vr_matrix(raw);
    check(head(3, 3) == 1 && near_point(transform_point({0, 0, -1}, head), {1, 3, 4}), "3x4 pose maps -Z into -X");
    const float projection[4][4]{{1, 0, .1f, 0}, {0, 2, -.2f, 0}, {0, 0, -1, -.4f}, {0, 0, -1, 0}};
    const auto p = vr_matrix(projection);
    check(p(2, 0) == .1f && p(2, 1) == -.2f && p(3, 2) == -.4f && p(2, 3) == -1 && p(3, 3) == 0,
          "4x4 projection preserves asymmetry and depth");
}

void test_orbit() {
    VrCamera camera;
    VrTracking tracked;
    const FrameCamera base{look_at({10, 15, -8}, {11, 14, -8}, {0, 1, 0}), perspective(1, 1.4f, .2f, 4000)};
    tracked.head = angle({0, 1, 0}, 90) * translation(4, 1.65f, -2);
    const auto first = camera.center(base, tracked, 10);
    const auto initial = pose(first);
    check(first.projection.m == base.projection.m, "monitor keeps its own projection");
    check(near_point(transform_point({}, initial), {10, 15, -8}), "follow arm elevation survives recenter");
    check(near_point(transform_point({0, 0, -1}, initial), {11, 15, -8}), "follow heading without artificial pitch");
    tracked.head = angle({0, 1, 0}, 180) * translation(3.5f, 1.85f, -2.25f);
    const auto moved = pose(camera.center(base, tracked, 10));
    check(near_point(transform_point({}, moved), {15, 17, -5.5f}), "room motion follows calibrated heading, independent of head turn");
    check(near_point(transform_point({0, 0, -1}, moved), {15, 17, -6.5f}), "relative yaw added once");

    camera.recenter();
    tracked.head = angle({0, 1, 0}, -20) * translation(-2, .8f, 1);
    const auto reset = pose(camera.center(base, tracked, 10));
    check(near_point(transform_point({0, 0, -1}, reset), {11, 15, -8}), "deferred recenter uses the next XYZ and yaw");
    const auto turned = pose(camera.center({}, tracked, 10));
    check(near_point(transform_point({0, 0, -1}, turned), {0, 0, -1}), "moving the follow camera keeps the same tracking origin");
}

void test_tilt() {
    VrCamera camera;
    VrTracking tracked;
    const auto tilt = angle({0, 0, 1}, -21) * angle({1, 0, 0}, 32);
    tracked.head = tilt * angle({0, 1, 0}, 52) * translation(3, 1, 2);
    const auto actual = pose(camera.center({}, tracked, 1));
    check(near_point(transform_point({0, 0, -1}, actual), transform_point({0, 0, -1}, tilt)), "physical pitch survives recenter");
    check(near_point(transform_point({1, 0, 0}, actual), transform_point({1, 0, 0}, tilt)), "physical roll survives recenter");
    tracked.head = angle({1, 0, 0}, 90) * angle({0, 1, 0}, -35);
    camera.recenter();
    const auto vertical = pose(camera.center({}, tracked, 1));
    check(near_point(transform_point({0, 0, -1}, vertical), {0, 1, 0}), "vertical recenter keeps a well-defined basis");
}

void test_hands() {
    VrCamera camera;
    VrTracking tracked;
    const auto anchor = translation(0, 7, 0);
    const auto north = angle({0, 1, 0}, 90);
    tracked.head = north * translation(3, 1, 2);
    camera.center({}, tracked, 8);
    const auto hand = translation(.25f, -.3f, -.5f) * tracked.head;
    const auto world = camera.world_pose(hand, anchor, 8);
    check(near_point(transform_point({}, world), {2, 4.6f, -4}), "hand shares seated origin and scale");
    tracked.head = angle({0, 1, 0}, -60) * tracked.head;
    check(std::abs(camera.heading(tracked.head) + std::numbers::pi_v<float> / 3) < .0001f, "head-relative walk angle");
    check(near_point(transform_point({}, camera.world_pose(hand, anchor, 8)), {2, 4.6f, -4}), "turning head leaves hand in place");
    camera.recenter();
    camera.center({}, tracked, 8);
    check(std::abs(camera.heading(tracked.head)) < .0001f, "recenter resets walking axis");
}

void test_comfort() {
    using namespace dw4;
    namespace key = dw4::pad_button;
    std::array<VrHand, 2> hands{};
    auto& right = hands[1];
    right.tracked = right.connected = true;
    VrComfort cfg;
    PadSample pad{};
    for (int hz : {60, 72, 90, 120, 144}) {
        for (int speed : {30, 90, 180}) {
            for (float axis : {-1.f, 1.f}) {
                VrControls input;
                cfg.turn = VrTurn::smooth;
                cfg.turn_speed = speed;
                right.stick_x = 0;
                input.read(hands, {}, 0, VrPlace::field, cfg);
                float yaw = 0;
                right.stick_x = axis;
                for (int i = 1; i <= hz; ++i) {
                    const auto live = input.read(hands, {}, double(i) / hz, VrPlace::field, cfg);
                    yaw += input.take_smooth_turn();
                    check(!live.buttons && input.take_smooth_turn() == 0.f &&
                          input.sample(pad, true, false) == 0.f && input.sample(pad, true, true) == 0.f,
                          "continuous turn consumed only once per headset frame");
                }
                check(std::abs(yaw + float(speed)*axis*std::numbers::pi_v<float>/180) < .0001f, "degrees per second");
            }
        }
    }

    double time = 0;
    VrControls input;
    const auto read = [&](float x, float y = 0, VrPlace place = VrPlace::lobby) {
        right.stick_x = x;
        right.stick_y = y;
        return input.read(hands, {}, time += .01, place, cfg);
    };
    read(1);
    check(input.take_smooth_turn() == 0, "joining with stick held");
    read(0);
    read(.17f);
    check(input.take_smooth_turn() == 0, "drift ignored");
    read(.55f);
    const auto slow = input.take_smooth_turn();
    read(1);
    const auto fast = input.take_smooth_turn();
    check(fast < slow && slow < 0 && slow > fast*.5f, "fine stick response");
    check(!read(.1f, 1).buttons && input.take_smooth_turn() == 0, "turn cannot also flick a weapon");
    read(0);
    check(read(0, -1).buttons == key::down, "lobby shortcut preserved");
    input.sample(pad, false, true);
    read(-1);
    check(input.take_smooth_turn() == 0, "flick cannot also turn");
    read(0);
    time += 1;
    read(1);
    check(input.take_smooth_turn() == 0, "a stall cannot spin the player");
    for (auto place : {VrPlace::quick, VrPlace::menu, VrPlace::blocked}) {
        auto nav = read(1, 0, place);
        check(nav.buttons == (place == VrPlace::blocked ? 0u : key::right) &&
              input.take_smooth_turn() == 0, "menu navigation isolates camera");
        read(1);
        check(input.take_smooth_turn() == 0, "must release after panel");
        read(0);
        read(1);
        check(input.take_smooth_turn() < 0, "turn resumes after neutral");
    }
    right.connected = false;
    read(0);
    right.connected = true;
    read(1);
    check(input.take_smooth_turn() == 0, "held stick across reconnect");
    cfg.turn = VrTurn::off;
    read(0);
    read(-1);
    check(input.take_smooth_turn() == 0 && input.sample(pad, false, true) == 0, "off suppresses both turn modes");
    read(0, 0, VrPlace::field);
    check(read(0, -1, VrPlace::field).buttons == key::left, "off preserves weapon flicks");
    cfg.turn = VrTurn::snap;
    for (int angle : {15, 30, 45, 60, 75, 90}) {
        cfg.snap_angle = angle;
        read(0);
        read(-1);
        check(std::abs(input.sample(pad, false, true) - float(angle)*std::numbers::pi_v<float>/180) < .0001f, "snap angle");
        read(-1);
        check(input.sample(pad, false, true) == 0 && input.take_smooth_turn() == 0, "one turn per flick");
    }
    cfg.swing_attacks = false;
    for (int i = 0; i <= 25; ++i) {
        right.pose = translation(.024f * std::max(0, i-15), -.2f, -.4f);
        read(0, 0, VrPlace::field);
        pad = {};
        input.sample(pad, true, true);
        check(!pad.buttons, "disabled swing does not attack");
    }
    right.trigger = 1;
    check(read(0, 0, VrPlace::field).buttons == key::a, "trigger still attacks with swing off");
}

void test_wrist() {
    VrWatch watch;
    VrHand h;
    h.connected = h.tracked = true;
    const auto at = [&](double now) { return watch.read(h, {}, now); };
    h.pose = translation(.2f, -.16f, -.5f);
    check(at(0).tracked && !at(.13).visible, "normal aiming is not a glance");
    h.pose = angle({0,0,1}, 60) * h.pose;
    check(!at(.16).visible && !at(.24).visible, "brief turn does not flash a map");
    const auto right = at(.29);
    check(right.visible && near_point(right.position, {.2f, -.16f, -.5f}), "right wrist watch opens");
    h.pose = angle({0,0,1}, 27) * translation(.2f, -.16f, -.5f);
    check(at(.31).visible, "small wrist drift is stable");
    h.pose = translation(.2f, -.16f, -.5f);
    check(!at(.32).visible, "relax wrist closes the panel");
    h.pose = angle({0,0,1}, -60) * translation(-.2f, -.16f, -.5f);
    check(!at(.34).visible && at(.48).visible, "mirrored left hand");
    check(!at(.8).visible, "stall re-arms the dwell");
    h.tracked = false;
    check(!at(.9).tracked, "missing pose restores fixed HUD");
    h.tracked = true;
    h.pose = angle({0,0,1}, 60) * translation(.2f, -.75f, -.5f);
    check(!at(1).visible && !at(1.13).visible, "lowered hand stays hidden");
    h.pose = angle({0,0,1}, 60) * translation(.2f, -.16f, .5f);
    check(!at(1.2).visible && !at(1.33).visible, "hand behind headset stays hidden");
    h.pose(0,0) = std::numeric_limits<float>::quiet_NaN();
    check(!at(1.4).tracked, "invalid pose restores fixed HUD");
    h.pose = angle({0,0,1}, -60) * translation(.98f, 1.6f, -.5f);
    const auto to_head = translation(-1, -1.6f, 0);
    watch.read(h, to_head, 2);
    const auto left = watch.read(h, to_head, 2.13);
    check(left.visible && near_point(left.position, {-.02f, 0, -.5f}), "watch follows the head origin");
    const auto p = perspective(1.7f, 1.f, .12f, 4000.f);
    const auto a = wrist_panel(right, translation(-.032f, 0, 0), p, 1000, 1000, true, true, 1);
    const auto b = wrist_panel(right, translation(.032f, 0, 0), p, 1000, 1000, true, true, 1);
    check(a.width == a.height && a.width == b.width && a.y == b.y && a.x > b.x, "square map with correct eye disparity");
    const auto c = wrist_panel(left, translation(-.032f, 0, 0), p, 1000, 1000, false, true, 1.25f);
    check(c.x > 0 && c.x+c.width < a.x && c.y >= 0 && c.y+c.height < 1000, "two glances never overlap");
    check(!wrist_panel({}, {}, p, 1000, 1000, true, false, 1).width, "no stale panel");
}

void test_menus() {
    using namespace dw4;
    namespace key = dw4::pad_button;
    std::array<VrHand, 2> hands{};
    auto& [l, r] = hands;
    l.connected = r.connected = true; // working buttons, no hand tracking
    VrMenuButton menu;
    const auto press = [&](double now, bool down, bool allowed = true) {
        r.click = down;
        return menu.update(hands, now, allowed);
    };
    check(!press(0, true) && !press(1, true) && !press(1.1, false) && !r.click, "connect held cannot toggle F1 or Z");
    r.stick_x = .9f;
    check(!press(2, true) && !r.click && !r.stick_x, "stick click does not turn while opening F1");
    check(!press(2.59, true) && !r.click && press(2.61, true) && !r.click, "hold opens F1 without Z");
    check(!press(4, true) && !press(4.1, false) && !r.click, "one F1 per hold");
    check(!press(5, true) && !press(5.12, false) && r.click && !press(5.13, false) && !r.click, "short click gives one Z");
    check(!press(6, true) && press(6.7, false) && !r.click, "long release after slow frame toggles F1");
    press(7, false);
    press(7.1, true);
    r.connected = false;
    check(!press(8, false) && !r.click, "controller loss cancels a hold");
    r.connected = true;
    check(!press(9, true) && !press(10, false) && !r.click, "reconnection needs release");
    press(11, true);
    check(!press(11.1, true, false) && !press(12, true) && !press(13, false) && !r.click, "no hold through login");
    press(14, true);
    l.menu = true;
    check(press(14.1, true) && !press(15, true) && !press(16, false) && !r.click, "system button wins over alternate");
    l.menu = false;
    press(17, false);

    VrControls controls;
    double now = 0;
    PadSample pad{};
    const auto tick = [&](VrPlace place) {
        auto result = controls.read(hands, {}, now += .01, place);
        controls.sample(pad, false, true);
        return result.buttons;
    };
    tick(VrPlace::start_prompt);
    r.primary = true;
    check(tick(VrPlace::start_prompt) == key::start, "A starts the title without tracking");
    check(!tick(VrPlace::start_prompt) && !tick(VrPlace::menu), "holding A cannot choose Game Start");
    r.primary = false;
    tick(VrPlace::menu);
    r.trigger = .9f;
    check(tick(VrPlace::menu) == key::a && !tick(VrPlace::start_prompt), "confirm cannot accidentally start the next prompt");
    r.trigger = 0;
    tick(VrPlace::start_prompt);
    r.trigger = 1;
    check(controls.read(hands, {}, now += .01, VrPlace::start_prompt).buttons == key::start, "trigger starts the title");
    r.trigger = 0;
    check(tick(VrPlace::start_prompt) == key::start && !tick(VrPlace::menu), "start tap survives until input tick");
    l.click = true;
    check(tick(VrPlace::menu) == key::start, "normal Start remains available");
    l.click = false;
    r.primary = true;
    check(!tick(VrPlace::blocked) && !tick(VrPlace::start_prompt), "F1 confirm cannot start the game underneath");
    r.primary = false;
    tick(VrPlace::menu);
    r.primary = true;
    check(tick(VrPlace::menu) == key::a, "A confirms Online after release");
}

void test_native_panels() {
    using namespace dw4;
    namespace key = dw4::pad_button;
    for (int side : {0, 1}) {
        std::array<VrHand,2> hands{};
        for (auto& h : hands) h.connected = h.tracked = true;
        auto& grip = hands[side].grip;
        auto& stick = hands[1].stick_y;
        const auto button = side == 0 ? key::l : key::r;
        VrControls controls;
        double now = 0;
        const auto tick = [&](VrPlace place) {
            PadSample pad{};
            pad.buttons = controls.read(hands, {}, now += .01, place, {}, false, side == 1).buttons;
            controls.sample(pad, place == VrPlace::field, true);
            return pad.buttons;
        };
        tick(VrPlace::field);
        grip = 1;
        check(tick(VrPlace::field) == button, "grip opens the native Disk or Tech panel");
        stick = 1;
        check(tick(VrPlace::quick) == (button | key::up), "up browses while the grip is held");
        stick = -1;
        check(tick(VrPlace::quick) == (button | key::down), "down browses while the grip is held");
        grip = stick = 0;
        for (int i = 0; i < 20; ++i)
            check(tick(VrPlace::quick) == 0, "grip release never queues selection or confirmation");
        hands[1].primary = true;
        check(tick(VrPlace::quick) == key::a, "A still confirms the native selection");
        hands[1].primary = false;
        stick = 1;
        check(!tick(VrPlace::field), "closing the panel cannot switch weapons on a held direction");
        for (float direction : {1.f, -1.f}) {
            stick = 0;
            tick(VrPlace::field);
            stick = direction;
            check(tick(VrPlace::field) == (direction > 0 ? key::right : key::left),
                  "up and down resume weapon switching after closing the panel");
            check(!tick(VrPlace::field), "one weapon per flick after a panel");
        }
    }
}

void test_controls() {
    using namespace dw4;
    namespace key = dw4::pad_button;
    std::array<VrHand, 2> hands{};
    auto& [l, r] = hands;
    l.connected = l.tracked = r.connected = r.tracked = true;
    VrControls controls;
    double time = 0;
    const auto read = [&](VrPlace place = VrPlace::field) {
        return controls.read(hands, {}, time += .01, place);
    };
    PadSample pad{};
    read();
    l.stick_y = 1;
    r.stick_x = 1;
    check(read().stick.y == 1, "walk forward");
    check(controls.sample(pad, true, false) == 0, "render pass cannot spend snap turn");
    check(std::abs(controls.sample(pad, true, true) + .5235988f) < .001f, "snap right");
    read();
    check(controls.sample(pad, true, true) == 0, "held stick cannot spin");
    l.stick_y = r.stick_x = 0;
    read();
    r.stick_y = 1;
    check(read().buttons == key::right, "flick to next weapon");
    controls.sample(pad, true, true);
    check(read().buttons == 0, "one weapon per flick");
    check(read(VrPlace::quick).buttons == key::up, "browse quick panel");
    r.stick_y = 0;
    r.primary = true;
    check(read(VrPlace::menu).buttons == key::a, "A confirms");
    r.primary = false;
    check(read(VrPlace::menu).buttons == key::a, "short tap reaches input tick");
    controls.sample(pad, false, true);
    check(read(VrPlace::menu).buttons == 0, "tap released");
    for (const auto place : {VrPlace::field, VrPlace::lobby}) {
        read(place);
        r.secondary = true;
        check(read(place).buttons == key::x, "right B jumps while walking");
        check(read(VrPlace::menu).buttons == 0 && read(VrPlace::quick).buttons == 0,
              "jump held across menus cannot cancel");
        check(read(place).buttons == 0, "a held jump stays blocked on return");
        l.trigger = 1;
        check(read(place).buttons == key::b, "guard still works while a held jump is blocked");
        controls.sample(pad, false, true);
        l.trigger = 0;
        r.secondary = false;
        read(place);
        for (const auto panel : {VrPlace::menu, VrPlace::quick}) {
            r.secondary = true;
            check(read(panel).buttons == key::b, "a fresh B cancels in a panel");
            check(read(place).buttons == 0 && read(place).buttons == 0, "cancel held into play cannot jump");
            l.primary = true;
            check(read(place).buttons == key::x, "left X remains independent of right B");
            controls.sample(pad, false, true);
            l.primary = r.secondary = false;
            read(place);
        }
    }
    r.secondary = true;
    check(read(VrPlace::blocked).buttons == 0 && read().buttons == 0, "held B blocked on resume");
    r.connected = false;
    read();
    r.connected = true;
    check(read().buttons == 0 && read(VrPlace::menu).buttons == 0, "reconnected B must be released");
    r.secondary = false;
    read();
    r.secondary = true;
    check(read().buttons == key::x, "fresh jump after reconnect");
    controls.sample(pad, true, true);
    r.secondary = false;
    read();
    l.trigger = l.grip = 1;
    r.grip = 1;
    l.primary = l.secondary = l.click = r.click = true;
    check(read().buttons == (key::b | key::x | key::y | key::l | key::r | key::z | key::start), "Touch bindings");
    check(read(VrPlace::blocked).buttons == 0 && read().buttons == 0, "held controls blocked on resume");
    l = r = {};
    read();
    l.connected = l.tracked = r.connected = r.tracked = true;
    r.trigger = 1;
    check(read().buttons == 0, "reconnect must release trigger");
    r.trigger = 0;
    read();
    r.trigger = 1;
    check(read().buttons == key::a, "shoot or charge");
    controls.sample(pad, true, true);
    check(pad.left.y > .4f, "aim a stationary attack forward");
    r.trigger = 0;
    for (const auto place : {VrPlace::quick, VrPlace::menu, VrPlace::blocked, VrPlace::lobby, VrPlace::field}) {
        r.pose = translation(0, -.2f, -.4f);
        for (int i = 0; i < 15; ++i) read(place);
        for (int i = 1; i <= 10; ++i) {
            r.pose = translation(.024f * float(i), -.2f, -.4f);
            read(place);
        }
        pad = {};
        controls.sample(pad, true, false);
        check(!pad.buttons, "no attack before the input tick");
        controls.sample(pad, true, true);
        check(pad.buttons == (place == VrPlace::field ? key::a : 0u), "only a field swing attacks");
        pad = {};
        controls.sample(pad, true, true);
        check(!pad.buttons, "no repeated swing");
    }
}

VrTracking stereo() {
    VrTracking tracked;
    for (int i = 0; i < 2; ++i) {
        const float side = i == 0 ? -1.f : 1.f;
        tracked.eye_to_head[i] = translation(side * .032f, 0, 0);
        auto& p = tracked.projection[i];
        p = perspective(1.7f, 1, .2f, 4000);
        // Off-axis pair with zero disparity at two metres.
        p(2, 0) = -side * .032f * p(0, 0) / 2.f;
    }
    return tracked;
}

void test_stereo() {
    VrCamera camera;
    auto tracked = stereo();
    // A replacement center pose supplied by the presentation interpolator.
    // The raw head must not be used a second time.
    tracked.head = translation(-12, 4, 1);
    const FrameCamera center{look_at({2, 3, 4}, {2, 3, 3}, {-1, 0, 0}), {}};
    const auto left = camera.eye(center, tracked, 10, 0);
    const auto right = camera.eye(center, tracked, 10, 1);
    check(near_point(transform_point({}, pose(left)), {2, 2.68f, 4}) && near_point(transform_point({}, pose(right)), {2, 3.32f, 4}),
          "64 mm separation along the interpolated headset's local X");
    check(left.projection.m == tracked.projection[0].m && right.projection.m == tracked.projection[1].m, "independent lens projections");
    const auto disparity = [&](float distance) {
        const auto x = [&](const FrameCamera& eye) {
            const auto v = transform_point({2, 3, 4 - distance}, eye.view);
            return transform_point(v, eye.projection).x / -v.z;
        };
        return x(left) - x(right);
    };
    check(disparity(10) > 0 && std::abs(disparity(20)) < .00001f && disparity(50) < 0, "near and far disparities cross at two metres");
    tracked.eye_to_head[0] = angle({0, 1, 0}, 15) * translation(-.032f, .01f, .02f);
    const auto canted = pose(camera.eye({}, tracked, 1, 0));
    check(near_point(transform_point({0, 0, -1}, canted), transform_point({0, 0, -1}, tracked.eye_to_head[0])),
          "preserve canted eye rotation and vertical and depth offsets");
}

void test_adaptive_resolution() {
    VrResolution quality;
    for (int i=0; i<4; ++i) check(quality.sample(true,90.,11.)==100,"ignore isolated GPU stalls");
    check(quality.sample(true,90.,11.)==90,"sustained load lowers resolution");
    for (int i=0; i<100; ++i) quality.sample(true,90.,13.);
    check(quality.percent()==65,"resolution lower bound");
    check(quality.sample(true,0,1.)==65 && quality.sample(true,90.,std::numeric_limits<double>::quiet_NaN())==65,
          "ignore invalid timings");
    for (int i=0; i<23; ++i) check(quality.sample(true,90.,5.)==65,"slow recovery");
    check(quality.sample(true,90.,5.)==70,"resolution recovery step");
    check(quality.sample(true,72.,10.)==70,"refresh dependent neutral band");
    check(quality.sample(false,90.,14.)==100,"restore configured resolution");
}

void test_display() {
    check(std::abs(vr_render_scale(1800, 2000, 0) - .65f) < .001f, "default VR scale");
    check(std::abs(vr_render_scale(3381, 3688, 0) * 3688 - 1728) < .01f, "limit combined supersampling");
    check(std::abs(vr_render_scale(2200, 1900, .85f) - .85f) < .001f, "manual VR scale");
    check(vr_render_scale(5000, 3000, 1.3f) * 5000 <= 4096.1f, "manual limit");
    for (const int height : {1100, 1728}) {
        const int width = height * 10 / 11;
        for (const float eye : {-1.f, 1.f}) {
            auto p = perspective(1.7f, float(width) / height, .12f, 4000.f);
            p(2, 0) = .045f * eye;
            p(2, 1) = -.06f;
            const auto v = vr_hud(p, width, height, .032f * eye);
            VrComfort cfg;
            cfg.hud_offset = 20;
            const auto upper = vr_hud(p, width, height, .032f * eye, cfg);
            cfg.hud_offset = -20;
            const auto lower = vr_hud(p, width, height, .032f * eye, cfg);
            check(upper.y > v.y && lower.y < v.y && upper.x == lower.x, "positive offset raises the HUD");
            for (int size : {75, 125}) {
                cfg.hud_size = size;
                for (int offset : {-20, 20}) {
                    cfg.hud_offset = offset;
                    const auto h = vr_hud(p, width, height, .032f * eye, cfg);
                    check(std::abs(h.width - .01f * size * v.width) <= 1.1f &&
                          std::abs(h.x + .5f*h.width - (v.x + .5f*v.width)) <= 1.f &&
                          h.y >= 0 && h.y + h.height <= height, "size preserves stereo centre and usable height");
                }
            }
            const float dx = (v.x + .5f * v.width) / width - .5f * (1.f - p(2, 0));
            check(std::abs(dx + .016f * eye * p(0, 0) / 1.35f) < .001f, "HUD stereo depth");
            const float down = .5f * (1.f - p(2, 1)) - (v.y + .1f * v.height) / height;
            check(down >= .135f && down <= .18f, "HP near centre below gaze");
            check(v.width > .68f * width && v.y > .2f * height && v.y + v.height < .85f * height, "readable HUD");
        }
    }
}

void test_cull() {
    auto tracked = stereo();
    const FrameCamera center{{}, perspective(1.2f, 2.4f, .2f, 4000)};
    tracked.eye_to_head[0] = angle({0, 1, 0}, 12) * tracked.eye_to_head[0];
    tracked.projection[1](2, 0) = .45f;
    tracked.projection[1](2, 1) = -.18f;
    const auto cull = VrCamera::cull_projection(center, tracked, 10);
    const VrCamera camera;
    for (const auto& view : {center, camera.eye(center, tracked, 10, 0), camera.eye(center, tracked, 10, 1)}) {
        const auto to_head = pose(view);
        const auto& p = view.projection;
        for (float distance : {.2f, 100.f, 3999.f})
            for (float x : {-1.f, 1.f})
                for (float y : {-1.f, 1.f}) {
                    const auto point = transform_point({(x + p(2, 0)) * distance / p(0, 0),
                                                        (y + p(2, 1)) * distance / p(1, 1), -distance}, to_head);
                    check(frustum_cull_code({}, cull, point, point) != 2, "cull includes monitor and both lenses, even near the face");
                }
    }
    check(frustum_cull_code({}, cull, {0, 0, 5}, {1, 1, 6}) == 2, "boxes behind the viewer still culled");
    tracked.eye_to_head[1] = angle({0, 1, 0}, -65);
    const auto wide = VrCamera::cull_projection(center, tracked, 10);
    check(frustum_cull_code({}, wide, {1, 0, 2}, {2, 1, 3}) != 2, "extra-wide lenses may also see behind the center plane");
}
} // namespace

int main() {
    try {
        test_runtime_matrices();
        test_peer_tracking();
        test_orbit();
        test_hands();
        test_wrist();
        test_menus();
        test_native_panels();
        test_controls();
        test_comfort();
        test_tilt();
        test_stereo();
        test_cull();
        test_adaptive_resolution();
        test_display();
    } catch (const std::exception& error) {
        std::cerr << "FAILED: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " VR camera checks passed\n";
    return 0;
}
