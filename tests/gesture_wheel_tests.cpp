// The gesture wheel's logic (src/game/gesture_wheel): the eight sectors, hold
// and tap, the aim after the stick sprang back, the D-pad, the mouse, the
// digits and the direct keys, what keeps it shut (and leaves D-pad up to the
// game then), and what the game's pads see while it is open and after it
// closed. No window and no device: the test plays the pads.
#include "gesture_wheel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>

namespace {
using namespace dw4;
using namespace dw4::game;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

using Live = std::array<HostPadInput, 4>;
bool same(const HostPadInput& a, const HostPadInput& b) {
    return a.buttons == b.buttons && a.stick_directions == b.stick_directions && a.c_stick_directions == b.c_stick_directions && a.stick == b.stick &&
           a.c_stick == b.c_stick;
}
bool neutral(const HostPadInput& in) { return same(in, {}); }

constexpr double kPass = 1.0 / 60.0;
constexpr std::uint32_t kPanelButtons[] = {pad_button::l, pad_button::r, pad_button::z, pad_button::start};

// Four pads on their default bindings (the wheel button is D-pad up) and the
// first player's keyboard: what is held in `raw` is what the game would get.
struct Rig {
    GestureWheel wheel;
    Live raw{};
    GestureWheelInput in;
    Live live{}; // the last pass's inputs as the game gets them

    Rig() {
        in.now = 100;
        in.tick = 1000;
        in.allowed = {true, true, true, true};
        pass(); // (nothing held)
    }
    // One pass `seconds` after the last one.
    const Live& pass(double seconds = kPass) {
        in.now += seconds;
        ++in.tick;
        for (std::size_t p = 0; p < 4; ++p) {
            const auto& from = raw[p];
            const auto on = [&](std::uint32_t bits) { return (from.buttons & bits) != 0; };
            auto& pad = in.pads[p];
            pad.button = pad.up = on(pad_button::up);
            pad.left = on(pad_button::left);
            pad.right = on(pad_button::right);
            pad.play = on(pad_button::a);
            pad.close = on(pad_button::b);
            pad.aim_x = from.c_stick.x;
            pad.aim_y = from.c_stick.y;
            pad.panel = on(pad_button::l | pad_button::r | pad_button::z | pad_button::start);
        }
        wheel.update(in);
        live = raw;
        wheel.filter(live);
        in.mouse_x = in.mouse_y = 0;
        return live;
    }
    void passes(int count) {
        for (int i = 0; i < count; ++i) pass();
    }
    // Waits in passes of 1/60 s.
    void wait(double seconds) { passes(int(std::lround(seconds * 60))); }
    void down(std::uint32_t bits, std::size_t p = 0) { raw[p].buttons |= bits; }
    void up(std::uint32_t bits, std::size_t p = 0) { raw[p].buttons &= ~bits; }
    // Presses a button for one pass, then lets go for one.
    void press(std::uint32_t bits, std::size_t p = 0) {
        down(bits, p);
        pass();
        up(bits, p);
        pass();
    }
    void aim(float x, float y, std::size_t p = 0) { raw[p].c_stick = {x, y}; }
    void tap() { // the wheel stays open
        press(pad_button::up);
        check(wheel.open() && !wheel.held(), "a tap leaves the wheel open");
    }
    void hold() { // ... or is held open, past the tap's time
        down(pad_button::up);
        pass();
        check(wheel.open() && wheel.held() && wheel.player() == 0, "the button opens the wheel at once");
        wait(0.4);
        check(wheel.open() && wheel.held(), "it stays open while the button is held");
    }
    bool chose(std::size_t place, int player = 0) { return wheel.take_choice() == GestureChoice{player, place}; }
    bool chose_nothing() { return !wheel.take_choice(); }
};

void sectors() {
    const double turn = 3.14159265358979323846 / 4;
    for (std::size_t i = 0; i < 8; ++i)
        for (const double off : {-22.4, -10.0, 0.0, 10.0, 22.4}) {
            const double angle = double(i) * turn + off * turn / 45;
            const auto place = gesture_sector(float(std::sin(angle)), float(std::cos(angle)), 0.5f);
            check(place == i, "sector " + std::to_string(i) + " at " + std::to_string(off) + " degrees off its middle");
        }
    // The borders: up, right, down and left have them, on both sides alike.
    const float slope = 0.41421356f, over = std::nextafter(slope, 1.0f);
    for (const float s : {1.0f, -1.0f}) {
        check(gesture_sector(s * slope, 1, 0.5f) == 0u && gesture_sector(s * slope, -1, 0.5f) == 4u, "a border of up and down is theirs");
        check(gesture_sector(1, s * slope, 0.5f) == 2u && gesture_sector(-1, s * slope, 0.5f) == 6u, "a border of right and left is theirs");
    }
    check(gesture_sector(over, 1, 0.5f) == 1u && gesture_sector(-over, 1, 0.5f) == 7u, "past up's border: the diagonals");
    check(gesture_sector(1, -over, 0.5f) == 3u && gesture_sector(-1, -over, 0.5f) == 5u, "past right's and left's border: the diagonals");
    // The dead zone.
    check(!gesture_sector(0, 0, 0) && !gesture_sector(0, 0, 0.5f), "the middle is no direction");
    check(!gesture_sector(0, 0.49f, 0.5f) && gesture_sector(0, 0.5f, 0.5f) == 0u, "the dead zone ends at its size");
    check(!gesture_sector(0.35f, 0.35f, 0.5f) && gesture_sector(0.36f, 0.36f, 0.5f) == 1u, "the dead zone is round");
    check(!gesture_sector(std::numeric_limits<float>::quiet_NaN(), 1, 0.5f), "no number is no direction");
    // The place aimed so far reaches 5 degrees over its borders, on both sides.
    for (std::size_t i = 0; i < 8; ++i)
        for (const double side : {-1.0, 1.0}) {
            const auto at = [&](double off, std::optional<std::size_t> aimed) {
                const double angle = (double(i) + side * off / 45) * turn;
                return gesture_sector(float(std::sin(angle)), float(std::cos(angle)), 0.5f, aimed);
            };
            const std::size_t next = (i + (side > 0 ? 1 : 7)) % 8;
            const std::string what = "place " + std::to_string(i) + (side > 0 ? ", clockwise" : ", the other way");
            check(at(22, i) == i && at(23, i) == i && at(27.4, i) == i, what + ": it stays up to 27.5 degrees");
            check(at(27.6, i) == next && at(45, i) == next, what + ": then it is the next one's");
            check(at(23, std::nullopt) == next && at(23, next) == next && at(23, (i + 4) % 8) == next, what + ": only the aimed place stays");
            check(at(18, next) == next && at(17.4, next) == i, what + ": and the next one on the way back");
        }
    check(!gesture_sector(0.3f, 0.3f, 0.5f, 1), "an aimed place does not reach into the dead zone");
    // The places on the screen.
    const auto near = [](float a, float b) { return std::abs(a - b) < 0.05f; };
    const auto top = gesture_place_point(0), right = gesture_place_point(2), bottom = gesture_place_point(4), left = gesture_place_point(6);
    check(near(top.x, 320) && near(bottom.x, 320) && near(bottom.y - top.y + kGesturePlaceHeight, 226), "the wheel is 226 high around the middle");
    check(near(right.x - left.x + kGesturePlaceWidth, 360) && near(right.y, 211.2f) && near(left.y, 211.2f), "... 360 wide, at 44 % of the height");
    check(near((right.x + left.x) * 0.5f, 320), "... in the middle of the width");
    for (std::size_t i = 0; i < 8; ++i) {
        const auto at = gesture_place_point(i);
        const float x = at.x - 320, y = 211.2f - at.y;
        check(near(x * x / (128 * 128) + y * y / (100 * 100), 1), "every place is on the ellipse");
        check(gesture_sector(x / 128, y / 100, 0.5f) == i, "every place lies where its sector points");
        for (std::size_t k = i + 1; k < 8; ++k) {
            const auto other = gesture_place_point(k);
            check(std::abs(at.x - other.x) >= kGesturePlaceWidth || std::abs(at.y - other.y) >= kGesturePlaceHeight, "no label lies on another");
        }
        // (The minimap at its first size: 154 square, 11 from the picture's top and right.)
        check(at.x + kGesturePlaceWidth / 2 <= 475 || at.y - kGesturePlaceHeight / 2 >= 165, "the minimap stays free on 4:3");
    }
}

void holding() {
    // Hold, aim, let go: every direction.
    for (std::size_t i = 0; i < 8; ++i) {
        Rig rig;
        rig.hold();
        const double angle = double(i) * 3.14159265358979323846 / 4;
        rig.aim(float(std::sin(angle)), float(std::cos(angle)));
        rig.pass();
        check(rig.wheel.aimed() == i && rig.chose_nothing(), "the aimed place is bright, nothing plays yet");
        rig.up(pad_button::up);
        rig.pass();
        check(!rig.wheel.open() && rig.chose(i), "letting go plays the aimed place");
        check(rig.chose_nothing() && !rig.wheel.aimed(), "a choice is given out once");
    }
    // Without an aim it just closes; too small a tilt is none.
    Rig rig;
    rig.hold();
    rig.aim(0.3f, 0.3f);
    rig.pass();
    check(!rig.wheel.aimed(), "a small tilt does not aim");
    rig.up(pad_button::up);
    rig.pass();
    check(!rig.wheel.open() && rig.chose_nothing(), "letting go without an aim closes the wheel");
    // The last aim counts 0.15 s after the stick sprang back.
    for (const bool late : {false, true}) {
        Rig r;
        r.hold();
        r.aim(1, 0);
        r.pass();
        r.aim(0, 0);
        r.pass(); // (the stick is back)
        check(r.wheel.aimed() == 2u, "the aim outlives the stick");
        r.pass(late ? 0.16 : 0.14);
        check(r.wheel.aimed().has_value() != late, "... for 0.15 s");
        r.up(pad_button::up);
        r.pass(0.001);
        check(!r.wheel.open(), "the wheel closes");
        check(late ? r.chose_nothing() : r.chose(2), late ? "past it nothing plays" : "both thumbs off: it plays");
    }
    // Both thumbs off in the same pass, also after a long one.
    for (const double gap : {kPass, 0.5}) {
        Rig r;
        r.hold();
        r.aim(0, -1);
        r.pass();
        r.aim(0, 0);
        r.up(pad_button::up);
        r.pass(gap);
        check(!r.wheel.open() && r.chose(4), "both thumbs off at once plays the aimed place");
    }
    // `close` leaves a held wheel too; the button that is still down opens no new one.
    {
        Rig r;
        r.hold();
        r.aim(1, 0);
        r.pass();
        r.down(pad_button::b);
        r.pass();
        check(!r.wheel.open() && r.chose_nothing(), "the close button leaves a held wheel without a choice");
        r.passes(30);
        check(!r.wheel.open(), "the held button does not open it again");
    }
}

void tapping() {
    // The border between a tap and a hold (times a double holds exactly).
    for (const bool longer : {false, true}) {
        Rig r;
        r.in.now = 128;
        r.down(pad_button::up);
        r.pass(0);
        check(r.wheel.open(), "open");
        r.up(pad_button::up);
        r.pass(longer ? 0.2578125 : 0.25);
        check(r.wheel.open() == !longer, longer ? "longer than 0.25 s is a hold" : "0.25 s is still a tap");
        check(r.chose_nothing(), "neither chooses without an aim");
    }
    // A quick flick is no tap: it plays, the stick still tilted or let go at once.
    for (const bool together : {false, true}) {
        Rig r;
        r.down(pad_button::up);
        r.pass();
        r.aim(1, 0);
        r.pass();
        if (together) r.aim(0, 0);
        r.up(pad_button::up);
        r.pass();
        check(!r.wheel.open() && r.chose(2), "a flick within a tap's time plays the aimed place");
    }
    // A stick held near a border does not flicker; back from the middle the border counts again.
    {
        const auto tilt = [](double degrees) {
            const double angle = degrees * 3.14159265358979323846 / 180;
            return PadStick{float(std::sin(angle)), float(std::cos(angle))};
        };
        Rig r;
        r.hold();
        r.raw[0].c_stick = tilt(20);
        r.pass();
        for (const double degrees : {24.0, 21.0, 26.0, 22.6}) {
            r.raw[0].c_stick = tilt(degrees);
            r.pass();
            check(r.wheel.aimed() == 0u, "it stays on the place it aimed at");
        }
        r.raw[0].c_stick = tilt(30);
        r.pass();
        check(r.wheel.aimed() == 1u, "further on it is the next one");
        r.raw[0].c_stick = tilt(20);
        r.pass();
        check(r.wheel.aimed() == 1u, "... which stays as well");
        r.aim(0, 0);
        r.pass();
        r.raw[0].c_stick = tilt(20);
        r.pass();
        check(r.wheel.aimed() == 0u, "a new tilt starts at the border");
    }
    // The stick aims and the aim stays; A plays it.
    {
        Rig r;
        r.tap();
        r.press(pad_button::a);
        check(r.wheel.open() && r.chose_nothing(), "A without an aim does nothing");
        r.aim(-1, 0);
        r.pass();
        r.aim(0, 0);
        r.wait(2);
        check(r.wheel.open() && r.wheel.aimed() == 6u, "a tapped wheel keeps the aim");
        r.down(pad_button::a);
        r.pass();
        check(!r.wheel.open() && r.chose(6), "A plays it");
    }
    // The D-pad steps round, from the top.
    {
        Rig r;
        r.tap();
        r.press(pad_button::right);
        check(r.wheel.aimed() == 0u, "the first step shows the top place");
        for (std::size_t i = 1; i <= 8; ++i) {
            r.press(pad_button::right);
            check(r.wheel.aimed() == i % 8, "right goes round clockwise");
        }
        r.press(pad_button::left);
        check(r.wheel.aimed() == 7u, "left goes back over the top");
        r.press(pad_button::left);
        check(r.wheel.aimed() == 6u, "... and on");
        r.down(pad_button::left);
        r.passes(20);
        check(r.wheel.aimed() == 5u, "a held D-pad steps once");
        r.down(pad_button::a);
        r.pass();
        check(!r.wheel.open() && r.chose(5), "A plays the stepped place");
    }
    // B and D-pad up close it.
    for (const auto closing : {pad_button::b, pad_button::up}) {
        Rig r;
        r.tap();
        r.press(pad_button::right);
        r.down(closing);
        r.pass();
        check(!r.wheel.open() && r.chose_nothing(), "B and D-pad up close without a choice");
        r.passes(10);
        check(!r.wheel.open(), "the closing press opens no new wheel");
        r.up(closing);
        r.pass();
        r.press(pad_button::up);
        check(r.wheel.open(), "a new press does");
    }
    // With the wheel on another button that one closes it as well as D-pad up.
    {
        GestureWheel wheel;
        GestureWheelInput in;
        in.allowed[0] = true;
        const auto step = [&](bool button, bool up) {
            in.now += kPass;
            ++in.tick;
            in.pads[0].button = button;
            in.pads[0].up = up;
            wheel.update(in);
            return wheel.open();
        };
        check(!step(false, true) && !step(false, false), "D-pad up opens nothing when it is not the wheel's");
        check(step(true, false) && step(false, false), "tapped");
        check(!step(true, false), "the wheel's button closes it");
        check(!step(false, false) && step(true, false) && step(false, false) && !step(false, true), "D-pad up closes it");
    }
    // 8 s after the last input it closes by itself.
    {
        Rig r;
        r.tap();
        r.pass(7.9);
        check(r.wheel.open(), "7.9 s: open");
        r.press(pad_button::right);
        r.pass(7.9);
        check(r.wheel.open(), "an input starts the time again");
        r.aim(1, 0);
        r.pass();
        r.aim(0, 0);
        r.pass(7.9);
        check(r.wheel.open(), "... the stick too");
        r.pass(0.2);
        check(!r.wheel.open() && r.chose_nothing(), "8 s: closed without a choice");
        Rig held;
        held.hold();
        held.wait(10);
        check(held.wheel.open(), "a held wheel stays open");
    }
}

void keyboard() {
    // Hold the key, move the mouse, let go.
    {
        Rig r;
        r.in.key = true;
        r.pass();
        check(r.wheel.open() && r.wheel.held(), "the key opens the wheel");
        check(r.wheel.mouse(), "the mouse is its");
        r.in.mouse_x = 0.01f;
        r.pass();
        check(!r.wheel.aimed(), "a small way does not aim");
        for (int i = 0; i < 3; ++i) {
            r.in.mouse_x = 0.01f;
            r.pass();
        }
        check(r.wheel.aimed() == 2u, "the way adds up");
        r.wait(1);
        check(r.wheel.aimed() == 2u, "the mouse's aim stays while the key is held");
        r.in.mouse_x = 5; // (a wild move)
        r.pass();
        r.in.mouse_x = -0.15f;
        r.pass();
        check(r.wheel.aimed() == 6u, "turning round is quick after any way");
        r.in.mouse_x = 5;
        r.pass();
        r.in.mouse_y = 5; // (the mouse counts downwards)
        r.pass();
        check(r.wheel.aimed() == 4u, "down is down");
        r.in.mouse_x = -5;
        r.in.mouse_y = -5;
        r.pass();
        check(r.wheel.aimed() == 7u, "up and left");
        r.in.key = false;
        r.pass();
        check(!r.wheel.open() && r.chose(7), "letting go plays");
        check(!r.wheel.mouse(), "the mouse is free again");
    }
    // Back in the middle: nothing.
    {
        Rig r;
        r.in.key = true;
        r.wait(0.4);
        r.in.mouse_x = 0.05f;
        r.pass();
        check(r.wheel.aimed() == 2u, "aimed");
        r.in.mouse_x = -0.05f;
        r.pass();
        check(!r.wheel.aimed(), "back in the middle aims nowhere");
        r.in.key = false;
        r.pass();
        check(!r.wheel.open() && r.chose_nothing(), "... and plays nothing");
    }
    // The key tapped, then the mouse and A, or the key again.
    {
        Rig r;
        r.in.key = true;
        r.pass();
        r.in.key = false;
        r.pass();
        check(r.wheel.open() && !r.wheel.held() && r.wheel.mouse(), "a tapped key leaves the wheel open");
        r.in.mouse_y = -0.05f;
        r.pass();
        r.in.mouse_y = 0.05f;
        r.pass();
        check(r.wheel.aimed() == 0u, "a tapped wheel keeps the mouse's aim");
        r.in.key = true;
        r.pass();
        check(!r.wheel.open() && r.chose_nothing(), "the key closes it");
    }
    // The mouse is the key's: it does not aim a pad's wheel.
    {
        Rig r;
        r.hold();
        r.in.mouse_x = 0.5f;
        r.pass();
        check(!r.wheel.aimed() && !r.wheel.mouse(), "the mouse leaves a pad's wheel alone");
    }
    // The digits, while the key is held and after a tap.
    for (const bool held : {true, false})
        for (std::size_t i = 0; i < 8; ++i) {
            Rig r;
            r.in.key = true;
            r.pass();
            r.in.key = held;
            r.pass();
            r.in.digits[i] = true;
            r.pass();
            check(!r.wheel.open() && r.chose(i), "a digit plays its place at once");
            r.in.digits[i] = false;
            r.in.key = false;
            r.pass();
            check(!r.wheel.open() && r.chose_nothing(), "... once");
        }
    {
        Rig r;
        r.in.digits[2] = true;
        r.pass();
        check(!r.wheel.open() && r.chose_nothing(), "a digit without a wheel does nothing");
        r.in.key = true;
        r.passes(3);
        check(r.wheel.open() && r.chose_nothing(), "a digit held since before is no choice");
        Rig second; // (the digits are player 1's)
        second.down(pad_button::up, 1);
        second.pass();
        second.in.digits[2] = true;
        second.pass();
        check(second.wheel.open() && second.wheel.player() == 1 && second.chose_nothing(), "the digits do not play for player 2");
    }
    // The direct keys: at once, without a wheel.
    {
        Rig r;
        r.in.direct[4] = true;
        r.pass();
        check(!r.wheel.open() && r.chose(4), "a direct key plays its place without a wheel");
        r.passes(5);
        check(r.chose_nothing(), "... once a press");
        r.in.direct[4] = false;
        r.in.allowed[0] = false;
        r.pass();
        r.in.direct[4] = true;
        r.pass();
        check(r.chose_nothing(), "not while its player may not");
        r.in.allowed[0] = true;
        r.pass();
        check(r.chose_nothing(), "... and not when he may again with the key still down");
        Rig open;
        open.tap();
        open.in.direct[1] = true;
        open.pass();
        check(open.wheel.open() && open.chose_nothing(), "not while a wheel is open");
    }
}

// Every condition alone keeps the wheel shut and leaves D-pad up to the game.
void gates() {
    for (std::size_t p = 0; p < 4; ++p) {
        Rig r;
        r.in.allowed[p] = false;
        r.down(pad_button::up, p);
        const auto& live = r.pass();
        check(!r.wheel.open() && live[p].buttons == pad_button::up, "a player who may not: D-pad up is the game's, player " + std::to_string(p + 1));
        // Allowed again: the held button opens nothing, a new press does.
        r.in.allowed[p] = true;
        r.passes(5);
        check(!r.wheel.open() && r.live[p].buttons == pad_button::up, "a button held through a closed gate does not open it");
        r.up(pad_button::up, p);
        r.pass();
        r.down(pad_button::up, p);
        r.pass();
        check(r.wheel.open() && r.wheel.player() == int(p) && neutral(r.live[p]), "a new press does");
    }
    // The key the same.
    {
        Rig r;
        r.in.allowed[0] = false;
        r.in.key = true;
        r.pass();
        r.in.allowed[0] = true;
        r.passes(5);
        check(!r.wheel.open(), "the key held through a closed gate");
    }
    // The panels' buttons and START, held or let go up to 12 steps ago.
    for (const auto button : kPanelButtons) {
        {
            Rig r;
            r.down(button);
            r.pass();
            r.down(pad_button::up);
            const auto& live = r.pass();
            check(!r.wheel.open() && live[0].buttons == (button | pad_button::up), "a panel button is held: D-pad up is the game's");
        }
        for (const int steps : {1, 11, 12, 13}) {
            Rig r;
            r.down(button);
            r.pass(); // (the last step it is held)
            r.up(button);
            r.passes(steps - 1);
            r.down(pad_button::up);
            const auto& live = r.pass();
            const bool opens = steps > 12;
            check(r.wheel.open() == opens, "a panel may be on its way for 12 steps: " + std::to_string(steps));
            check(opens ? neutral(live[0]) : live[0].buttons == pad_button::up, "... and D-pad up is the game's meanwhile");
        }
        // With a long input delay for that and two steps more, never shorter than 12.
        for (const int delay : {0, 10, 11, 15})
            for (const int more : {0, 1}) {
                const int shut = std::max(12, delay + 2);
                Rig r;
                r.in.delay = delay;
                r.down(button);
                r.pass();
                r.up(button);
                r.passes(shut + more - 1);
                r.down(pad_button::up);
                r.pass();
                check(r.wheel.open() == (more > 0), "a panel on its way at an input delay of " + std::to_string(delay));
            }
        // Another pad's panel is no reason.
        Rig r;
        r.down(button, 1);
        r.pass();
        r.down(pad_button::up);
        r.pass();
        check(r.wheel.open() && r.wheel.player() == 0, "another player's panel does not matter");
    }
    // A step count that jumped back (a loaded state) keeps nothing shut for long.
    {
        Rig r;
        r.press(pad_button::l);
        r.in.tick = 5;
        r.passes(14);
        r.down(pad_button::up);
        r.pass();
        check(r.wheel.open(), "a loaded state's earlier steps");
    }
    // The open wheel closes at once without a choice.
    for (const bool held : {true, false}) {
        Rig r;
        if (held) r.hold();
        else r.tap();
        r.aim(1, 0);
        r.pass();
        r.in.allowed[0] = false;
        r.up(pad_button::up);
        r.down(pad_button::a);
        r.pass();
        check(!r.wheel.open() && r.chose_nothing(), "a hit closes the wheel without a choice");
        r.in.allowed[0] = true;
        r.passes(5);
        check(!r.wheel.open(), "it stays closed");
    }
    {
        Rig r;
        r.hold();
        r.in.allowed[0] = false;
        r.pass();
        r.in.allowed[0] = true;
        r.passes(5);
        check(!r.wheel.open(), "the button held on does not open it again");
        // close(): a choice nobody took goes too.
        Rig c;
        c.tap();
        c.wheel.close();
        check(!c.wheel.open() && c.chose_nothing(), "close() closes without a choice");
        c.in.direct[0] = true;
        c.pass();
        c.wheel.close();
        check(c.chose_nothing(), "close() drops a choice nobody took");
    }
}

// What the game's pads see.
void inputs() {
    // The pass that opens it is neutral already, all fields; so is every other.
    {
        Rig r;
        r.raw[0] = {pad_button::up | pad_button::a | pad_button::x, pad_direction::positive_y, pad_direction::negative_x, {0.5f, 1}, {0, 0.3f}};
        check(neutral(r.pass()[0]) && r.wheel.open(), "the opening pass is neutral");
        r.aim(1, 0);
        for (int i = 0; i < 40; ++i) check(neutral(r.pass()[0]), "the open wheel's pad is neutral");
    }
    // After the choice nothing that is held goes through until it was let go once.
    struct Case {
        const char* name;
        std::uint32_t held;
    };
    for (const auto& c : {Case{"attack", pad_button::a}, Case{"guard", pad_button::b}, Case{"D-pad up", pad_button::up}}) {
        Rig r;
        r.tap();
        r.press(pad_button::right);
        r.down(c.held);
        check(neutral(r.pass()[0]) && !r.wheel.open(), std::string("the closing press does not reach the game: ") + c.name);
        for (int i = 0; i < 30; ++i) check(neutral(r.pass()[0]), std::string("... while it is held: ") + c.name);
        r.up(c.held);
        check(neutral(r.pass()[0]), "let go");
        r.in.allowed[0] = false; // (so D-pad up opens no new wheel)
        r.down(c.held);
        check(r.pass()[0].buttons == c.held, std::string("the next press does: ") + c.name);
    }
    // The weapon change: D-pad left and right held as the wheel closes.
    for (const auto side : {pad_button::left, pad_button::right}) {
        Rig r;
        r.tap();
        r.down(side);
        r.pass();
        r.down(pad_button::a);
        check(neutral(r.pass()[0]) && !r.wheel.open(), "A plays the stepped place");
        r.up(pad_button::a);
        check(neutral(r.pass()[0]), "the D-pad that stepped changes no weapon");
        r.up(side);
        r.pass();
        r.down(side);
        check(r.pass()[0].buttons == side, "a new press does");
    }
    // The sticks and the keys' directions, each on its own.
    {
        Rig r;
        r.hold();
        r.raw[0].stick = {1, 0};
        r.raw[0].stick_directions = pad_direction::positive_y | pad_direction::positive_x;
        r.raw[0].c_stick_directions = pad_direction::negative_y;
        r.aim(0, 1);
        r.pass();
        r.up(pad_button::up);
        check(neutral(r.pass()[0]) && r.chose(0), "chosen with everything held");
        r.raw[0].c_stick = {0.2f, 0.4f}; // (on its way back)
        check(neutral(r.pass()[0]), "a stick on its way back is still held");
        r.aim(0, 0);
        r.pass();
        r.aim(0, -1);
        check(r.pass()[0].c_stick == PadStick{0, -1} && r.live[0].stick == PadStick{}, "the right stick works again, the left one waits");
        r.raw[0].stick_directions = pad_direction::positive_x | pad_direction::negative_y;
        check(r.pass()[0].stick_directions == pad_direction::negative_y, "a new direction key works beside the held one");
        r.raw[0].stick_directions = 0;
        r.raw[0].c_stick_directions = 0;
        r.raw[0].stick = {};
        r.pass();
        r.raw[0].stick = {0, 1};
        r.raw[0].stick_directions = pad_direction::positive_x;
        r.raw[0].c_stick_directions = pad_direction::negative_y;
        r.pass();
        check(same(r.live[0], r.raw[0]), "everything let go once is the game's again");
    }
    // Guard after a hit closed the wheel: at once, with the rest still held.
    {
        Rig r;
        r.hold();
        r.aim(1, 0);
        r.pass();
        r.in.allowed[0] = false;
        check(neutral(r.pass()[0]) && !r.wheel.open(), "a hit closes the wheel");
        r.down(pad_button::b);
        check(r.pass()[0].buttons == pad_button::b && r.live[0].c_stick == PadStick{}, "guard works in the pass it is pressed");
    }
    // The other pads are never touched, while and after.
    {
        Rig r;
        const HostPadInput other{pad_button::a | pad_button::left, pad_direction::positive_x, pad_direction::positive_y, {1, 0}, {0, -1}};
        r.raw[1] = other;
        r.raw[2].buttons = pad_button::b;
        const auto untouched = [&] { return same(r.live[1], r.raw[1]) && same(r.live[2], r.raw[2]) && same(r.live[3], r.raw[3]); };
        r.down(pad_button::up);
        r.pass();
        check(r.wheel.open() && untouched(), "the other pads as they are: the opening");
        for (int i = 0; i < 30; ++i) {
            r.raw[1].buttons ^= pad_button::x;
            r.pass();
            check(untouched(), "... while it is open");
        }
        r.up(pad_button::up);
        r.pass();
        check(!r.wheel.open() && untouched(), "... as it closes");
        r.raw[1].buttons |= pad_button::b;
        r.pass();
        check(untouched(), "... and after");
    }
    // Two at once: one wheel, player 1's; player 2's press is the game's.
    {
        Rig r;
        r.down(pad_button::up, 0);
        r.down(pad_button::up, 1);
        r.pass();
        check(r.wheel.open() && r.wheel.player() == 0 && neutral(r.live[0]) && r.live[1].buttons == pad_button::up, "two at once: player 1's wheel");
        r.wait(0.4);
        r.up(pad_button::up, 0);
        r.pass();
        r.passes(5);
        check(!r.wheel.open(), "player 2's held button opens none when it closes");
        r.up(pad_button::up, 1);
        r.pass();
        r.aim(0, 1, 1);
        r.down(pad_button::up, 1);
        r.wait(0.4);
        check(r.wheel.open() && r.wheel.player() == 1 && neutral(r.live[1]), "his next press does");
        r.press(pad_button::b, 0);
        check(r.wheel.open(), "player 1's buttons do not close it");
        r.up(pad_button::up, 1);
        r.pass();
        check(!r.wheel.open() && r.chose(0, 1), "the choice is player 2's");
    }
}
} // namespace

int main() {
    try {
        sectors();
        holding();
        tapping();
        keyboard();
        gates();
        inputs();
    } catch (const std::exception& error) {
        std::cerr << "gesture_wheel tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "gesture_wheel tests passed (" << checks << " checks)\n";
    return 0;
}
