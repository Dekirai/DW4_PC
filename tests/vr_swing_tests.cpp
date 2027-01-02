// Synthetic seated poses in metres. No VR runtime or content needed.
#include "vr_swing.hpp"
#include "vr_controls.hpp"
#include "vr_training.hpp"
#include "vr_haptics.hpp"
#include "vr_interaction.hpp"
#include "vr_holsters.hpp"

#include <cmath>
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

struct Test {
    VrSwing swing;
    std::array<VrHand, 2> hands{};
    Mat4 head;
    double time = 0;
    int hits = 0;

    Test() {
        for (auto& hand : hands) {
            hand.connected = hand.tracked = true;
            hand.pose = translation(0, -.2f, -.4f);
        }
    }

    void frame(double dt = .01) {
        if (swing.update(hands, head, time)) ++hits;
        time += dt;
    }

    void rest(int frames) {
        for (int i = 0; i < frames; ++i) frame();
    }
};

void test_strokes() {
    for (int hz : {36, 45, 60, 72, 80, 90, 120, 144}) {
        for (int side : {0, 1}) {
            Test t;
            for (int i = 0; i < hz / 5; ++i) t.frame(1.0 / hz);
            for (int i = 0; i <= hz / 4; ++i) {
                const float position = std::min(.28f, 2.4f * i / hz);
                t.hands[side].pose = side ? translation(0, -.2f - position, -.4f)
                                          : translation(position, -.2f, -.4f);
                t.frame(1.0 / hz);
            }
            check(t.hits == 1, "one press per seated stroke at every sample rate");
        }
    }
    Test preview;
    for (int i = -18; i <= 6; ++i) {
        const float t = std::max(i, 0) / 6.f;
        const float half = (39.4f - 43.f * t) * .00872664626f;
        preview.hands[1].pose = quaternion_matrix(std::sin(half), 0, 0, std::cos(half)) *
                                translation(.20f - .22f * t, -.16f - .06f * t, -.50f - .08f * t);
        preview.frame(1.0 / 90);
    }
    check(preview.hits == 1, "the preview's six-frame slash still works");

    Test easing;
    easing.rest(15);
    for (int i = 1; i <= 12; ++i) {
        const float d = i <= 4 ? .025f * i : .1f + .014f * (i - 4);
        easing.hands[1].pose = translation(-d, -.2f, -.4f);
        easing.frame();
    }
    check(easing.hits == 1, "a deliberate slash can ease off after the initial burst");

    Test pair;
    pair.rest(15);
    for (int i = 1; i <= 10; ++i) {
        pair.hands[0].pose = translation(0, -.2f, -.4f - .027f * i);
        pair.hands[1].pose = translation(0, -.2f, -.4f - .021f * i);
        pair.frame();
    }
    check(pair.hits == 1, "slightly staggered two-hand thrust counts once");
    pair.rest(30);
    for (int i = 1; i <= 10; ++i) {
        pair.hands[1].pose = translation(.022f * i, -.2f, -.61f);
        pair.frame();
    }
    check(pair.hits == 2, "second hand re-arms after settling");
    for (int i = 1; i <= 26; ++i) {
        pair.hands[0].pose = translation(-.022f * i, -.2f, -.67f);
        pair.frame();
    }
    check(pair.hits == 2, "a suppressed stroke cannot retrigger midway");
}

void test_idle() {
    Test jitter, lean, head_only, glitch;
    for (Test* t : {&jitter, &lean, &head_only, &glitch}) t->rest(15);
    for (int i = 0; i < 100; ++i) {
        jitter.hands[0].pose = translation(.004f * i, -.2f + (i % 2 ? .007f : -.007f), -.4f);
        jitter.frame();
        const auto motion = translation(.15f * std::sin(i * .15f), 0, 0);
        lean.head = motion;
        lean.hands[0].pose = motion * translation(0, -.2f, -.4f);
        lean.frame();
        head_only.head = motion;
        head_only.frame();
        glitch.hands[1].pose = translation(i == 40 ? .29f : 0, -.2f, -.4f);
        glitch.frame(.02);
    }
    check(jitter.hits == 0, "slow repositioning and jitter do not build distance");
    check(lean.hits == 0, "moving the body as a unit is not an attack");
    check(head_only.hits == 0, "moving only the headset is not an attack");
    check(glitch.hits == 0, "a one-sample jump is not an attack");
}

void test_adjustments() {
    Test small, wrist, adjustment, slow, walking, face, back;
    walking.hands[1].pose = translation(0, -.65f, .12f);
    back.hands[1].pose = translation(0, -.2f, -.65f);
    for (Test* t : {&small, &wrist, &adjustment, &slow, &walking, &face, &back}) t->rest(15);
    for (int i = 1; i <= 24; ++i) {
        const float d = std::min(i, 10) * .024f;
        small.hands[0].pose = translation(std::min(d, .16f), -.2f, -.4f);
        small.frame();
        const float half = std::min(i, 10) * .13f;
        wrist.hands[1].pose = quaternion_matrix(0, std::sin(half), 0, std::cos(half)) *
                              translation(d * .2f, -.2f, -.4f);
        wrist.frame();
        adjustment.hands[0].pose = translation(.017f * i, -.2f, -.4f);
        adjustment.frame();
        slow.hands[1].pose = translation(.008f * i + (i < 4 ? 0 : .053f), -.2f, -.4f);
        slow.frame();
        walking.hands[1].pose = translation(0, -.65f, .12f - d);
        walking.frame();
        face.hands[1].pose = translation(0, -.2f + d, -.4f);
        face.frame();
        back.hands[1].pose = translation(0, -.2f, -.65f + d);
        back.frame();
    }
    check(!small.hits, "a quick 16 cm adjustment cannot attack");
    check(!wrist.hits, "turning a wrist with very little grip movement cannot attack");
    check(!adjustment.hits, "a long reach without a fast burst cannot attack");
    check(!slow.hits, "a single fast correction during slow movement cannot attack");
    check(!walking.hits, "natural arm movement near the hips cannot attack");
    check(!face.hits, "lifting a hand to the headset cannot attack");
    check(!back.hits, "drawing back a thrust cannot attack");
}

void test_interruptions() {
    for (int reason = 0; reason < 9; ++reason) {
        Test t;
        t.rest(15);
        for (int i = 0; i < 5; ++i) {
            t.hands[0].pose = translation(.024f * i, -.2f, -.4f);
            t.frame();
        }
        switch (reason) {
        case 0: t.swing.reset(); break;
        case 1: t.hands[0].tracked = false; break;
        case 2: t.hands[0].connected = false; break;
        case 3: t.hands[0].pose(3, 0) = std::numeric_limits<float>::quiet_NaN(); break;
        case 4: t.head(3, 0) = std::numeric_limits<float>::infinity(); break;
        case 5: t.time += 1; break;
        case 6: t.time = 0; break;
        case 7: t.hands[0].pose = translation(.6f, 0, 0); break;
        case 8: t.hands[0].pose = scaling(0, 0, 0); break;
        }
        t.frame();
        t.head = {};
        t.hands[0].connected = t.hands[0].tracked = true;
        for (int i = 5; i <= 16; ++i) {
            t.hands[0].pose = translation(.024f * i, -.2f, -.4f);
            t.frame();
        }
        check(t.hits == 0, "a moving controller must settle after an interruption");
        t.rest(20);
        for (int i = 1; i <= 10; ++i) {
            t.hands[0].pose = translation(.024f * (16 - i), -.2f, -.4f);
            t.frame();
        }
        check(t.hits == 1, "new stroke after tracking recovery");
    }
}

void test_calibration() {
    Test t;
    VrTraining training;
    VrComfort cfg;
    cfg.hud_offset = 4;
    for (int i = 0; i < 20; ++i) {
        t.hands[1].pose = translation(.10f, -.2f, -.66f);
        training.update(t.hands, t.head, t.time);
        t.frame();
    }
    check(training.reach_cm == 66 && !training.calibrate(cfg) && cfg.swing_speed == 200,
          "reach alone cannot change settings");
    for (int i = 1; i <= 10; ++i) {
        t.hands[1].pose = translation(.10f, -.2f - .03f * i, -.66f);
        training.update(t.hands, t.head, t.time);
        t.frame();
    }
    check(training.ready() && training.swing_cm == 30 && training.speed_cm_s == 300 &&
          training.angle_deg == 90 && training.duration_ms == 100 &&
          training.calibrate(cfg) && cfg.reach == 65 && cfg.swing_speed == 230 &&
          cfg.swing_distance == 22 && cfg.hud_offset == 4, "calibration respects menu increments");
    training.reset();
    check(!training.ready() && !training.calibrate(cfg), "discard calibration");
    const auto count = [](int distance, int speed) {
        Test test;
        VrComfort custom;
        custom.swing_distance = distance;
        custom.swing_speed = speed;
        int hits = 0;
        for (int i = -16; i <= 10; ++i) {
            test.hands[1].pose = translation(.018f * std::max(i, 0), -.2f, -.4f);
            if (test.swing.update(test.hands, test.head, (i + 16) * .01, custom)) ++hits;
        }
        return hits;
    };
    check(!count(20, 200) && !count(16, 200) && !count(20, 150) && count(16, 150) == 1,
          "distance and speed can be tuned independently");
}

namespace key = dw4::pad_button;

struct Controls {
    Test t;
    VrControls input;
    VrComfort cfg;
    VrPlace place = VrPlace::field;
    bool interact = false, tech = false, online = false, gun = false;
    int drawn = -1;
    dw4::HostPadInput read() {
        t.time += .01;
        return input.read(t.hands, t.head, t.time, place, cfg, interact, tech, online, [&](int i) {
            drawn = i;
            return i ? key::right : key::left;
        }, gun);
    }
    dw4::PadSample tick(bool charge = false, bool ready = true) {
        const auto host = read();
        dw4::PadSample pad{true, host.stick, {}, host.buttons};
        input.sample(pad, place == VrPlace::field, true, charge, ready);
        return pad;
    }
};

void test_aim() {
    constexpr dw4::PadStick forward{0, .8f};
    for (bool left : {false, true}) {
        Controls s;
        s.cfg.left_handed = left;
        auto& main = s.t.hands[left ? 0 : 1];
        auto& off = s.t.hands[left ? 1 : 0];
        s.tick();
        s.t.hands[0].stick_y = -1;
        main.trigger = 1;
        const auto strike = s.tick();
        check(strike.buttons == key::a && strike.left == forward && s.input.aiming(),
              "attack always faces the headset, even walking backwards");
        s.t.hands[0].stick_y = 0;
        s.t.hands[0].stick_x = 1;
        check(s.tick(false, false).left.x == 1 && !s.input.aiming(), "cooldown preserves lateral movement");
        check(s.tick().left == forward && s.input.aiming(), "held repeat faces forward");
        check(s.tick().left.x == 1 && !s.input.aiming(), "holding the trigger does not move the player");
        main.trigger = 0;
        const auto charge = s.tick(true, false);
        check(!charge.buttons && charge.left == forward && s.input.aiming(), "a charge release is a single heading tick");
        check(s.tick(true, false).left.x == 1 && !s.input.aiming(), "charge release cannot slide");
        off.trigger = 1;
        check(s.tick().buttons == key::b && !s.input.aiming(), "off-hand trigger guards");
        off.trigger = 0;
        s.tick();
        s.place = VrPlace::menu;
        s.t.hands[1].trigger = 1;
        check(s.tick().buttons == key::a && !s.input.aiming(), "left-handed combat preserves menu bindings");
    }
    Controls s;
    s.cfg.hand_movement = true;
    auto& l = s.t.hands[0];
    l.stick_y = 1;
    l.pose = quaternion_matrix(0, .70710678f, 0, .70710678f);
    check(s.tick().left.x < -.99f, "move relative to the hand");
    s.t.head = l.pose;
    check(s.tick().left.y > .99f, "do not rotate twice when both face the same direction");
    for (float pitch : {-.5f, 0.f, .5f}) {
        l.pose = {};
        l.pose(2, 1) = -std::sin(pitch);
        l.pose(2, 2) = std::cos(pitch);
        check(std::abs(vr_hand_pitch(l, s.t.head).value_or(99.f) - pitch) < .001f,
              "gun elevation is measured against the horizon, independently of head direction");
    }
    l.pose = quaternion_matrix(.70710678f, 0, 0, .70710678f);
    check(!vr_hand_heading(l, s.t.head) && !vr_hand_pitch(l, s.t.head) && s.tick().left.y == 1,
          "vertical hand falls back to headset");
    l.tracked = false;
    check(!vr_hand_heading(l, s.t.head) && !vr_hand_pitch(l, s.t.head), "missing pose cannot aim");
    Controls swing;
    swing.t.hands[0].stick_x = -1;
    int aimed = 0;
    for (int i = -15; i <= 10; ++i) {
        swing.t.hands[1].pose = translation(.026f * std::max(i, 0), -.2f, -.4f);
        const auto pad = swing.tick();
        if (swing.input.aiming() && pad.buttons == key::a && pad.left == forward) ++aimed;
    }
    check(aimed == 1, "swing aims once even while strafing");
}

void test_gestures() {
    Controls g;
    g.t.hands[0].pose = translation(.10f, -.2f, -.35f);
    g.t.hands[1].pose = translation(-.10f, -.2f, -.40f);
    check(!g.tick().buttons, "crossing briefly cannot guard");
    for (int i = 0; i < 15; ++i) g.tick();
    check(g.tick().buttons == key::b, "physical guard");
    g.t.hands[0].tracked = false;
    check(!g.tick().buttons, "tracking loss releases guard");
    for (int i : {0, 1}) {
        Controls s;
        auto& hand = s.t.hands[i];
        const float side = i ? .25f : -.25f;
        hand.pose = translation(side, -.60f, -.08f);
        for (int n = 0; n < 21; ++n) s.tick();
        int count = 0;
        for (int n = 1; n <= 24; ++n) {
            hand.pose = translation(side, -.60f + .014f * n, -.09f);
            if (s.tick().buttons == (i ? key::right : key::left)) ++count;
        }
        check(count == 1 && s.drawn == i, "each hip addresses a different weapon");
        s.drawn = -1;
        hand.pose = translation(side, -.1f, 0);
        for (int n = 0; n < 21; ++n) s.tick();
        count = 0;
        for (int n = 1; n <= 24; ++n) {
            hand.pose = translation(side, -.1f, -.018f * n);
            if (s.tick().buttons == key::right) ++count;
        }
        check(count == 1 && s.drawn == 2, "draw the third weapon from either shoulder");
    }
    for (auto place : {VrPlace::quick, VrPlace::lobby, VrPlace::field, VrPlace::menu}) {
        for (bool enabled : {false, true}) {
            Controls s;
            s.cfg.swing_attacks = false;
            s.place = place;
            s.tech = s.interact = enabled;
            s.t.hands[1].pose = translation(.12f, -.18f, -.17f);
            for (int n = 0; n < 27; ++n) s.tick();
            int count = 0;
            for (int n = 1; n <= 35; ++n) {
                s.t.hands[1].pose = translation(.12f, -.18f, -.17f - .012f * n);
                if (s.tick().buttons == key::a && !s.input.aiming()) ++count;
            }
            check(count == int(enabled && place != VrPlace::menu),
                  "reach requires an explicit prompt or technique, never a disk or a menu");
        }
    }
    Controls s;
    s.cfg.voice_chat = true;
    s.online = true;
    auto& l = s.t.hands[0];
    auto& r = s.t.hands[1];
    s.tick();
    l.pose = translation(-.12f, -.05f, -.15f);
    r.pose = translation(.10f, -.20f, -.55f);
    l.grip = r.grip = 1;
    check(!s.tick().buttons, "social actions do not open panels");
    l.pose = r.pose = translation(0, -.2f, -.30f);
    check(!s.tick().buttons, "social actions keep the grip until released");
    l.grip = r.grip = 0;
    s.tick();
    l.grip = r.grip = 1;
    check(s.tick().buttons == (key::l | key::r), "both panel grips still work");
    r.pose = translation(.10f, -.20f, -.55f);
    check(s.tick().buttons == (key::l | key::r), "normal grips remain bound when pointed");
    Controls offline;
    offline.tick();
    offline.t.hands[1].pose = r.pose;
    offline.t.hands[1].grip = 1;
    check(offline.tick().buttons == key::r, "pointing offline preserves the normal technique panel");
}

void test_holsters() {
    std::array<WeaponCell, 3> weapons{};
    std::array<int, 3> sockets{2, 9, 7};
    for (std::size_t n = 0; n < 3; ++n) {
        weapons[n].usable = true;
        weapons[n].device = sockets[n];
    }
    for (int n = 0; n < 3; ++n) {
        check(!vr_holster_button(weapons, sockets, n), "drawing the equipped weapon does not cycle");
        check(vr_holster_button(weapons, sockets, (n + 1) % 3) == key::right &&
              vr_holster_button(weapons, sockets, (n + 2) % 3) == key::left, "device indices survive socket rotation");
        std::rotate(sockets.begin(), sockets.begin() + 1, sockets.end());
    }
    weapons[1].usable = false;
    check(!vr_holster_button(weapons, sockets, 1) && vr_holster_button(weapons, sockets, 2) == key::left,
          "unusable weapons remain in place");
}

void test_dual_triggers() {
    Controls s;
    auto& [l, r] = s.t.hands;
    s.gun = true;
    s.tick();
    l.trigger = 1;
    check(s.tick().buttons == key::b, "off-hand trigger guards by default");
    s.cfg.dual_triggers = true;
    check(!s.tick().buttons, "held guard cannot become a shot on a setting change");
    l.trigger = 0;
    s.tick();
    l.trigger = 1;
    check(s.tick().buttons == key::a && s.input.aiming() && s.input.shooting_hand() == 0,
          "left trigger can start a shot");
    r.trigger = 1;
    check(s.tick().buttons == key::a && !s.input.aiming() && s.input.shooting_hand() == 0,
          "overlap cannot add a second shot or change aim hand");
    l.trigger = 0;
    check(!s.tick(true, false).buttons && s.input.aiming() && s.input.shooting_hand() == 0,
          "release uses the hand that initiated the charge while the other trigger stays down");
    for (int i = 0; i < 10; ++i)
        check(!s.tick(false, false).buttons && !s.input.aiming(), "handoff waits throughout cooldown");
    check(!s.tick().buttons, "wait for the ready tick");
    check(s.tick().buttons == key::a && s.input.aiming() && s.input.shooting_hand() == 1,
          "the other held trigger starts the next attack");
    l.trigger = 1;
    s.tick(false, false);
    r.trigger = 0;
    check(!s.tick(false, false).buttons, "second handoff starts with a release");
    l.trigger = 0;
    check(!s.tick().buttons && !s.tick().buttons, "release during cooldown cancels the follow-up");
    l.trigger = r.trigger = 1;
    check(s.tick().buttons == key::a && s.input.shooting_hand() == 1, "simultaneous squeeze has a single dominant hand");
    r.trigger = 0;
    s.interact = true;
    check(!s.tick().buttons, "pending trigger cannot pick up a nearby object");
    s.interact = false;
    check(!s.tick().buttons, "an interrupted handoff needs a fresh squeeze");
    l.trigger = 0;
    s.tick();
    r.trigger = 1;
    check(s.tick().buttons == key::a && s.input.shooting_hand() == 1, "a new shot can switch hands");
    r.trigger = 0;
    s.gun = false;
    s.tick();
    l.trigger = 1;
    check(s.tick().buttons == key::b && s.input.shooting_hand() < 0, "melee keeps ordinary guard");
    l.trigger = 0;
    s.gun = true;
    s.tick();
    l.trigger = 1;
    s.read();
    l.trigger = 0;
    check(s.tick().buttons == key::a && s.input.shooting_hand() == 0, "light trigger tap preserves hand until the tick");
}

void test_interaction() {
    ModelCtrlManager::HitBody body;
    body.player_talk = true;
    body.boxes.push_back({{-2, 0, -2}, {2, 10, 2}});
    check(vr_talk_overlap({}, translation(0, 0, 8), body), "a reachable NPC");
    check(!vr_talk_overlap({}, translation(0, 0, -8), body), "same distance but facing away");
    body.player_talk = false;
    check(!vr_talk_overlap({}, translation(0, 0, 8), body), "a decoration is not a talk target");
    GameSystem::PlayerSlot slot;
    check(vr_pickup_fits(slot, 0, 1, false), "disk folder space");
    slot.disks[1].count = 9;
    check(!vr_pickup_fits(slot, 0, 1, true), "full disk stack cannot consume a gesture");
    slot.devices.resize(GameSystem::kFolderDevices);
    check(!vr_pickup_fits(slot, 3, 0, false) && vr_pickup_fits(slot, 3, 0, true), "bank overflow rule");
    slot.bank_devices.resize(GameSystem::kBankDevices);
    check(!vr_pickup_fits(slot, 3, 0, true) && vr_pickup_fits(slot, 2, 0, true), "key item with full bags");
}

void test_haptics() {
    Test t;
    VrComfort cfg;
    VrHaptics feedback;
    VrHaptics::State state{1, 1, 1, 1, 100};
    std::array<float, 2> pulses{};
    const auto frame = [&] {
        pulses = {};
        feedback.present(state, 1, t.hands, cfg, t.time += .04, [&](std::size_t hand, float, float, float power) {
            pulses[hand] = power;
        });
    };
    frame();
    ++state.sequence;
    state.shot = true;
    frame();
    check(pulses[1] > 0 && !pulses[0], "gun recoil on the main hand");
    frame();
    check(!pulses[1], "the same frame never repeats a shot");
    state.charged = true;
    frame();
    check(pulses[1] > 0, "full charge");
    frame();
    check(!pulses[1], "holding full charge stays quiet");
    state.shot = state.charged = false;
    state.blocked = true;
    ++state.sequence;
    frame();
    check(pulses[0] > 0 && !pulses[1], "successful guard on off hand");
    using Kind = PortEvent::Kind;
    cfg.left_handed = true;
    std::array<PortEvent, 2> events{{{Kind::damage_dealt, 1, 25, 25, {}}, {Kind::critical_hit, 0, 0, 0, {}}}};
    feedback.observe(events, 1);
    frame();
    const float hit = pulses[0];
    events[1].slot = 1;
    feedback.observe(events, 1);
    frame();
    check(hit > 0 && pulses[0] > hit && !pulses[1], "only own critical hits yield stronger feedback");
    state.hp -= 10;
    frame();
    check(pulses[0] > 0 && pulses[1] > 0, "incoming blow felt in both hands");
    feedback.observe(events, 1);
    ++state.load;
    frame();
    check(!pulses[0] && !pulses[1], "new stage cancels pending feedback");
    feedback.observe(events, 1);
    cfg.haptics = false;
    frame();
    check(!pulses[0] && !pulses[1], "disabled haptics stay silent");
    cfg.haptics = true;
    frame();
    check(!pulses[0] && !pulses[1], "reenabling feedback has no backlog");
    feedback.observe(events, 1);
    t.hands[0].tracked = false;
    frame();
    check(!pulses[0] && !pulses[1], "lost tracking drops feedback");
}
} // namespace

int main() {
    try {
        test_strokes();
        test_idle();
        test_adjustments();
        test_interruptions();
        test_calibration();
        test_aim();
        test_gestures();
        test_haptics();
        test_interaction();
        test_holsters();
        test_dual_triggers();
    } catch (const std::exception& error) {
        std::cerr << "FAILED: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " VR swing checks passed\n";
    return 0;
}
