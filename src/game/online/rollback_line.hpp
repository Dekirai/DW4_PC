#pragma once

// The line a session with rollback writes about its last ten seconds (stage E, docs/ROLLBACK_E.md):
//
//   rollback: on p 4 of 5, depth avg 3.4 p95 4 max 9, ticks 600 re-run 2040 corrected 212 own 0, stood 0, cost 2.1 / 3.0 / 5.2 ms, restores 598, falls 0
//
// The scenarios of the online test read it, so its text is a contract: a new number goes to the end. A client without
// rollback never writes one. Every number is of the window, p and the delay stand as they are at its end.
#include <cstdint>
#include <cstdio>
#include <string>

namespace dw4::game::online {

struct RollbackWindow {
    int p{};                    // how far the picture is ahead of the playout clock (0: the delayed mode)
    int delay{};                // the input delay the relay gave this member
    double depth_avg{};         // the guessed ticks on the screen, once per tick shown
    int depth_p95{}, depth_max{};
    std::uint64_t ticks{};      // sealed ticks run
    std::uint64_t rerun{};      // guessed steps run, every run of a tick counted
    std::uint64_t corrected{};  // sealed ticks that were shown as a guess and differed from it: a pad, who is there, an event
    std::uint64_t own{};        // ... in which the own pad differed (the relay filled it or carried a press into it)
    std::uint64_t stood{};      // fields in which the picture was due to move and could not (a hold does not count)
    double cost_median{}, cost_p95{}, cost_max{}; // ms of a pass with a restore: restore, steps, traversals, commit
    std::uint64_t restores{};
    std::uint64_t falls{};      // times the session fell back to the delayed mode
};

inline std::string rollback_line(const RollbackWindow& w) {
    char text[320];
    const auto n = [](std::uint64_t value) { return static_cast<unsigned long long>(value); };
    std::snprintf(text, sizeof text,
                  "rollback: on p %d of %d, depth avg %.1f p95 %d max %d, ticks %llu re-run %llu corrected %llu own %llu, stood %llu, "
                  "cost %.1f / %.1f / %.1f ms, restores %llu, falls %llu",
                  w.p, w.delay, w.depth_avg, w.depth_p95, w.depth_max, n(w.ticks), n(w.rerun), n(w.corrected), n(w.own), n(w.stood), w.cost_median,
                  w.cost_p95, w.cost_max, n(w.restores), n(w.falls));
    return text;
}

} // namespace dw4::game::online
