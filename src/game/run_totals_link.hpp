#pragma once

// The rows of a dungeon's result between this machine and the other members'
// (RUN_TOTALS and RUN_TOTALS_OF, docs/SEAMLESS.md 6.3 "Round 040"). A machine
// counts its own player right and the others only as far as it saw them
// (run_tracker.hpp), so everybody tells the own row once, and each table takes
// the others' own counts. A member whose game tells none (release 0.3.2) keeps
// the row this machine has: its numbers, or "-". Only the picture: nothing of
// it reaches the engine, the best times or the server's counters.
#include "online/session.hpp"
#include "run_tracker.hpp"

#include <optional>
#include <vector>

namespace dw4::game {

online::wire::RunTotals run_totals_wire(const RunTotals& totals); // (the session adds the visit)
RunTotals run_totals_of_wire(const online::wire::RunTotalsOf& told);

class RunTotalsLink {
public:
    // The others' games may be a little ahead of this one or behind it: a row
    // waits this long for the own result, and the result for a row.
    static constexpr double kSeconds = 30;
    // After every own step. `ended`: the run ended in it (RunTracker::observe),
    // its row goes out. The result with the others' rows in it when one came;
    // RunTracker::update and HudResults::refresh then show it.
    std::optional<RunResult> step(online::Session& session, const RunResult* ended, double now);
    // The same without a session: rows that came.
    std::optional<RunResult> take(std::vector<RunTotals> came, const RunResult* ended, double now);

private:
    struct Held {
        RunTotals totals;
        double at = 0;
    };
    std::vector<Held> held_;
    std::optional<RunResult> result_; // the last one
    double ended_ = 0;
};

} // namespace dw4::game
