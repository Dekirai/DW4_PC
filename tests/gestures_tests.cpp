// The players' gestures (src/game/gestures.hpp): who shows what since when.
//
// Without game data: every way a gesture ends, the request that waits for the
// figure to stand, the limit, the same gesture again and another one, the
// lobby's rows, the members' messages in both directions.
// With the game data (argument 1 or DW4_TEST_DATA):
//  - the decisive check: the same pads with and without gestures (asked for,
//    their poses given to Engine::render every step) have the same net
//    fingerprint and the same motions, poses and combiner caches of every
//    action after every step, and the same canonical tick state at the
//    state-safe ones (never offline or in the lobby); offline and online,
//    alone, with two and four members (their own cameras), in a field and in
//    the lobby, with attacks, walks, a guard, the D-pad's weapon change and a
//    defeat that end the gestures;
//  - a picture made with empty overrides (two passes: Engine::render) equals
//    the one-pass picture item by item, the shadow casters too;
//  - while Wave shows, the weapon's parts are in neither, and the way back to
//    the idle has the length it should have; what an attack, the D-pad's weapon
//    change and a defeat do to a gesture.
// Argument 2: only the runs whose name contains it (development).
#include "gesture_pose.hpp"
#include "follow_camera.hpp"
#include "gl_renderer.hpp"
#include "gestures.hpp"
#include "ghost_figures.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/engine/tick_state.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {
using namespace dw4::engine;
using namespace dw4::game;
using dw4::PadSample;
namespace button = dw4::pad_button;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

enum Id { victory = 1, wave = 2, dance = 3, help = 8, rest = 9, fight_pose = 12 };

// ---------------------------------------------------------------------------
// Without game data: the figures are given by hand, no form's package exists
// (a gesture that ends by itself then takes three seconds).
// ---------------------------------------------------------------------------
GestureStanding standing() {
    GestureStanding s;
    s.present = s.control = s.alive = true;
    s.sequence = "SQ_WAIT";
    s.serial = s.life = 1;
    s.load = 1;
    s.species = 0;
    s.weapon = "w_first";
    s.idle_clip = "waitD";
    return s;
}

struct Bench {
    GhostFigures figures;
    Gestures gestures{figures};
    std::array<GestureStanding, 4> figure;
    std::uint64_t tick = 1000, frame = 5000;
    double now = 50;
    explicit Bench(const GesturePlace& place = {}) {
        figure.fill(standing());
        gestures.set_place(place);
    }
    void step(int count = 1) {
        for (int i = 0; i < count; ++i) {
            ++tick;
            ++frame;
            now += 1.0 / 60.0;
            for (int slot = 0; slot < 4; ++slot) {
                auto& f = figure[std::size_t(slot)];
                f.frame = frame;
                gestures.step(slot, f, tick, now);
            }
        }
    }
    // Into another sequence, or anew into the same.
    void sequence(const char* name, int slot = 0) {
        auto& f = figure[std::size_t(slot)];
        f.sequence = name;
        ++f.serial;
    }
    GestureAnswer ask(int id, int slot = 0) { return gestures.request(slot, id, now); }
    int id(int slot = 0) const { return gestures.shown(slot).id; }
    // The messages since the last call are exactly these.
    void told(const std::vector<GestureMessage>& expected, const std::string& what) {
        const auto messages = gestures.take_outgoing();
        std::string text;
        for (const auto& m : messages)
            text += " (" + std::to_string(m.slot) + " " + std::to_string(int(m.op)) + " " + std::to_string(m.id) + " @" + std::to_string(m.tick) + ")";
        check(messages == expected, what + ": told" + (text.empty() ? " nothing" : text) + " at tick " + std::to_string(tick));
    }
};

GesturePlace lobby_place() {
    GesturePlace place;
    place.lobby = true;
    return place;
}
GesturePlace online_place(int lead = 0) {
    GesturePlace place;
    place.limited = true;
    place.lead = lead;
    place.local = 0b0001;
    return place;
}

void answers() {
    {
        auto place = online_place();
        place.access = GestureAccess::online;
        Bench locked(place);
        check(locked.ask(128) == GestureAnswer::locked, "no grant");
        locked.gestures.apply_remote({1, GestureOp::by_itself, 129, locked.tick});
        locked.step(3);
        check(locked.id(1) == 129, "any online player sees another member's extra");
        place.access = GestureAccess::booster;
        Bench active(place);
        check(active.ask(131) == GestureAnswer::locked && active.ask(132) == GestureAnswer::locked, "the two staff gestures need a staff role");
        check(active.ask(130) == GestureAnswer::accepted, "a grant works without any visible symbol");
        active.step(3);
        check(active.id(0) == 130, "an extra runs on an ordinary form");
        place.access = GestureAccess::online;
        active.gestures.set_place(place);
        active.step(20);
        check(active.id(0) == 0 && active.ask(128) == GestureAnswer::locked, "revocation closes an extra and forbids another");
        place.access = GestureAccess::staff;
        Bench staff(place);
        check(staff.ask(132) == GestureAnswer::accepted, "staff can use Thunder Strike");
        staff.step(3);
        check(staff.id() == 132, "Thunder Strike begins");
        place.access = GestureAccess::booster;
        staff.gestures.set_place(place);
        staff.step(20);
        check(staff.id() == 0 && staff.ask(132) == GestureAnswer::locked && staff.ask(128) == GestureAnswer::accepted,
              "loss of staff rights drops only the exclusive gestures");
    }
    Bench b(online_place());
    for (const int id : {128, 129, 130, 131, 132}) check(b.ask(id) == GestureAnswer::locked, "an extra cannot be started offline");
    for (const int unknown : {0, -1, 13, 127, 133, 255, 1000}) check(b.ask(unknown) == GestureAnswer::unknown, "no gesture " + std::to_string(unknown));
    for (const int only : {9, 10, 11, 12}) check(b.ask(only) == GestureAnswer::lobby_only, "gesture " + std::to_string(only) + " outside the lobby");
    for (const int slot : {-1, 1, 2, 3, 4}) check(b.ask(wave, slot) == GestureAnswer::no_figure, "slot " + std::to_string(slot) + " is not this machine's");
    check(b.id() == 0 && b.gestures.wait_left(b.now) == 0, "none of these costs anything");
    b.step();
    b.told({}, "nor is it told to anybody");

    check(b.ask(wave) == GestureAnswer::accepted && b.id() == 0, "accepted: it starts at the next step");
    b.step();
    const auto first = b.gestures.shown(0);
    check(first.id == wave && !first.up, "the figure stands: Wave shows");
    b.told({{0, GestureOp::by_itself, wave, b.tick}}, "Wave starts");
    int steps = 1;
    for (; b.id() == wave && steps < 400; ++steps) b.step();
    check(steps > 60 && steps < 400, "it ends by itself (" + std::to_string(steps) + " steps)");
    b.told({}, "every machine sees that end itself");
    b.step(20);
    check(b.ask(wave) == GestureAnswer::accepted, "again");
    b.step();
    check(b.id() == wave && b.gestures.shown(0).serial != first.serial, "the same gesture again has another serial");
}

struct Ending {
    const char* name;
    std::function<void(Bench&)> act;
};

// The extra form shares the clock with other members, but draws its own takes.
void extra_form() {
    constexpr int kuzuhamon = 16;
    Bench b(online_place());
    b.figures.set_extra([](auto&&...) {});
    b.figure[0].species = kuzuhamon;
    b.figure[1].species = kuzuhamon;
    b.step();
    check(b.ask(wave) == GestureAnswer::accepted, "an extra form can wave");
    const auto at = b.tick + 1;
    b.gestures.apply_remote({1, GestureOp::by_itself, wave, b.tick + 1});
    b.step(3);
    const auto spots = b.gestures.extra_poses();
    check(b.id() == wave && b.id(1) == wave && spots[0].id == wave && spots[1].id == wave && spots[0].frame == spots[1].frame,
          "the local and remote forms share the wave timeline");
    b.told({{0, GestureOp::by_itself, wave, at}}, "the extra form");
    b.step(maid_gesture_frames(wave) + kGestureEndBlend);
    check(!b.id() && !b.id(1) && !b.gestures.extra_poses()[0].id, "both waves faded out on their own");
    b.figure[0].species = 0;
    b.step();
    check(b.ask(dance) == GestureAnswer::accepted, "another form has them");
    b.step(2);
    check(b.id() == dance, "it shows");
    b.figure[0].species = kuzuhamon;
    b.step();
    check(b.id() == 0, "the change into the extra form ends it");
}

void endings() {
    const Ending all[] = {
        {"a walk", [](Bench& b) { b.sequence("SQ_WALK"); }},
        {"a short walk between two looks", [](Bench& b) { b.figure[0].serial += 2; }},
        {"an attack", [](Bench& b) { b.sequence("SQ_ATTACK"); }},
        {"a guard", [](Bench& b) { b.sequence("SQ_GUARD"); }},
        {"a jump", [](Bench& b) { b.sequence("SQ_JUMP"); }},
        {"a hit", [](Bench& b) { b.sequence("SQ_DAMAGE"); }},
        {"a defeat", [](Bench& b) { b.figure[0].alive = false; }},
        {"a talk, a scene or a window", [](Bench& b) { b.figure[0].control = false; }},
        {"a quick panel", [](Bench& b) { b.figure[0].panel = true; }},
        {"another weapon in the hand", [](Bench& b) { b.figure[0].weapon = "w_second"; }},
        {"another form", [](Bench& b) { b.figure[0].species = 6; }},
        {"a new life", [](Bench& b) { ++b.figure[0].life; }},
        {"no figure", [](Bench& b) { b.figure[0].present = false; }},
        {"a stage load", [](Bench& b) { ++b.figure[0].load; }},
        {"a loaded state", [](Bench& b) { b.frame -= 300; }},
        {"a skipped step", [](Bench& b) { ++b.frame; }},
    };
    for (const auto& ending : all)
        for (const int id : {int(wave), int(dance), int(help)}) {
            const std::string what = std::string(ending.name) + " ends gesture " + std::to_string(id);
            Bench b;
            check(b.ask(id) == GestureAnswer::accepted, what);
            b.step(20);
            check(b.id() == id, what + ": it shows before");
            (void)b.gestures.take_outgoing();
            ending.act(b);
            b.step();
            check(b.id() == 0, what);
            // A staying one is told: the others end it themselves in a field,
            // but whoever joins later must not get it any more.
            if (id == wave) b.told({}, what);
            else b.told({{0, GestureOp::stop, id, b.tick}}, what);
            b.step(30);
            check(b.id() == 0, what + " for good");
            b.told({}, what + ", told once");
        }
    // What does not end it: the idle's own clips, another player's walk.
    Bench b;
    (void)b.ask(dance);
    b.step(10);
    b.figure[0].idle_clip = "waitA";
    b.sequence("SQ_WALK", 1);
    b.step(600);
    check(b.id() == dance, "nothing else ends a staying gesture");
}

void requests() {
    // It waits until the figure stands.
    Bench b;
    b.sequence("SQ_WALK");
    b.step(5);
    check(b.ask(wave) == GestureAnswer::accepted, "asked for while walking");
    b.step(Gestures::kRequestSteps / 2);
    check(b.id() == 0, "nothing while he walks");
    b.told({}, "nothing yet");
    b.sequence("SQ_WAIT");
    b.step();
    check(b.id() == wave, "it starts as soon as he stands");
    b.told({{0, GestureOp::by_itself, wave, b.tick}}, "told only when it starts, with that tick");
    check(!b.gestures.take_note(), "no line about it");

    // ... but not for ever; its token comes back.
    Bench late(online_place());
    late.sequence("SQ_WALK");
    late.step(5);
    for (int i = 0; i < Gestures::kBurst; ++i) {
        check(late.ask(wave) == GestureAnswer::accepted, "asked for while walking");
        late.step(Gestures::kRequestSteps - 1);
        check(!late.gestures.take_note(), "still waiting");
        late.step();
        check(late.gestures.take_note() == std::optional<std::string>("Stand still to use a gesture."), "too long: the player hears why");
        check(!late.gestures.take_note(), "once");
    }
    late.sequence("SQ_WAIT");
    late.step(30);
    check(late.id() == 0, "it does not come later");
    late.told({}, "nothing was told");
    for (int i = 0; i < Gestures::kBurst; ++i) {
        check(late.ask(i % 2 ? victory : wave) == GestureAnswer::accepted, "and cost nothing");
        late.step();
    }
    check(late.ask(wave) == GestureAnswer::wait, "three at once, not more");

    // Another choice takes the place of one that waits, for the same token.
    Bench other(online_place());
    other.sequence("SQ_WALK");
    other.step();
    for (const int id : {1, 2, 4, 5, 6, 7}) check(other.ask(id) == GestureAnswer::accepted, "a new choice while waiting");
    other.gestures.stop(0);
    for (int i = 0; i < Gestures::kBurst; ++i) {
        other.sequence("SQ_WAIT");
        check(other.ask(i % 2 ? victory : wave) == GestureAnswer::accepted, "the token came back with the stop");
        other.step();
    }
    check(other.ask(dance) == GestureAnswer::wait, "and only that one");
}

void limit() {
    Bench b(online_place());
    b.step();
    const int ids[] = {wave, victory, dance};
    for (const int id : ids) {
        check(b.ask(id) == GestureAnswer::accepted, "three at once");
        b.step();
    }
    check(b.id() == dance, "the last one shows");
    check(b.ask(wave) == GestureAnswer::wait, "a fourth waits");
    const double left = b.gestures.wait_left(b.now);
    check(left > 2.8 && left <= Gestures::kRefillSeconds, "for three seconds (" + std::to_string(left) + ")");
    // To stop is free.
    check(b.ask(dance) == GestureAnswer::stopped, "the same staying gesture again: stopped, also with an empty bucket");
    b.step();
    check(b.id() == 0 && b.ask(dance) == GestureAnswer::wait, "stopped; to start it again costs");
    b.step(int(left * 60) - 5);
    check(b.ask(wave) == GestureAnswer::wait, "not yet");
    b.step(10);
    check(b.gestures.wait_left(b.now) == 0 && b.ask(wave) == GestureAnswer::accepted, "one more after three seconds");
    check(b.ask(wave) == GestureAnswer::accepted, "the same one while it waits for the step: nothing new");
    b.step();
    check(b.ask(victory) == GestureAnswer::wait, "only one");
    b.gestures.clear();
    check(b.gestures.wait_left(b.now) > 0, "a new engine does not fill the bucket");
    b.now += 100;
    b.step();
    for (const int id : ids) {
        check(b.ask(id) == GestureAnswer::accepted, "never more than three saved up");
        b.step();
    }
    check(b.ask(wave) == GestureAnswer::wait, "after any time");
    // Offline there is no limit.
    b.gestures.set_place({});
    check(b.gestures.wait_left(b.now) == 0, "offline");
    for (int i = 0; i < 20; ++i) {
        check(b.ask(i % 2 ? victory : wave) == GestureAnswer::accepted, "offline as many as he likes");
        b.step();
    }
}

void again_and_another() {
    Bench b;
    (void)b.ask(help);
    b.step(30);
    const auto lying = b.gestures.shown(0);
    (void)b.gestures.take_outgoing();
    check(b.ask(help) == GestureAnswer::stopped, "Help! again: he gets up");
    b.step();
    b.told({{0, GestureOp::stop, help, b.tick}}, "getting up");
    const auto up = b.gestures.shown(0);
    check(up.id == help && up.up && up.serial == lying.serial, "it shows while he gets up");
    int steps = 0;
    for (; b.id() == help && steps < 300; ++steps) b.step();
    check(steps > 5 && steps < 300, "then he stands");
    b.told({}, "told once");
    // While he gets up: the same one again starts it anew.
    (void)b.ask(help);
    b.step(30);
    (void)b.ask(help);
    b.step();
    check(b.gestures.shown(0).up && b.ask(help) == GestureAnswer::accepted, "again while he gets up");
    b.step();
    check(b.id() == help && !b.gestures.shown(0).up, "down again");

    // One without a get-up goes over into the idle at once, one that ends by
    // itself too (Gestures::stop).
    Bench plain;
    (void)plain.ask(dance);
    plain.step(30);
    (void)plain.gestures.take_outgoing();
    plain.gestures.stop(0);
    plain.step();
    check(plain.id() == 0, "Dance stopped");
    plain.told({{0, GestureOp::stop, dance, plain.tick}}, "Dance stopped");
    plain.gestures.stop(0);
    plain.step();
    plain.told({}, "nothing to stop");
    (void)plain.ask(wave);
    plain.step(30);
    plain.gestures.stop(0);
    plain.step();
    check(plain.id() == 0, "Wave stopped");

    // Another one takes its place: one message, no stop between.
    Bench c;
    (void)c.ask(dance);
    c.step(30);
    (void)c.gestures.take_outgoing();
    check(c.ask(wave) == GestureAnswer::accepted, "Wave during Dance");
    c.step();
    check(c.id() == wave, "Wave takes Dance's place");
    c.told({{0, GestureOp::by_itself, wave, c.tick}}, "Wave takes Dance's place");
}

void announced() {
    // With others in the instance a start lies some steps ahead.
    Bench b(online_place(6));
    b.step();
    (void)b.ask(dance);
    b.step();
    const auto start = b.tick + 6;
    b.told({{0, GestureOp::stays, dance, start}}, "announced");
    check(b.ask(dance) == GestureAnswer::accepted, "announced already: nothing new");
    while (b.tick + 1 < start) {
        b.step();
        check(b.id() == 0, "not before its tick");
    }
    b.step();
    check(b.id() == dance, "at its tick");
    // The next one: until then this one goes on.
    (void)b.ask(wave);
    b.step();
    b.told({{0, GestureOp::by_itself, wave, b.tick + 6}}, "Wave announced");
    b.step(5);
    check(b.id() == dance, "Dance goes on until then");
    b.step();
    check(b.id() == wave, "then Wave");
    b.told({}, "no stop between");

    // He walks before it starts: no machine shows it.
    Bench walks(online_place(6));
    walks.step();
    (void)walks.ask(help);
    walks.step();
    (void)walks.gestures.take_outgoing();
    walks.step(3);
    walks.sequence("SQ_WALK");
    walks.step(2);
    walks.told({}, "nothing before its tick");
    walks.step();
    check(walks.id() == 0, "he walks: it does not start");
    walks.told({{0, GestureOp::stop, help, walks.tick}}, "a staying one that was announced is taken back");
    walks.sequence("SQ_WAIT");
    walks.step(30);
    check(walks.id() == 0, "nor later");

    // Stopped before it starts.
    Bench stopped(online_place(6));
    stopped.step();
    (void)stopped.ask(dance);
    stopped.step();
    (void)stopped.gestures.take_outgoing();
    stopped.gestures.stop(0);
    stopped.step();
    stopped.told({{0, GestureOp::stop, dance, stopped.tick}}, "stopped before it starts");
    stopped.step(20);
    check(stopped.id() == 0, "it never starts");

    // A staying one ends while the next is announced: that message is the
    // newest already, a stop after it would take it back.
    Bench two(online_place(6));
    two.step();
    (void)two.ask(dance);
    two.step(20);
    (void)two.ask(wave);
    two.step();
    (void)two.gestures.take_outgoing();
    two.figure[0].serial += 2; // a short walk
    two.step();
    check(two.id() == 0, "the walk ends Dance");
    two.told({}, "no stop behind Wave's start");
    two.step(5);
    check(two.id() == wave, "he stands at Wave's tick");
}

void lobby_rows() {
    Bench b(lobby_place());
    for (const int id : {9, 10, 11, 12}) {
        check(b.ask(id) == GestureAnswer::accepted, "in the lobby");
        b.step(5);
        check(b.id() == id, "lobby gesture " + std::to_string(id));
    }
    b.gestures.clear();
    // Left before it could start.
    b.sequence("SQ_WALK");
    b.step();
    (void)b.ask(rest);
    b.gestures.set_place({});
    b.sequence("SQ_WAIT");
    b.step(5);
    check(b.id() == 0 && !b.gestures.take_note(), "not in a field");
    // A member's: in a field it would look like a status.
    auto place = online_place();
    Bench field(place);
    field.step(5);
    field.gestures.apply_remote({1, GestureOp::stays, rest, field.tick});
    field.step();
    check(field.id(1) == 0, "a member's Rest in a field is ignored");
    place.lobby = true;
    field.gestures.set_place(place);
    field.gestures.apply_remote({1, GestureOp::stays, rest, field.tick});
    field.step();
    check(field.id(1) == rest, "and shown in a hub");
}

void members() {
    Bench b(online_place());
    b.step(50);
    // At its tick.
    b.gestures.apply_remote({1, GestureOp::by_itself, wave, b.tick + 10});
    b.step(9);
    check(b.id(1) == 0, "a step still to come is waited for");
    b.step();
    check(b.id(1) == wave && b.id(0) == 0 && b.id(2) == 0, "and shown at that tick");
    b.told({}, "a member's gesture is not told back");
    // Late: in its middle; over already: not at all.
    b.gestures.apply_remote({2, GestureOp::by_itself, wave, b.tick - 20});
    b.gestures.apply_remote({3, GestureOp::by_itself, wave, b.tick - 1000});
    b.step();
    check(b.id(2) == wave && b.id(3) == 0, "a late one shows, one that is over does not");
    // The newest message of a member counts.
    b.gestures.apply_remote({3, GestureOp::by_itself, victory, b.tick + 5});
    b.gestures.apply_remote({3, GestureOp::stays, dance, b.tick + 8});
    b.step(6);
    check(b.id(3) == 0, "the older one is gone");
    b.step(2);
    check(b.id(3) == dance, "the newest shows");
    b.gestures.apply_remote({3, GestureOp::stop, dance, b.tick + 3});
    b.step(2);
    check(b.id(3) == dance, "a stop has its tick too");
    b.step();
    check(b.id(3) == 0, "stopped");
    b.gestures.apply_remote({3, GestureOp::stays, dance, b.tick + 5});
    b.gestures.apply_remote({3, GestureOp::stop, dance, b.tick + 4});
    b.step(20);
    check(b.id(3) == 0, "a stop takes back a start still to come");
    // Help! gets up at a stop.
    b.gestures.apply_remote({3, GestureOp::stays, help, b.tick});
    b.step(30);
    b.gestures.apply_remote({3, GestureOp::stop, help, b.tick});
    b.step();
    check(b.id(3) == help && b.gestures.shown(3).up, "Help! gets up at its stop");
    // The simulation ends a member's gesture without a message.
    b.gestures.apply_remote({2, GestureOp::stays, dance, b.tick});
    b.step(5);
    b.sequence("SQ_DAMAGE", 2);
    b.step();
    check(b.id(2) == 0, "a hit ends a member's gesture");
    b.told({}, "without a message from here");

    // The figure left SQ_WAIT since that tick.
    b.sequence("SQ_WAIT", 2);
    b.step(5);
    const auto stood = b.tick - 4; // the first tick he stood
    b.gestures.apply_remote({2, GestureOp::stays, dance, stood - 1});
    b.step(3);
    check(b.id(2) == 0, "he moved since then: it is over on every machine");
    b.gestures.apply_remote({2, GestureOp::stays, dance, stood});
    b.step();
    check(b.id(2) == dance, "from the tick he stood on it counts");
    b.sequence("SQ_WALK", 2);
    b.step(3);
    b.gestures.apply_remote({2, GestureOp::stays, dance, b.tick});
    b.step(3);
    check(b.id(2) == 0, "he does not stand");
    b.sequence("SQ_WAIT", 2);
    b.step(3);
    check(b.id(2) == 0, "a member's start does not wait for him to stand");

    // Nonsense and echoes.
    b.gestures.clear();
    b.gestures.apply_remote({0, GestureOp::stays, dance, b.tick});
    b.gestures.apply_remote({1, GestureOp::stays, 77, b.tick});
    b.gestures.apply_remote({2, GestureOp::stays, 130, b.tick});
    b.gestures.apply_remote({3, GestureOp(9), dance, b.tick});
    b.gestures.apply_remote({4, GestureOp::stays, dance, b.tick});
    b.gestures.apply_remote({-1, GestureOp::stays, dance, b.tick});
    b.step(3);
    for (int slot = 0; slot < 4; ++slot) check(b.id(slot) == 0, "ignored: an own slot, an unknown gesture, an extra, an unknown word, no slot");
}

// After a lost connection or a lifted block the relay says again what stays:
// with its first tick, so what shows already must not begin anew.
void told_again() {
    const auto place = online_place(kGestureLead);
    Bench b(place);
    b.step(10);
    const GestureMessage dances{1, GestureOp::stays, dance, b.tick + 3};
    b.gestures.apply_remote(dances);
    b.step();
    b.gestures.apply_remote(dances); // (it waits for its tick already)
    b.step(40);
    const auto shown = b.gestures.shown(1);
    check(shown.id == dance, "a member dances");
    b.gestures.apply_remote(dances);
    b.step(3);
    check(b.gestures.shown(1) == shown, "the same start again: it goes on, it does not begin anew");
    // Another start of the same gesture is one.
    b.gestures.apply_remote({1, GestureOp::stays, dance, b.tick});
    b.step();
    check(b.id(1) == dance && b.gestures.shown(1).serial != shown.serial, "a later start of the same gesture begins it anew");
    // Taken back (a block), then told again: it stands in its middle.
    b.gestures.apply_remote({1, GestureOp::stop, 0, b.tick});
    b.step(40);
    check(b.id(1) == 0, "nothing stays");
    b.gestures.apply_remote(dances);
    b.step();
    check(b.id(1) == dance, "told again after a stop: it shows again");
    // It walked: the same message is over, however often it comes.
    b.sequence("SQ_WALK", 1);
    b.step(5);
    b.sequence("SQ_WAIT", 1);
    b.step(5);
    b.gestures.apply_remote(dances);
    b.step(5);
    check(b.id(1) == 0, "it walked since then: it stays over");
    // Help! while it gets up: the newest word is that it stays.
    const GestureMessage helps{2, GestureOp::stays, help, b.tick};
    b.gestures.apply_remote(helps);
    b.step(60);
    b.gestures.apply_remote({2, GestureOp::stop, help, b.tick});
    b.step(5);
    check(b.gestures.shown(2).up, "Help! gets up");
    b.gestures.apply_remote(helps);
    b.step();
    check(b.id(2) == help && !b.gestures.shown(2).up, "told again while it gets up: it lies there again");
    b.told({}, "nothing of it is told back");
}

void joiner() {
    // The message is there before the first own step; the member dances long since.
    Bench b(online_place());
    b.gestures.apply_remote({1, GestureOp::stays, dance, b.tick - 800});
    b.step();
    check(b.id(1) == dance, "a joiner sees who dances already");
    // Also when the figure comes some steps later.
    Bench slow(online_place());
    slow.figure[1].present = false;
    slow.step(20);
    slow.figure[1].present = true;
    slow.gestures.apply_remote({1, GestureOp::stays, help, slow.tick - 800});
    slow.step();
    check(slow.id(1) == help, "also when the figure came later");
    // A joiner far behind the others: it waits for its tick, without a limit.
    Bench behind(online_place());
    behind.step();
    behind.gestures.apply_remote({1, GestureOp::stays, help, behind.tick + 3000});
    behind.step(2999);
    check(behind.id(1) == 0, "far ahead");
    behind.step();
    check(behind.id(1) == help, "and then at its tick");

    // Over a stage load a start behind the load stays, what shows does not.
    Bench load(online_place());
    load.step(10);
    load.gestures.apply_remote({1, GestureOp::stays, dance, load.tick});
    load.step(5);
    check(load.id(1) == dance, "before the load");
    load.gestures.apply_remote({1, GestureOp::stays, help, load.tick + 40});
    load.step();
    for (auto& f : load.figure) {
        ++f.load;
        f.present = false;
    }
    load.step(20);
    check(load.id(1) == 0, "the load ends it");
    for (auto& f : load.figure) f.present = true;
    load.gestures.apply_remote({2, GestureOp::stays, dance, load.tick - 30});
    load.step(3);
    check(load.id(2) == 0, "a message from before the load is late: the load ended it");
    load.step(17);
    check(load.id(1) == help, "the start behind it comes at its tick");

    // A loaded state: a message that was waiting belongs to the old run.
    Bench state(online_place());
    state.step(10);
    state.gestures.apply_remote({1, GestureOp::stays, dance, state.tick + 5});
    state.step();
    state.frame -= 200;
    state.step(20);
    check(state.id(1) == 0, "a message from before the jump is gone");

    // Another numbering of the ticks (another visit): what shows goes on.
    Bench visit(online_place());
    visit.step(10);
    visit.gestures.apply_remote({1, GestureOp::stays, dance, visit.tick});
    visit.step(5);
    visit.gestures.apply_remote({2, GestureOp::stays, dance, visit.tick + 10});
    visit.step();
    visit.tick = 7;
    visit.step(30);
    check(visit.id(1) == dance && visit.id(2) == 0, "another numbering: only the waiting message is meaningless");
}

void places() {
    Bench b(online_place());
    auto place = online_place();
    b.step(5);
    (void)b.ask(dance);
    b.gestures.apply_remote({1, GestureOp::stays, dance, b.tick});
    b.step(5);
    check(b.id(0) == dance && b.id(1) == dance, "both dance");
    place.show_others = false;
    b.gestures.set_place(place);
    b.step(5);
    check(b.id(0) == dance && b.id(1) == 0, "the others' gestures are not shown");
    place.show_others = true;
    b.gestures.set_place(place);
    check(b.id(1) == dance, "but they went on");
    // Everything at once.
    (void)b.gestures.take_outgoing();
    (void)b.ask(victory);
    b.gestures.apply_remote({2, GestureOp::stays, dance, b.tick + 2});
    const auto serial = b.gestures.shown(0).serial;
    b.gestures.clear();
    b.told({}, "clear() tells nothing");
    b.step(10);
    for (int slot = 0; slot < 4; ++slot) check(b.id(slot) == 0, "clear() drops what shows and what waits");
    b.told({}, "nothing comes after it");
    b.now += 100;
    (void)b.ask(dance);
    b.step();
    check(b.id(0) == dance && b.gestures.shown(0).serial != serial, "the serials go on");
    check(b.gestures.shown(-1).id == 0 && b.gestures.shown(4).id == 0, "no slot");
}

void wheel_allowed() {
    auto s = standing();
    check(gesture_wheel_allowed(s), "he stands");
    s.sequence = "SQ_WALK";
    check(gesture_wheel_allowed(s), "he walks");
    s.sequence = "SQ_ATTACK";
    check(!gesture_wheel_allowed(s), "not in an attack");
    const std::function<void(GestureStanding&)> no[] = {
        [](GestureStanding& x) { x.present = false; }, [](GestureStanding& x) { x.alive = false; },
        [](GestureStanding& x) { x.control = false; }, [](GestureStanding& x) { x.panel = true; },
    };
    for (const auto& change : no) {
        s = standing();
        change(s);
        check(!gesture_wheel_allowed(s), "no figure, a defeat, no control, a panel");
    }
    // An engine without a stage: nobody stands, nothing shows.
    Engine empty{dw4::MountedResources{}};
    GhostFigures figures;
    Gestures gestures(figures);
    for (int slot = -1; slot <= 4; ++slot) check(!gesture_standing(empty, slot).present, "nobody before the first stage");
    gestures.after_step(empty, 1, 0);
    check(gestures.overrides(empty) == nullptr, "no poses either");
}

// ---------------------------------------------------------------------------
// With game data
// ---------------------------------------------------------------------------
struct Scene {
    std::string name;
    std::string stage;
    int players = 1;
    bool online = false;
};

const std::array<const char*, 4> kForms{"p_agumon", "p_dorumon", "p_wargrey", "p_girumon"};
const std::array<int, 4> kSpecies{0, 3, 6, 2};

constexpr int kCycle = 260; // steps of a round of the script
constexpr int kRounds = 5;  // one way to end a gesture each
constexpr int kAsk = 30, kSecond = 50, kEnd = 70, kWalk = 200, kBlow = 232;
// After the last round, in a field: slot 0 falls while its second gesture shows.
constexpr int kFall = kCycle * kRounds + 75, kLength = kFall + 40;

// The script: a player stands, is asked for a gesture (the run with gestures
// only), and something ends it, or nothing; then he walks and attacks. The
// pads are a function of the step alone, so both runs have the same.
struct Moment {
    int round = 0, step = 0;
};
Moment moment(int n, int slot) {
    n += 37 * slot;
    return {(n / kCycle + slot) % kRounds, n % kCycle};
}
PadSample pad(int n, int slot) {
    PadSample p;
    p.connected = true;
    if (n < 0) return p;
    const auto [round, k] = moment(n, slot);
    static constexpr float way[4][2] = {{0, 0.8f}, {0.8f, 0}, {0, -0.8f}, {-0.8f, 0}};
    const auto walk = [&](int to) {
        p.left.x = way[to & 3][0];
        p.left.y = way[to & 3][1];
    };
    if (k >= kEnd && k < kEnd + 3) {
        if (round == 1) p.buttons = button::a;
        if (round == 3) p.buttons = button::x;
    }
    if (round == 2 && k >= kEnd && k < kEnd + 6) walk(slot);
    if (round == 3 && k >= kEnd + 40 && k < kEnd + 60) p.buttons = button::r;
    if (round == 4 && k >= kEnd && k < kEnd + 2) p.buttons = button::right;
    if (k >= kWalk && k < kWalk + 25) walk(n / kCycle + slot);
    if (k >= kBlow && k < kBlow + 3) p.buttons = k % 2 ? button::b : button::a;
    return p;
}
int gesture_of(int round, bool lobby) {
    static constexpr int field[kRounds] = {wave, dance, help, 6, 4}, hub[kRounds] = {rest, 10, 11, fight_pose, dance};
    return lobby ? hub[round] : field[round];
}

// A defeat as in a fight: no HP left (GAMERAM ADDHP, absolute 0), then the
// death sequence.
void defeat(Engine& engine, int slot) {
    const Messenger::PortOnly port_only(engine.messenger());
    Packet hp, dead;
    hp.ints = {slot, 0, 0, 0};
    engine.messenger().send(engine, "GAMERAM", std::nullopt, 0, "ADDHP", hp);
    const std::string digimon = engine.get<GameSystem>()->players[std::size_t(slot)].digimon;
    engine.messenger().send(engine, "PLAYER", std::string_view(digimon), slot, "SQ_DEAD", dead);
}

// What the actions keep from one step to the next of their motions: the net
// fingerprint has nothing of it, and there is no tick state offline and in the
// lobby. A picture that wrote it would show only later, in a hit box or in
// the pose a MOTIONSET bakes. (The peeked pose is a picture's own.)
std::uint64_t action_state(Engine& engine) {
    const auto* actions = engine.get<ActionManager>();
    if (!actions) return 0;
    std::uint64_t h = 0;
    const auto bytes = [&h](const void* data, std::size_t size) { h = xxh64({static_cast<const std::uint8_t*>(data), size}, h ^ size); };
    const auto number = [&bytes](auto value) { bytes(&value, sizeof value); };
    const auto text = [&bytes](std::string_view value) { bytes(value.data(), value.size()); };
    const auto matrices = [&bytes](const std::vector<Mat4>& values) { bytes(values.data(), values.size() * sizeof(Mat4)); };
    const auto timer = [&number](const NodeTimer& t) {
        number(t.scale);
        number(t.bias);
        number(t.end);
        number(t.saved_world);
        number(t.cached_frames);
        number(t.previous);
    };
    for (const auto& row : engine.messenger().rows()) {
        const auto* ram = row.category == "ACTION" && row.name ? actions->find(*row.name, row.index) : nullptr;
        if (!ram) continue;
        const auto& m = ram->motion;
        text(m.clip);
        number(m.clock.speed);
        number(m.clock.base);
        number(m.fresh);
        number(m.blend);
        number(m.blend_start);
        text(m.previous_clip);
        number(m.previous_clock.speed);
        number(m.previous_clock.base);
        number(m.previous_fresh);
        matrices(m.previous_pose);
        number(m.hidden);
        matrices(ram->pose.bone_world);
        number(ram->pose_time);
        matrices(ram->locals);
        matrices(ram->combiner_cache);
        matrices(ram->traversed.bone_world);
        number(ram->traversed_time);
        timer(ram->node_clock);
        for (const auto& [name, t] : ram->timers) {
            text(name);
            timer(t);
        }
        if (ram->database)
            for (const auto& [name, loop] : ram->database->loops()) {
                text(name);
                number(loop);
            }
    }
    return h;
}

// A picture, comparable with a later one of the same engine. (The particles'
// geometry is made anew for each picture in the same object: the contents
// are noted here, everything else is by value or stays.)
struct Shot {
    std::vector<DrawItem> items;
    std::vector<std::uint64_t> geometry, casters, receivers; // the contents' hashes
    ShadowFrame shadow;
    FrameCamera camera;
    Vec4f clear{};
};
struct Contents {
    std::unordered_map<const GeometryData*, std::pair<std::uint64_t, std::uint64_t>> known; // serial, hash
    int made_anew = 0; // geometries that changed since the last look (particles)
    std::uint64_t operator()(const GeometryData* g) {
        if (!g) return 0;
        auto& entry = known[g];
        if (entry.first == g->serial.value) return entry.second;
        made_anew += entry.first ? 1 : 0;
        std::uint64_t h = g->weight_count;
        const auto add = [&h](const auto& values) {
            h = xxh64({reinterpret_cast<const std::uint8_t*>(values.data()), values.size() * sizeof(values[0])}, h + values.size());
        };
        add(g->positions);
        add(g->normals);
        add(g->colors);
        add(g->texcoords);
        add(g->weights);
        add(g->blend_indices);
        add(g->indices);
        entry = {g->serial.value, h};
        return h;
    }
    std::vector<std::uint64_t> operator()(const std::vector<DrawItem>& items) {
        std::vector<std::uint64_t> out;
        out.reserve(items.size());
        for (const auto& item : items) out.push_back((*this)(item.geometry));
        return out;
    }
};
Shot shoot(Engine& engine, Contents& contents, const PictureOverrides* overrides) {
    Shot shot;
    engine.render(shot.items, shot.camera, shot.clear, &shot.shadow, overrides);
    shot.geometry = contents(shot.items);
    shot.casters = contents(shot.shadow.casters);
    shot.receivers = contents(shot.shadow.receivers);
    return shot;
}

template <class T> bool same(const T& a, const T& b) { return std::memcmp(&a, &b, sizeof(T)) == 0; } // (plain numbers without padding only)
template <class T> bool same(const std::optional<T>& a, const std::optional<T>& b) { return a.has_value() == b.has_value() && (!a || same(*a, *b)); }

// The first thing that differs between two items ("" none).
std::string difference(const DrawItem& a, const DrawItem& b) {
    if (a.node != b.node) return "node";
    if (a.geometry != b.geometry) return "geometry";
    if (!same(a.model, b.model)) return "model matrix";
    if (a.layer != b.layer) return "layer";
    if (!a.palette != !b.palette) return "palette";
    if (a.palette && (a.palette->size() != b.palette->size() ||
                      std::memcmp(a.palette->data(), b.palette->data(), a.palette->size() * sizeof(Mat4)) != 0))
        return "palette matrices";
    if (a.instance != b.instance) return "instance";
    if (a.phase != b.phase || a.texture_phase != b.texture_phase) return "phase";
    if (a.sequence_time != b.sequence_time || a.texture_sequence_time != b.texture_sequence_time) return "sequence time";
    const auto &s = a.state, &t = b.state;
    if (s.texture != t.texture || s.texture_enabled != t.texture_enabled || !same(s.texture_matrix, t.texture_matrix) ||
        s.texcoord_source != t.texcoord_source)
        return "texture";
    if (s.blend_enabled != t.blend_enabled || s.blend_src != t.blend_src || s.blend_dst != t.blend_dst) return "blend";
    if (s.alpha_test != t.alpha_test || s.alpha_func != t.alpha_func || !same(s.alpha_ref, t.alpha_ref)) return "alpha test";
    if (s.depth_test != t.depth_test || s.depth_write != t.depth_write || s.depth_func != t.depth_func) return "depth";
    if (s.cull_enabled != t.cull_enabled || s.cull_mode != t.cull_mode) return "cull face";
    if (s.lighting != t.lighting || s.lights != t.lights) return "lights";
    if (!same(s.color, t.color) || !same(s.modulate, t.modulate)) return "colour";
    if (!same(s.diffuse, t.diffuse) || !same(s.ambient, t.ambient) || !same(s.emission, t.emission)) return "material";
    if (s.fog != t.fog || s.fog_params != t.fog_params) return "fog";
    if (!same(s.projection, t.projection) || !same(s.view, t.view) || !same(s.viewport, t.viewport)) return "camera";
    if (s.color_write != t.color_write || s.vertex_blend != t.vertex_blend) return "colour write";
    return {};
}
std::string difference(const std::vector<DrawItem>& a, const std::vector<std::uint64_t>& a_geometry, const std::vector<DrawItem>& b,
                       const std::vector<std::uint64_t>& b_geometry) {
    for (std::size_t i = 0; i < a.size() && i < b.size(); ++i) {
        auto what = difference(a[i], b[i]);
        if (what.empty() && a_geometry[i] != b_geometry[i]) what = "geometry's contents";
        if (!what.empty())
            return "item " + std::to_string(i) + " of " + std::to_string(a.size()) + " (" + (a[i].node ? a[i].node->name : std::string("?")) + "): " + what;
    }
    return a.size() == b.size() ? std::string() : std::to_string(a.size()) + " and " + std::to_string(b.size()) + " items";
}
std::string difference(const Shot& a, const Shot& b) {
    if (const auto what = difference(a.items, a.geometry, b.items, b.geometry); !what.empty()) return what;
    if (!same(a.camera.view, b.camera.view) || !same(a.camera.projection, b.camera.projection) || !same(a.clear, b.clear)) return "the camera";
    if (a.shadow.active != b.shadow.active) return "the shadow";
    if (!a.shadow.active) return {};
    if (!same(a.shadow.light_view, b.shadow.light_view) || !same(a.shadow.light_projection, b.shadow.light_projection) ||
        !same(a.shadow.factor, b.shadow.factor))
        return "the shadow's light";
    if (const auto what = difference(a.shadow.casters, a.casters, b.shadow.casters, b.casters); !what.empty()) return "a shadow caster, " + what;
    if (const auto what = difference(a.shadow.receivers, a.receivers, b.shadow.receivers, b.receivers); !what.empty()) return "a shadow receiver, " + what;
    return {};
}

void camera_controls() {
    camera_detail::LookPointer pointer;
    dw4::HostPadInput pad1{};
    pad1.c_stick = {.08f, -.04f};
    check(!pointer.capture(0, true, false, false, pad1, {1, 0}), "a tiny mouse twitch leaves the pad in charge");
    check(pointer.capture(.1, true, false, false, pad1, {2, 0}), "slow mouse movement takes over from an idle pad");
    check(pointer.capture(.2, true, false, false, pad1, {}), "stick drift does not release the mouse");
    check(!pointer.capture(.3, true, false, true, pad1, {4, 0}), "player one's pad takes back control");
    check(!pointer.capture(.31, true, false, false, pad1, {200, 80}), "restoring the cursor cannot recapture it");
    pad1.stick.x = .8f;
    check(!pointer.capture(.6, true, false, false, pad1, {4, 0}), "a steady held stick keeps control");
    pad1 = {};
    check(pointer.capture(.9, true, false, false, pad1, {0, 3}), "moving the mouse takes it back");
    check(!pointer.capture(1, false, true, false, pad1, {4, 4}), "the UI releases the pointer even on the keyboard");
    check(pointer.capture(1.1, true, true, false, pad1, {}), "keyboard play resumes without a click");

    CameraSettings cfg;
    cfg.view = CameraView::follow;
    camera_detail::Orbit orbit;
    orbit.center(0.f);
    const float start = orbit.pitch;
    PadSample pad{true, {0, 1}, {.7f, .4f}, button::a};
    orbit.sample(pad, cfg, true, false, 0);
    check(orbit.yaw < 0 && orbit.pitch < start && pad.right == dw4::PadStick{} && pad.left.y == 1 && pad.buttons == button::a,
          "right stick turns and tilts, no spurious panel press");
    const float yaw = orbit.yaw;
    pad.right.x = .75f;
    orbit.sample(pad, cfg, false, false, 0);
    check(orbit.yaw == yaw, "a second picture in the same tick does not turn twice");
    pad.right.x = .75f;
    orbit.sample(pad, cfg, true, true, 0);
    check(pad.right.x == .75f && orbit.yaw == yaw, "pause retains its right stick");
    orbit.sample(pad, cfg, true, false, 0);
    check(orbit.yaw == yaw && pad.right.x == 0.f, "held pause stick waits for release");
    orbit.sample(pad, cfg, true, false, 0);
    pad.right.x = .7f;
    orbit.sample(pad, cfg, true, false, 0);
    check(orbit.yaw < yaw, "turning resumes after release");
    orbit.recenter = true;
    orbit.sample(pad, cfg, true, false, 0);
    check(orbit.yaw == 0 && orbit.pitch == start, "centering restores facing and initial pitch");
    cfg.invert_y = true;
    orbit.dy = 48;
    orbit.sample(pad, cfg, false, false, 0);
    check(orbit.pitch < start && orbit.dy == 0, "an inverted mouse displacement is consumed once");
    pad = {};
    orbit.dx = 60;
    orbit.sample(pad, cfg, true, false, 1.4f);
    const auto fixed = orbit;
    check(fixed.yaw < 0 && fixed.dx == 0, "mouse turns without buttons");
    for (int tick = 0; tick < 1800; ++tick) {
        pad.left.x = tick < 500 ? 1.f : 0.f;
        orbit.sample(pad, cfg, true, tick == 750, 1.4f);
    }
    check(orbit.yaw == fixed.yaw && orbit.pitch == fixed.pitch, "strafing, menus and idle never auto-turn");
    FrameCamera stage;
    stage.view = look_at({0, 1, 0}, {0, 1, -1}, {0, 1, 0});
    const auto forward = camera_detail::stage_stick({0, 1}, 90.f * camera_detail::degree, stage);
    check(std::abs(forward.x - 1.f) < 1e-5f && std::abs(forward.y) < 1e-5f,
          "looking east turns a local forward press into a stage-right press");
    const Viewport screen{240, 0, 1440, 1080};
    const auto halves = split_views({0, 0, 1921, 1080});
    check(halves[0].x == 0 && halves[0].width + 2 == halves[1].x && halves[1].x + halves[1].width == 1921,
          "the two viewports cover both edges with a clean divider on an odd width");
    for (const auto& area : halves)
        check(std::abs(area.width * view_x_scale(screen, area) - screen.width) < .001f,
              "narrowing either camera keeps its aspect ratio");
}

// How a run makes its pictures.
enum class Mode {
    plain,    // Engine::render as ever
    gestures, // asked for by the script, their poses in every picture
    camera,   // the same poses plus this machine's own camera
    twice,    // every fifth picture again with empty overrides, compared
};

struct Track {
    std::uint64_t ready = 0;
    std::map<std::uint64_t, std::uint64_t> fingerprints;             // after each step
    std::map<std::uint64_t, std::uint64_t> actions;                  // action_state after each step
    std::map<std::uint64_t, std::uint64_t> states;                   // the canonical tick state's hash, each 20th step
    std::map<std::uint64_t, std::vector<std::uint8_t>> state_bytes;  // ... and a few whole, to name the section
    int attacks = 0;    // steps in which a player neither stood nor walked
    int pictures = 0;   // with a gesture's pose
    int cut = 0;        // gestures an attack, a hit, a jump, a guard or a defeat ended
    int swaps = 0;      // weapon changes with the D-pad
    int swap_ends = 0;  // ... that ended a gesture
    int falls = 0;      // defeats that ended one
    std::set<int> shown;
    int compared = 0, particles = 0;
    int wide = 0, follow = 0, visible = 0;
};

void set_up(Engine& engine, const Scene& scene) {
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_gestures_tests_cards");
    CardSetting none;
    none.mode = CardSetting::Mode::none;
    engine.set_card_setting(0, none);
    engine.set_card_setting(1, none);
    engine.cheats().fast_loading = true;
    if (auto* sound = engine.get<SoundManager>()) (void)sound->missing_cues(engine, {});
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    for (int slot = 0; slot < scene.players; ++slot) {
        sys->players[std::size_t(slot)].joined = true;
        sys->players[std::size_t(slot)].digimon = kForms[std::size_t(slot)];
    }
    sys->ninzu = scene.players;
    if (scene.online) {
        OnlineRules rules;
        rules.enabled = true;
        rules.present = std::uint8_t((1u << scene.players) - 1u);
        if (scene.players > 1) {
            rules.leash_off = true;
            rules.player_cameras = rules.present;
        }
        engine.set_online(rules);
        engine.set_split_identity(0);
    }
    engine.request_stage(scene.stage);
}

bool is_ready(Engine& engine, const Scene& scene) {
    if (engine.loading() || !engine.stage_active() || engine.held() || !engine.presenting()) return false;
    for (int slot = 0; slot < scene.players; ++slot)
        if (const auto s = gesture_standing(engine, slot); !s.present || !s.control) return false; // (a scene at the entrance)
    return true;
}

void split_cameras(const std::string& data, const Scene& scene) {
    Engine game(data);
    set_up(game, scene);
    std::array<PadSample, 4> pads{};
    pads[0].connected = pads[1].connected = true;
    for (int i = 0; i < 2000 && !is_ready(game, scene); ++i) game.step(pads);
    if (!is_ready(game, scene)) return check(false, "two players ready for split screen");
    for (int i = 0; i < 30; ++i) game.step(pads);
    game.traverse_scene();
    const auto before = game.net_fingerprint();
    LocalCameras cameras;
    CameraSettings cfg;
    PictureOverrides left, right;
    check(!cameras.picture(game, cfg, 0, false, left, right), "two local players start on the shared camera");
    cfg.split_screen = true;
    if (!cameras.picture(game, cfg, 0, false, left, right) || !left.camera || !right.camera)
        return check(false, "two local views work independently of the solo preference");
    const auto a = left.camera->view, b = right.camera->view;
    check(!same(a, b), "the cameras follow different actors");
    pads[1].right = {.9f, .5f};
    cameras.sample(game, cfg, 0, false, pads, true);
    left = right = {};
    cameras.picture(game, cfg, 0, false, left, right);
    check(pads[1].right == dw4::PadStick{} && left.camera && right.camera && same(a, left.camera->view) && !same(b, right.camera->view),
          "the second stick turns only the second view");
    if (!right.camera) return;
    const auto turned = right.camera->view;
    cameras.mouse(42, 0);
    cameras.sample(game, cfg, 0, false, pads, true);
    left = right = {};
    cameras.picture(game, cfg, 0, false, left, right);
    check(left.camera && right.camera && !same(a, left.camera->view) && same(turned, right.camera->view),
          "the mouse turns only the first view");
    for (const auto* picture : {&left, &right}) {
        std::vector<DrawItem> items;
        FrameCamera camera;
        Vec4f clear;
        ShadowFrame shadow;
        game.render(items, camera, clear, &shadow, picture);
        check(picture->camera && same(camera.view, picture->camera->view) && !items.empty(), "each eye draws its own scene");
    }
    check(game.net_fingerprint() == before, "two local views do not advance simulation");
    left = right = {};
    check(!cameras.picture(game, cfg, 0, true, left, right) && !right.camera, "the local split preference never splits a network session");
    pads[0].buttons = button::l;
    for (int i = 0; i < 3; ++i) game.step(pads);
    pads[0].buttons = 0;
    for (int i = 0; i < 20; ++i) game.step(pads);
    check(game.get<ModelCtrlManager>()->player(0)->panel_open, "a quick panel is open");
    left = right = {};
    cameras.picture(game, cfg, 0, false, left, right);
    const auto panel = left.camera;
    cameras.sample(game, cfg, 0, false, pads, true);
    pads[0].right = {.8f, 0};
    pads[0].buttons = button::right;
    cameras.sample(game, cfg, 0, false, pads, true);
    left = right = {};
    cameras.picture(game, cfg, 0, false, left, right);
    check(panel && left.camera && right.camera && !same(panel->view, left.camera->view) && pads[0].buttons == button::right,
          "the disk and technique panels keep the D-pad while the camera turns");
}

Track play(const std::string& data, GhostFigures& figures, const Scene& scene, Mode mode) {
    Track track;
    FollowCamera local;
    const bool show = mode == Mode::gestures || mode == Mode::camera;
    Engine engine(data);
    set_up(engine, scene);
    Gestures gestures(figures);
    GesturePlace place;
    place.lobby = Engine::hub_stage(scene.stage);
    if (scene.online) {
        place.limited = scene.players == 1; // (one with the limit, the others without: more to see)
        place.lead = scene.players > 1 ? 6 : 0;
        place.local = 0b0001; // the others' gestures come as messages
    }
    gestures.set_place(place);
    Contents contents;
    std::array<int, 4> last_id{};
    std::array<std::string, 4> weapons;
    std::vector<DrawItem> items;
    FrameCamera camera;
    Vec4f clear{};
    ShadowFrame shadow;
    const PictureOverrides nothing;
    const std::uint64_t settle = 120, last = settle + std::uint64_t(kLength);
    for (int steps = 0; steps < 6000 && (!track.ready || engine.frame() < track.ready + last); ++steps) {
        const int n = track.ready && engine.frame() >= track.ready + settle ? int(engine.frame() - track.ready - settle) : -1;
        std::array<PadSample, 4> pads{};
        for (int slot = 0; slot < scene.players; ++slot) pads[std::size_t(slot)] = pad(n, slot);
        // (A new player's first visit of the lobby: its scene waits for presses.)
        if (place.lobby && !track.ready && steps % 40 < 3) pads[0].buttons = button::a;
        if (n == kFall && !place.lobby) defeat(engine, 0);
        engine.step(pads);
        if (!track.ready && is_ready(engine, scene)) track.ready = engine.frame();
        const double now = double(engine.frame()) / 60.0;
        if (show) {
            for (int slot = 0; n >= 0 && slot < scene.players; ++slot) {
                const auto [round, k] = moment(n, slot);
                // (Round 0: a second one takes the first one's place.)
                const int id = k == kAsk ? gesture_of(round, place.lobby) : k == kSecond && round == 0 ? int(victory) : 0;
                if (!id) continue;
                if (place.local & (1u << slot)) (void)gestures.request(slot, id, now);
                else gestures.apply_remote({slot, find_gesture(id)->stays ? GestureOp::stays : GestureOp::by_itself, id, engine.frame() + 6});
            }
            gestures.after_step(engine, engine.frame(), now);
            for (int slot = 0; slot < scene.players; ++slot) {
                const int id = gestures.shown(slot).id;
                const auto figure = gesture_standing(engine, slot);
                if (id) track.shown.insert(id);
                const bool ended = last_id[std::size_t(slot)] && !id;
                if (ended && figure.sequence != "SQ_WAIT" && figure.sequence != "SQ_WALK") ++track.cut;
                if (ended && figure.weapon != weapons[std::size_t(slot)]) ++track.swap_ends;
                if (ended && !figure.alive) ++track.falls;
                last_id[std::size_t(slot)] = id;
            }
        }
        if (track.ready)
            for (int slot = 0; slot < scene.players; ++slot) {
                const auto figure = gesture_standing(engine, slot);
                track.attacks += figure.sequence != "SQ_WAIT" && figure.sequence != "SQ_WALK" ? 1 : 0;
                auto& weapon = weapons[std::size_t(slot)];
                track.swaps += !weapon.empty() && weapon != figure.weapon ? 1 : 0;
                weapon = figure.weapon;
            }
        if (!engine.held()) {
            const auto* overrides = show ? gestures.overrides(engine) : nullptr;
            if (show) check(gestures.overrides(engine) == overrides, scene.name + ": the same step's poses again");
            for (int slot = 0; overrides && slot < scene.players; ++slot)
                check(!overrides->poses[std::size_t(slot)] || gesture_standing(engine, slot).alive, scene.name + ": a fallen figure shows no gesture");
            track.pictures += overrides && overrides->any() ? 1 : 0;
            PictureOverrides own;
            if (mode == Mode::camera && track.ready) {
                if (overrides) own = *overrides;
                const int slot = scene.online ? scene.players - 1 : 0;
                CameraSettings cfg;
                cfg.view = CameraView::follow;
                cfg.distance = n < kCycle ? 240 : 460;
                cfg.fov = n < kCycle ? 90 : 52;
                PadSample sample{true, {0, .7f}, {-.45f, .1f}, 0};
                local.sample(engine, cfg, slot, scene.online, sample, true);
                if (local.picture(engine, cfg, slot, scene.online, own)) {
                    check(own.camera.has_value(), "a local camera replaces the picture");
                    if (own.hidden.empty() && own.eye_hidden.empty()) ++track.visible;
                    if (n < kCycle) {
                        check(std::abs(own.camera->projection(1, 1) - 1.f) < 1e-4f, "90 degrees of vertical view");
                        ++track.wide;
                    } else {
                        ++track.follow;
                    }
                    overrides = &own;
                }
            }
            if (mode == Mode::twice && track.ready && engine.frame() % 5 == 0) {
                const auto one = shoot(engine, contents, nullptr);
                const int before = contents.made_anew;
                const auto two = shoot(engine, contents, &nothing);
                track.particles += contents.made_anew - before;
                const auto what = difference(one, two);
                check(what.empty(), scene.name + ": the picture of two passes at frame " + std::to_string(engine.frame()) + ": " + what);
                ++track.compared;
            } else {
                engine.render(items, camera, clear, &shadow, overrides);
                if (own.camera)
                    check(same(camera.view, own.camera->view) && same(camera.projection, own.camera->projection),
                          scene.name + ": the renderer received the chosen camera");
            }
        }
        track.fingerprints[engine.frame()] = engine.net_fingerprint();
        track.actions[engine.frame()] = action_state(engine);
        if (track.ready && scene.online && engine.frame() % 20 == 0 && engine.state_safe()) {
            const auto bytes = engine.save_tick_state(TickForm::canonical);
            track.states[engine.frame()] = xxh64(bytes);
            if (engine.frame() % 200 == 0) track.state_bytes[engine.frame()] = bytes;
        }
    }
    check(track.ready != 0, scene.name + ": the stage was entered");
    engine.set_online(OnlineRules{});
    return track;
}

void equal_runs(const std::string& name, const Track& a, const Track& b) {
    check(a.ready == b.ready && a.fingerprints.size() == b.fingerprints.size(), name + ": the runs are equally long");
    // (The state first where there is one: it says where they differ.)
    for (const auto& [frame, bytes] : a.state_bytes) {
        const auto other = b.state_bytes.find(frame);
        check(other != b.state_bytes.end(), name + ": state-safe at the same steps");
        check(bytes == other->second,
              name + ": the tick state at frame " + std::to_string(frame) + " differs in " + first_differing_section(bytes, other->second));
    }
    for (const auto& [frame, fingerprint] : a.fingerprints) {
        const auto other = b.fingerprints.find(frame);
        check(other != b.fingerprints.end() && other->second == fingerprint, name + ": the fingerprint at frame " + std::to_string(frame));
    }
    for (const auto& [frame, actions] : a.actions) {
        const auto other = b.actions.find(frame);
        check(other != b.actions.end() && other->second == actions, name + ": the actions' motions and poses at frame " + std::to_string(frame));
    }
    check(a.states == b.states, name + ": the tick states' hashes");
}

double seconds_since(std::chrono::steady_clock::time_point from) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
}

void unchanged(const std::string& data, GhostFigures& figures, const std::string& only) {
    const Scene scenes[] = {
        {"offline, a field", "dng101b1", 1, false},
        {"offline, two players", "stag0101", 2, false},
        {"offline, the lobby", "stagml11", 1, false},
        {"online alone, a field", "stag0101", 1, true},
        {"online alone, the lobby", "stagml11", 1, true},
        {"online, two members", "dng101b1", 2, true},
        {"online, four members", "stag0101", 4, true},
    };
    int particles = 0, cut = 0, swaps = 0, swap_ends = 0, falls = 0, ran = 0;
    std::set<int> shown;
    for (const auto& scene : scenes) {
        if (scene.name.find(only) == std::string::npos) continue;
        const auto from = std::chrono::steady_clock::now();
        if (!scene.online && scene.players == 2) split_cameras(data, scene);
        const auto plain = play(data, figures, scene, Mode::plain);
        check(Engine::hub_stage(scene.stage) || plain.attacks > 0, scene.name + ": the pads attack");
        check(!scene.online || Engine::hub_stage(scene.stage) || !plain.states.empty(), scene.name + ": tick states were taken");
        const auto with = play(data, figures, scene, Mode::gestures);
        check(with.pictures > 100 && with.shown.size() >= 3,
              scene.name + ": gestures were shown (" + std::to_string(with.pictures) + " pictures, " + std::to_string(with.shown.size()) + " of them)");
        equal_runs(scene.name + ", with gestures", plain, with);
        if (!Engine::hub_stage(scene.stage)) {
            const auto local = play(data, figures, scene, Mode::camera);
            if (!scene.online && scene.players > 1)
                check(!local.wide && !local.follow, "multiple local players retain the shared camera");
            else
                check(local.wide > 0 && local.follow > 0 && local.visible > 0, scene.name + ": third person shows the actor at adjustable FOV");
            equal_runs(scene.name + ", camera and gestures", plain, local);
        }
        const auto twice = play(data, figures, scene, Mode::twice);
        equal_runs(scene.name + ", with two passes", plain, twice);
        std::cout << "  " << scene.name << ": " << plain.fingerprints.size() << " steps, " << plain.states.size() << " states equal; " << with.pictures
                  << " pictures with " << with.shown.size() << " gestures, " << with.cut << " cut, " << with.swap_ends << " ended by one of " << with.swaps << " weapon changes, "
                  << with.falls << " by a defeat; " << twice.compared << " pictures of two passes equal, "
                  << twice.particles << " particle meshes; " << seconds_since(from) << " s" << std::endl;
        particles += twice.particles;
        cut += with.cut;
        swaps += with.swaps;
        swap_ends += with.swap_ends;
        falls += with.falls;
        shown.insert(with.shown.begin(), with.shown.end());
        ++ran;
    }
    if (!only.empty()) return;
    check(ran == int(std::size(scenes)), "every run");
    check(particles > 0, "particles were in the compared pictures");
    check(cut > 0, "a fight cut gestures");
    check(swaps > 0 && swap_ends > 0, "the D-pad changed a weapon and ended a gesture");
    check(falls > 0, "a defeat ended a gesture");
    check(shown.size() >= 9, "most of the table was shown");
}

// ---- What a gesture's picture shows
std::multiset<std::uint64_t> placements(const std::vector<DrawItem>& items) {
    std::multiset<std::uint64_t> out;
    for (const auto& item : items) out.insert(item.instance);
    return out;
}
// Items of both lists (by their placement) whose bones differ.
int moved(const std::vector<DrawItem>& a, const std::vector<DrawItem>& b) {
    std::unordered_map<std::uint64_t, const DrawItem*> first;
    for (const auto& item : a)
        if (item.palette) first.emplace(item.instance, &item);
    int count = 0;
    for (const auto& item : b)
        if (const auto it = first.find(item.instance); item.palette && it != first.end() && it->second->palette->size() == item.palette->size())
            count += std::memcmp(it->second->palette->data(), item.palette->data(), item.palette->size() * sizeof(Mat4)) != 0 ? 1 : 0;
    return count;
}

void picture(const std::string& data, GhostFigures& figures) {
    const Scene scene{"the picture", "dng101b1", 1, false};
    Engine engine(data);
    set_up(engine, scene);
    Gestures gestures(figures);
    gestures.set_place({});
    Contents contents;
    const PictureOverrides nothing;
    const PictureOverrides* poses = nullptr;
    std::array<PadSample, 4> pads{};
    pads[0].connected = true;
    std::vector<DrawItem> items;
    FrameCamera camera;
    Vec4f clear{};
    ShadowFrame shadow;
    const auto step = [&] {
        engine.step(pads);
        gestures.after_step(engine, engine.frame(), double(engine.frame()) / 60.0);
        poses = engine.held() ? nullptr : gestures.overrides(engine);
        if (!engine.held()) engine.render(items, camera, clear, &shadow, poses);
    };
    const auto stand = [&] {
        pads[0].left = {};
        pads[0].buttons = 0;
        for (int i = 0; i < 600; ++i) {
            step();
            if (i > 40 && !poses && gesture_standing(engine, 0).sequence == "SQ_WAIT") return;
        }
        check(false, "the player stands again");
    };
    const auto start = [&](int id) {
        check(gestures.request(0, id, 0) == GestureAnswer::accepted, "asked for gesture " + std::to_string(id));
        step();
        check(gestures.shown(0).id == id && poses && poses->poses[0], "gesture " + std::to_string(id) + " shows at once");
    };
    for (int i = 0; i < 6000 && !is_ready(engine, scene); ++i) step();
    check(is_ready(engine, scene), "the stage was entered");
    for (int i = 0; i < 120; ++i) step();
    stand();

    // Wave: the weapon is gone from the picture and from the shadow, and
    // nothing else; the body moves.
    start(wave);
    for (int i = 0; i < 40; ++i) step();
    PictureOverrides unarmed;
    if (const auto* weapons = engine.get<WeaponManager>()) weapons->picture_parts(0, unarmed.hidden);
    check(!unarmed.hidden.empty(), "the player holds a weapon");
    check(poses && poses->hidden == unarmed.hidden, "Wave hides its parts");
    gestures.drop_picture();
    check(!poses->any() && !poses->hidden.capacity() && !poses->eye_hidden.capacity(),
          "dropping a picture releases every engine reference before restore");
    poses = gestures.overrides(engine);
    check(poses && poses->poses[0] && poses->hidden == unarmed.hidden && !poses->camera,
          "rebuild the current gesture without a camera or a stale weapon after restore");
    const auto armed = shoot(engine, contents, &nothing), without = shoot(engine, contents, &unarmed), waving = shoot(engine, contents, poses);
    check(without.items.size() < armed.items.size(), "the weapon is part of the usual picture");
    check(placements(waving.items) == placements(without.items), "while Wave shows, the weapon is missing in the picture and nothing else");
    check(armed.shadow.active && !armed.shadow.casters.empty(), "the player throws a shadow");
    check(placements(waving.shadow.casters) == placements(without.shadow.casters), "and in the shadow");
    check(moved(without.items, waving.items) > 0, "the body waves");
    check(moved(without.shadow.casters, waving.shadow.casters) > 0, "and its shadow with it");
    // A wall pushed the camera into the actor. A wave still hides the weapon
    // from the light, but hiding the actor at the eye leaves its shadow alone.
    auto close = *poses;
    close.camera = waving.camera;
    close.eye_hidden.push_back(engine.get<ModelCtrlManager>()->player(0)->node);
    const auto near_wall = shoot(engine, contents, &close);
    check(near_wall.items.size() < waving.items.size(), "the body is hidden from the close camera");
    check(placements(near_wall.shadow.casters) == placements(waving.shadow.casters), "the waving body's shadow remains at a wall");
    close = {};
    close.camera = armed.camera;
    close.eye_hidden = unarmed.hidden;
    const auto near_weapon = shoot(engine, contents, &close);
    check(placements(near_weapon.items) == placements(without.items), "weapons disappear at the eye");
    check(placements(near_weapon.shadow.casters) == placements(armed.shadow.casters), "the equipped weapons still cast shadows");
    std::cout << "  the weapon: " << armed.items.size() - without.items.size() << " items, " << armed.shadow.casters.size() - without.shadow.casters.size()
              << " shadow casters\n";
    // A walk: six frames into it, the weapon in the hand from the first on.
    pads[0].left = {0.0f, 0.8f};
    int steps = 0;
    while (gestures.shown(0).id == wave && steps < 60) {
        step();
        ++steps;
    }
    check(gesture_standing(engine, 0).sequence == "SQ_WALK" && steps < 60, "a walk ends it");
    int blend = 0;
    for (; poses && blend < 60; ++blend) {
        check(poses->hidden.empty(), "the weapon is back while the gesture blends out");
        step();
    }
    check(blend == kGestureWalkBlend - 1, "the walk's blend (" + std::to_string(blend) + " pictures between)");
    stand();

    // An attack: gone at once.
    start(wave);
    for (int i = 0; i < 40; ++i) step();
    for (int i = 0; i < 60 && gestures.shown(0).id == wave; ++i) {
        pads[0].buttons = i < 3 ? button::a : 0;
        step();
    }
    const auto sequence = gesture_standing(engine, 0).sequence;
    check(sequence != "SQ_WAIT" && sequence != "SQ_WALK" && !poses, "an attack cuts it (" + sequence + ")");
    stand();

    // Another weapon with the D-pad: no sequence starts, and it blends back.
    start(dance);
    for (int i = 0; i < 40; ++i) step();
    const auto before = gesture_standing(engine, 0);
    pads[0].buttons = button::right;
    for (int i = 0; i < 10 && gesture_standing(engine, 0).weapon == before.weapon; ++i) step();
    const auto after = gesture_standing(engine, 0);
    check(after.weapon != before.weapon && !after.weapon.empty(), "the D-pad changes the weapon (" + before.weapon + ")");
    check(after.sequence == "SQ_WAIT" && after.serial == before.serial, "without a new sequence");
    check(gestures.shown(0).id == 0, "the change ends the gesture in the same step");
    check(poses && poses->poses[0] && poses->hidden.empty(), "over a blend, the new weapon in the hand");
    stand();

    // By itself: as long as the table says, then the blend back.
    auto* form = figures.gesture_form(kSpecies[0]);
    check(form && form->valid(), "the form's clips");
    const GestureClipKeys keys = [form](std::string_view clip) { return form->keys(clip); };
    const char weapon_class = gesture_weapon_class(gesture_standing(engine, 0).idle_clip);
    const int length = gesture_frames(gesture_shape(*find_gesture(int(wave)), kSpecies[0], weapon_class), weapon_class, keys);
    start(wave);
    int shown = 1;
    for (; gestures.shown(0).id == wave && shown < 600; ++shown) step();
    --shown; // (the last step ended it)
    check(shown == length, "Wave's length: " + std::to_string(shown) + " steps, the table's " + std::to_string(length));
    for (blend = 0; poses && blend < 60; ++blend) step();
    check(blend == kGestureEndBlend - 1, "the blend back (" + std::to_string(blend) + " pictures between)");

    // Dance into Victory: without a picture of the idle between them.
    start(dance);
    for (int i = 0; i < 60; ++i) step();
    check(gestures.request(0, victory, 0) == GestureAnswer::accepted, "another one");
    for (int i = 0; i < 20; ++i) {
        step();
        check(poses && poses->poses[0] && gestures.shown(0).id == victory, "one gesture into the other");
    }

    // A defeat: gone at once.
    defeat(engine, 0);
    step();
    const auto fallen = gesture_standing(engine, 0);
    check(!fallen.alive && fallen.sequence != "SQ_WAIT", "the player falls (" + fallen.sequence + ")");
    check(gestures.shown(0).id == 0 && (!poses || !poses->poses[0]), "a defeat cuts it");
    gestures.clear();
    check(gestures.overrides(engine) == nullptr, "clear(): the usual picture");
}

void with_data(const std::string& data, const std::string& only) {
    GhostFigures figures;
    figures.set_resources(dw4::MountedResources::open(data));
    // The packages load in the background: all there before a run, so that
    // each shows its gestures from the same step on.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    for (const int species : kSpecies) {
        while (!figures.gesture_form(species) && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        check(figures.gesture_form(species) != nullptr, "the clips of species " + std::to_string(species));
    }
    if (only.empty() || std::string("the picture").find(only) != std::string::npos) picture(data, figures);
    unchanged(data, figures, only);
}
} // namespace

int main(int argc, char** argv) {
    try {
        answers();
        extra_form();
        endings();
        requests();
        limit();
        again_and_another();
        announced();
        lobby_rows();
        members();
        told_again();
        joiner();
        places();
        wheel_allowed();
        camera_controls();
        std::string data = argc > 1 ? argv[1] : "";
        if (data.empty())
            if (const char* path = std::getenv("DW4_TEST_DATA")) data = path;
        if (!data.empty() && std::filesystem::exists(data)) with_data(data, argc > 2 ? argv[2] : "");
        else std::cout << "(no game data: the runs with and without gestures and the pictures are skipped)\n";
        std::cout << checks << " gestures checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Gestures test failure: " << error.what() << '\n';
        return 1;
    }
}
