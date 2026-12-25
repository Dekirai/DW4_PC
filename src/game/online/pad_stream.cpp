#include "pad_stream.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace dw4::game::online {

void PadStream::start(std::uint32_t next, const WirePad& held) {
    *this = {};
    next_ = kept_from_ = next;
    given_ = held;
    seen_ = std::uint16_t(~held.buttons);
    risen_.fill(next);
    left_.was_pushed = Stick{held.lx, held.ly}.pushed();
    right_.was_pushed = Stick{held.rx, held.ry}.pushed();
}

void PadStream::take(Flick& flick, Stick own) {
    if (own.pushed() && !flick.was_pushed) flick.pending = own;
    flick.was_pushed = own.pushed();
}

PadStream::Stick PadStream::give(Flick& flick, Stick own) {
    const auto pending = std::exchange(flick.pending, std::nullopt);
    return pending && !own.pushed() ? *pending : own;
}

void PadStream::take(const WirePad& own) {
    for (std::size_t b = 0; b < kButtons; ++b) {
        // (The level after the changes that are due: the last sample's.)
        const unsigned last = ((given_.buttons >> b) ^ due_[b]) & 1u;
        if (last != ((own.buttons >> b) & 1u) && due_[b] < std::numeric_limits<std::uint8_t>::max() - 1) ++due_[b];
    }
    take(left_, {own.lx, own.ly});
    take(right_, {own.rx, own.ry});
}

WirePad PadStream::give(const WirePad& own) {
    WirePad pad;
    pad.buttons = given_.buttons;
    for (std::size_t b = 0; b < kButtons; ++b) {
        if (!due_[b]) continue;
        --due_[b];
        const auto bit = std::uint16_t(1u << b);
        pad.buttons = std::uint16_t(pad.buttons ^ bit);
        if (pad.buttons & bit) {
            risen_[b] = next_;
            seen_ = std::uint16_t(seen_ & ~bit);
        }
    }
    const auto left = give(left_, {own.lx, own.ly}), right = give(right_, {own.rx, own.ry});
    pad.lx = left.x;
    pad.ly = left.y;
    pad.rx = right.x;
    pad.ry = right.y;
    kept_[next_ % kKept] = pad;
    ++next_;
    if (next_ - kept_from_ > kKept) kept_from_ = next_ - std::uint32_t(kKept);
    return given_ = pad;
}

void PadStream::take_back(std::uint32_t tick, const WirePad& played) {
    const auto due = due_;
    const std::uint32_t end = next_;
    due_ = {};
    left_ = {Stick{played.lx, played.ly}.pushed(), std::nullopt};
    right_ = {Stick{played.rx, played.ry}.pushed(), std::nullopt};
    given_ = played;
    // (From the oldest press no sealed tick has on: a button that has nothing due before `tick` stays as it was played.)
    std::uint32_t first = tick;
    for (std::size_t b = 0; b < kButtons; ++b)
        if (!(seen_ >> b & 1u)) first = std::min(first, risen_[b]);
    for (std::uint32_t t = std::max(first, kept_from_); t < end; ++t) {
        WirePad pad = kept_[t % kKept];
        if (t < tick) {
            pad.lx = played.lx, pad.ly = played.ly, pad.rx = played.rx, pad.ry = played.ry;
            for (std::size_t b = 0; b < kButtons; ++b)
                if ((seen_ >> b & 1u) || t < risen_[b]) pad.buttons = std::uint16_t((pad.buttons & ~(1u << b)) | (played.buttons & (1u << b)));
        }
        take(pad);
    }
    for (std::size_t b = 0; b < kButtons; ++b) due_[b] = std::uint8_t(due_[b] + due[b]);
    next_ = kept_from_ = tick;
}

void PadStream::sealed(std::uint32_t tick, std::uint16_t buttons) {
    if (!sealed_tick_ || tick > *sealed_tick_) {
        sealed_tick_ = tick;
        sealed_ = buttons;
    }
    for (std::size_t b = 0; b < kButtons; ++b)
        if ((buttons >> b & 1u) && tick >= risen_[b]) seen_ = std::uint16_t(seen_ | 1u << b);
}

void PadStream::late(std::span<WirePad> pads) const {
    if (pads.empty()) return;
    const auto keep = std::uint16_t(~seen_ | (sealed_ & pads.back().buttons));
    for (auto& pad : pads) pad.buttons = std::uint16_t(pad.buttons & keep);
}

} // namespace dw4::game::online
