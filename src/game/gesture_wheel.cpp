#include "gesture_wheel.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

// The gesture wheel's logic (gesture_wheel.hpp): no window, no device, no
// drawing; the times and the inputs are the caller's.

namespace dw4::game {
namespace {

// The mouse aims once its summed way passes a small one, and the sum stays
// within reach of it, so turning round takes a short move (window heights).
constexpr float kMouseAim = 0.03f;
constexpr float kMouseReach = 0.08f;

// Straight up, then clockwise (up positive).
constexpr float kDiagonal = 0.70710678f;
constexpr GesturePoint kDirections[kGesturePlaces] = {{0, 1},  {kDiagonal, kDiagonal},   {1, 0},  {kDiagonal, -kDiagonal},
                                                      {0, -1}, {-kDiagonal, -kDiagonal}, {-1, 0}, {-kDiagonal, kDiagonal}};

// What of a pad's input is still held since its wheel closed.
struct Latch {
    std::uint32_t buttons = 0, stick_directions = 0, c_stick_directions = 0;
    bool stick = false, c_stick = false;
};
bool moved(const PadStick& stick) { return stick.x != 0 || stick.y != 0; }
Latch held_inputs(const HostPadInput& in) {
    return {in.buttons, in.stick_directions, in.c_stick_directions, moved(in.stick), moved(in.c_stick)};
}
// What was let go leaves the latch; what is still held in it stays neutral.
void latch(std::uint32_t& kept, std::uint32_t& bits) {
    kept &= bits;
    bits &= ~kept;
}
void latch(bool& kept, PadStick& stick) {
    kept = kept && moved(stick);
    if (kept) stick = {};
}

} // namespace

struct GestureWheel::Impl {
    GestureWheelInput before; // the devices at the last pass (a press is an edge, also of what was held behind a closed gate)

    bool open = false;
    int player = 0;
    bool by_key = false;      // the key opened it (its release chooses), else the pad's button
    bool held = false;        // ... and is held since
    double opened = 0;
    double last_input = 0;    // a tapped wheel's idle time
    std::optional<std::size_t> aim;
    bool stick_aim = false;   // the stick set the aim: while held it goes a moment after the stick sprang back
    std::optional<double> centred; // the stick is back since
    float mouse_x = 0, mouse_y = 0;

    std::optional<GestureChoice> choice;

    std::array<std::optional<std::uint64_t>, 4> panel_tick; // when L, R, Z or START was held last
    std::array<bool, 4> closed{};                           // closed since the last filter(): what is held then is latched
    std::array<Latch, 4> latches{};

    void start(int p, bool key, double now) {
        open = held = true;
        player = p;
        by_key = key;
        opened = last_input = now;
        aim.reset();
        stick_aim = false;
        centred.reset();
        mouse_x = mouse_y = 0;
    }
    void shut() {
        if (!open) return;
        open = held = false;
        aim.reset();
        closed[std::size_t(player)] = true;
    }
    void choose(std::size_t place) {
        choice = GestureChoice{player, place};
        shut();
    }

    // The simulation runs behind the pad by the input delay: a panel may still
    // be on its way when the button that opens it is up again.
    void note_panels(const GestureWheelInput& in) {
        const auto steps = std::max(kPanelSteps, std::uint64_t(std::max(in.delay, 0)) + 2);
        for (std::size_t p = 0; p < 4; ++p) {
            auto& last = panel_tick[p];
            // (The step count jumps back when a state is loaded: counted from there.)
            if (in.pads[p].panel || (last && *last > in.tick)) last = in.tick;
            else if (last && in.tick - *last > steps) last.reset();
        }
    }

    void take_aim(const GestureWheelInput& in) {
        const auto& pad = in.pads[std::size_t(player)];
        // (Only a tilt that goes on keeps its place past the border.)
        if (const auto place = gesture_sector(pad.aim_x, pad.aim_y, kAimStart, stick_aim && !centred ? aim : std::nullopt)) {
            aim = place;
            stick_aim = true;
            centred.reset();
            mouse_x = mouse_y = 0;
            last_input = in.now;
            return;
        }
        if (!centred) centred = in.now;
        if (by_key && (in.mouse_x != 0 || in.mouse_y != 0)) {
            mouse_x += in.mouse_x;
            mouse_y += in.mouse_y;
            if (const float way = std::hypot(mouse_x, mouse_y); way > kMouseReach) {
                mouse_x *= kMouseReach / way;
                mouse_y *= kMouseReach / way;
            }
            last_input = in.now;
            if (const auto place = gesture_sector(mouse_x, -mouse_y, kMouseAim, stick_aim ? std::nullopt : aim)) {
                aim = place;
                stick_aim = false;
            } else if (held && !stick_aim) {
                aim.reset(); // (back in the middle: releasing just closes)
            }
        }
        if (held && stick_aim && in.now - *centred > kAimKeepSeconds) aim.reset();
    }

    // One pass of the open wheel (also the one that opened it).
    void steer(const GestureWheelInput& in, const GestureWheelInput& was) {
        const auto p = std::size_t(player);
        const auto& pad = in.pads[p];
        const auto& pad_was = was.pads[p];
        take_aim(in);
        if (player == 0)
            for (std::size_t i = 0; i < in.digits.size(); ++i)
                if (in.digits[i] && !was.digits[i]) return choose(i);
        if (pad.close && !pad_was.close) return shut();
        if (held) {
            if (by_key ? in.key : pad.button) return;
            if (aim) return choose(*aim); // (however quick the flick was)
            if (in.now - opened > kHoldSeconds) return shut();
            held = false; // a tap: it stays open
            last_input = in.now;
        }
        if ((pad.up && !pad_was.up) || (pad.button && !pad_was.button) || (player == 0 && in.key && !was.key)) return shut();
        const bool left = pad.left && !pad_was.left, right = pad.right && !pad_was.right;
        if (left != right) {
            // (Nothing aimed: the first step shows the top place.)
            aim = aim ? (*aim + (right ? 1 : kGesturePlaces - 1)) % kGesturePlaces : 0;
            stick_aim = false;
            mouse_x = mouse_y = 0;
            last_input = in.now;
        }
        if (pad.play && !pad_was.play) {
            last_input = in.now;
            if (aim) return choose(*aim);
        }
        if (in.now - last_input >= kIdleSeconds) shut();
    }
};

GestureWheel::GestureWheel() : impl_(std::make_unique<Impl>()) {}
GestureWheel::~GestureWheel() = default;

void GestureWheel::update(const GestureWheelInput& input) {
    auto& s = *impl_;
    const GestureWheelInput was = std::exchange(s.before, input);
    s.note_panels(input);
    const bool was_open = s.open;
    if (s.open && !input.allowed[std::size_t(s.player)]) s.shut();
    if (!s.open)
        for (int p = 0; p < 4 && !s.open; ++p) {
            const auto i = std::size_t(p);
            if (!input.allowed[i] || s.panel_tick[i]) continue;
            const bool button = input.pads[i].button && !was.pads[i].button;
            const bool key = p == 0 && input.key && !was.key;
            if (button || key) s.start(p, !button, input.now);
        }
    if (s.open) {
        s.steer(input, was);
        return;
    }
    // The direct keys, without a wheel.
    if (was_open || !input.allowed[0]) return;
    for (std::size_t i = 0; i < input.direct.size(); ++i)
        if (input.direct[i] && !was.direct[i]) {
            s.choice = GestureChoice{0, i};
            return;
        }
}

void GestureWheel::filter(std::array<HostPadInput, 4>& live) {
    auto& s = *impl_;
    for (std::size_t p = 0; p < live.size(); ++p) {
        auto& in = live[p];
        if (s.open && s.player == int(p)) {
            in = {};
            continue;
        }
        auto& kept = s.latches[p];
        if (std::exchange(s.closed[p], false)) kept = held_inputs(in);
        latch(kept.buttons, in.buttons);
        latch(kept.stick_directions, in.stick_directions);
        latch(kept.c_stick_directions, in.c_stick_directions);
        latch(kept.stick, in.stick);
        latch(kept.c_stick, in.c_stick);
    }
}

void GestureWheel::close() {
    impl_->shut();
    impl_->choice.reset();
}

bool GestureWheel::open() const { return impl_->open; }
int GestureWheel::player() const { return impl_->player; }
bool GestureWheel::held() const { return impl_->held; }
bool GestureWheel::mouse() const { return impl_->open && impl_->by_key; }
std::optional<std::size_t> GestureWheel::aimed() const { return impl_->aim; }
std::optional<GestureChoice> GestureWheel::take_choice() { return std::exchange(impl_->choice, std::nullopt); }

std::optional<std::size_t> gesture_sector(float x, float y, float dead_zone, std::optional<std::size_t> aimed) {
    const float way = x * x + y * y;
    if (!(way > 0) || way < dead_zone * dead_zone) return std::nullopt;
    if (aimed) {
        constexpr float kStays = 0.52056705f; // tan 27.5 degrees
        const auto& to = kDirections[*aimed % kGesturePlaces];
        const float along = x * to.x + y * to.y, beside = std::abs(x * to.y - y * to.x);
        if (along > 0 && beside <= along * kStays) return *aimed % kGesturePlaces;
    }
    // (Compared with the border's slope instead of an angle: the same place on
    // every machine. A direction exactly on a border is the straight one's.)
    constexpr float kSlope = 0.41421356f; // tan 22.5 degrees
    const float ax = std::abs(x), ay = std::abs(y);
    if (ax <= ay * kSlope) return y > 0 ? 0 : 4;
    if (ay <= ax * kSlope) return x > 0 ? 2 : 6;
    if (x > 0) return y > 0 ? 1 : 3;
    return y > 0 ? 7 : 5;
}

GesturePoint gesture_place_point(std::size_t place) {
    const auto& to = kDirections[place % kGesturePlaces];
    return {320.0f + 128.0f * to.x, 0.44f * 480.0f - 100.0f * to.y};
}

} // namespace dw4::game
