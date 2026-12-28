#pragma once

// The own pads of an online member, tick by tick (docs/SEAMLESS.md 6.4). The
// host samples one pad a step; with an input delay of d the pad sampled at
// tick t is for tick t + d. When d grows, one sample fills several ticks; when
// it shrinks, samples find their tick taken already. This class decides what
// each tick gets, so that the game sees every press of a button exactly once:
//   - a button that went down and up in samples without a tick of their own
//     (or up and down again) goes through its changes one a tick, from the
//     next free tick on; it is back in step with the samples as soon as it
//     rests for as many samples as it is behind;
//   - a stick plays the newest sample; a push that began and ended in samples
//     without a tick goes with the next free tick;
//   - a longer delay repeats the sample it is noticed with, so a press is not
//     later than the old delay had it and a held direction has no gap.
#include "pad_wire.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace dw4::game::online {

class PadStream {
public:
    // The next pad is for tick `next`; `held` is what the ticks before it play.
    void start(std::uint32_t next, const WirePad& held = {});
    // A member that plays alone runs every sample at once: the next pad is for
    // `tick`, whatever was handed out. Changes still due stay due.
    void rebase(std::uint32_t tick) {
        if (next_ != tick) next_ = kept_from_ = tick;
    }
    std::uint32_t next() const { return next_; }
    // A leader's first INPUTs have already gone out at the time its
    // playout clock changes. The new clock needs the exact same values.
    std::optional<WirePad> handed(std::uint32_t tick) const {
        if (tick < kept_from_ || tick >= next_) return std::nullopt;
        return kept_[tick % kKept];
    }

    // A picture between two ticks may see a change no tick of its own can
    // take (Frontier). Remember it as sample() would with a full delay line.
    void take(const WirePad& own);

    // The sample taken for `tick`: hand_out(tick, pad) for every tick up to
    // tick + delay that has no pad yet (none after the delay shrank).
    template <class F> void sample(std::uint32_t tick, int delay, const WirePad& own, F&& hand_out) {
        take(own);
        for (const std::uint32_t last = tick + std::uint32_t(delay); next_ <= last;) {
            const std::uint32_t at = next_;
            hand_out(at, give(own));
        }
    }

    // The pads handed out for `tick` and later are not played (the member
    // plays alone from there): their presses are due again from `tick` on, and
    // so is a press before it that came too late for every sealed tick.
    // `played` is the pad of the tick before.
    void take_back(std::uint32_t tick, const WirePad& played);

    // The buttons tick `tick` plays for this member: sealed by the relay, or
    // run alone. In any order.
    void sealed(std::uint32_t tick, std::uint16_t buttons);
    // Pads handed out in a row that come after their ticks (a run through a
    // backlog), without the rest of a press the group has seen already: a
    // button in a late pad counts as a new press there once the group let go
    // of it. It stays while it is held on both sides.
    void late(std::span<WirePad> pads) const;

private:
    static constexpr std::size_t kButtons = 16;
    static constexpr std::size_t kKept = 64; // pads kept for take_back (the delay is 15 at most)

    WirePad give(const WirePad& own);

    struct Stick {
        std::int8_t x = 0, y = 0;
        bool pushed() const { return int(x) * x + int(y) * y >= 877; } // 0.4 of 74 steps: where the game sees a direction
    };
    struct Flick {
        bool was_pushed = false;      // the last sample pushed
        std::optional<Stick> pending; // a push no tick has had
    };
    static void take(Flick& flick, Stick own);
    static Stick give(Flick& flick, Stick own);

    std::uint32_t next_ = 0;
    WirePad given_{};                             // the last pad handed out
    std::array<std::uint8_t, kButtons> due_{};    // changes of each button after given_ no tick has had
    Flick left_, right_;
    std::array<WirePad, kKept> kept_{};           // by tick
    std::uint32_t kept_from_ = 0;                 // the first tick kept_ has
    std::array<std::uint32_t, kButtons> risen_{}; // the tick of each button's last press handed out
    std::uint16_t seen_ = 0xFFFF;                 // buttons whose last press is in such a tick (or that had none)
    std::uint16_t sealed_ = 0;                    // the newest sealed tick's buttons
    std::optional<std::uint32_t> sealed_tick_;
};

} // namespace dw4::game::online
