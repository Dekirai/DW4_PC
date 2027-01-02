#pragma once

#include "dw4/engine/timed_run.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>

namespace dw4::engine { class Engine; }
namespace dw4::game {
struct AchievementProfile;

// Presentation only. Keep the pre-finish times while the result is visible,
// even after the host has written a faster run to the local profile.
struct TimedBest {
    std::string key;
    std::int64_t total{};
    std::array<std::int64_t, engine::timed::story.size() - 2> bosses{};
};
struct TimedSplit {
    std::string_view name;
    std::int64_t elapsed{}, best{};
    bool done{};
};
struct TimedDisplay {
    std::string_view title;
    std::int64_t elapsed{}, best{};
    std::array<TimedSplit, engine::timed::story.size() - 2> splits{};
    int rows{}, done{};
    bool finished{}, retry{};
};

inline std::string timed_text(std::int64_t ms) {
    char text[32]{};
    std::snprintf(text, sizeof text, "%llu:%02u.%02u", static_cast<unsigned long long>(ms / 60000),
                  unsigned(ms / 1000 % 60), unsigned(ms / 10 % 100));
    return text;
}

inline std::string timed_delta(std::int64_t ms, std::int64_t best) {
    if (best <= 0) return "--";
    const auto delta = ms / 10 - best / 10; // compare the displayed hundredths
    return (delta < 0 ? "-" : delta > 0 ? "+" : "") + timed_text((delta < 0 ? -delta : delta) * 10);
}

inline TimedDisplay timed_display(const engine::timed::State& r, const TimedBest& before) {
    using namespace engine::timed;
    TimedDisplay out;
    if (r.rules.practice() || (!r.active() && !r.summary()) || (r.summary() && r.wait >= 600)) return out;
    out.title = title(r.rules.kind, r.rules.course);
    out.elapsed = std::int64_t(milliseconds(r.total()));
    out.best = before.total;
    out.finished = r.cleared;
    const int count = r.rules.bosses();
    if (count == 0) return out;
    // The final three visits are one fight. Keep the combined split running
    // through Daemon's first two victories, even if the group leaves early.
    out.done = std::min(int(r.won), count - 1) + int(r.cleared);
    out.rows = r.summary() ? out.done : std::min(int(r.index) + 1, count);
    for (int i = 0; i < out.rows; ++i) {
        const auto ticks = r.ticks[i] + (i == count - 1 ? r.ticks[i + 1] + r.ticks[i + 2] : 0);
        out.splits[i] = {r.rules.arena(i).name, std::int64_t(milliseconds(ticks)), before.bosses[i], i < out.done};
    }
    return out;
}

// Only committed steps update the on-device best times. The board and the
// weekly reward belong to the relay.
bool record_timed_result(const engine::Engine& game, AchievementProfile& profile, bool assisted, TimedBest& previous);
TimedDisplay draw_timed_hud(const engine::Engine& game, int slot, const AchievementProfile& profile, const TimedBest& previous,
                            bool travel_enabled, std::uint32_t weekly_target = 0);
} // namespace dw4::game
