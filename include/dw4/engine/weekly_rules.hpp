#pragma once

#include "dw4/engine/timed_run.hpp"

#include <chrono>

namespace dw4::engine::timed {

// RUN_STATE carries the start Monday, even when a party finishes after
// midnight. Derive the rotation from that value only. Never read a local
// clock, the next lobby offer or a player's options during simulation.
struct WeeklyRules {
    bool no_healing{}, one_life{};
    const char* label() const {
        if (no_healing) return one_life ? "No HP healing. One life." : "No HP healing. No loot.";
        return one_life ? "One life. No loot." : "EXP only. No loot.";
    }
    constexpr bool blocks_disk(int row) const { return no_healing && ((row >= 0 && row <= 2) || row == 9); }
    constexpr bool blocks_tech(int row) const { return no_healing && row >= 40 && row <= 49; }
};

inline WeeklyRules weekly_rules(const Rules& r) {
    if (r.kind != Kind::weekly) return {};
    using namespace std::chrono;
    constexpr auto start = sys_days(year{2027}/January/4);
    const auto date = year{int(r.week / 10000)}/month{r.week / 100 % 100}/day{r.week % 100};
    if (!date.ok() || r.week < 20270104 || r.week > 99991231) return {false, r.one_life()};
    const auto rotation = (sys_days(date) - start).count() / 7 % 4;
    return {rotation == 0 || rotation == 3, r.one_life() || rotation == 1 || rotation == 3};
}

inline WeeklyRules active_weekly_rules(const State& r) {
    return r.active() ? weekly_rules(r.rules) : WeeklyRules{};
}

} // namespace dw4::engine::timed
