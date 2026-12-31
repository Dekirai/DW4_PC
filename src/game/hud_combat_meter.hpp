#pragma once

// Host only. One sample per confirmed simulation step, independent of how
// often a window or a second screen presents that step.
#include "dw4/engine/port_events.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <span>

namespace dw4::game {

struct CombatReadout {
    int player{}; // 1..4, 0 while off
    int seconds{};
    std::int64_t dps{}, exp_per_minute{};
};

class CombatMeter {
public:
    struct Owner {
        std::uint64_t visit{}, undone{};
        std::uint32_t character{};
        int form{}, slot{};
        bool operator==(const Owner&) const = default;
    };

    void reset() {
        entries_.clear();
        time_ = damage_ = exp_ = 0;
        shown_ = {};
    }

    void step(Owner owner, bool running, std::span<const engine::PortEvent> events) {
        if (owner != owner_) {
            reset();
            owner_ = owner;
        }
        if (owner.slot < 0 || owner.slot >= 4) return;
        shown_.player = owner.slot + 1;
        Entry next{};
        for (const auto& event : events) {
            if (event.slot != owner.slot || event.value <= 0) continue;
            using Kind = engine::PortEvent::Kind;
            if (event.kind == Kind::damage_dealt || event.kind == Kind::practice_damage) next.damage += event.value;
            if (event.kind == Kind::exp_earned) next.exp += event.value;
        }
        const bool credit = next.damage || next.exp;
        // A hit on the step that opens a window or starts a demo still counts.
        if (!credit && (!running || entries_.empty())) return;
        ++time_;
        while (!entries_.empty() && time_ - entries_.front().at >= kWindow) {
            damage_ -= entries_.front().damage;
            exp_ -= entries_.front().exp;
            entries_.pop_front();
        }
        if (entries_.empty()) {
            // Idle for a full minute: time the next encounter from its first hit.
            time_ = credit ? 1 : 0;
            shown_ = {owner.slot + 1};
        }
        if (credit) {
            next.at = time_;
            entries_.push_back(next);
            damage_ += next.damage;
            exp_ += next.exp;
        }
        // Wait for a second of play before extrapolating. Refresh at 4 Hz.
        if (time_ < 60 || time_ % 15 != 0) return;
        const double seconds = std::min(time_, kWindow) * (1001.0 / 60000.0);
        shown_ = {owner.slot + 1, int(std::lround(seconds)), std::llround(double(damage_) / seconds),
                  std::llround(double(exp_) * 60 / seconds)};
    }

    CombatReadout readout() const { return shown_; }

private:
    static constexpr std::int64_t kWindow = 60 * 60000 / 1001; // whole NTSC steps in a minute
    struct Entry {
        std::int64_t at{}, damage{}, exp{};
    };
    Owner owner_{};
    CombatReadout shown_{};
    std::deque<Entry> entries_; // only steps with credit, at most kWindow
    std::int64_t time_{}, damage_{}, exp_{};
};

} // namespace dw4::game
