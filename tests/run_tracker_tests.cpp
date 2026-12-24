// The results after a boss without an engine (src/game/run_tracker.hpp):
// the marks of the best numbers, the panel's texts, and the counting of a
// run from steps and events.
#include "run_tracker.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using namespace dw4::game;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

RunRow row(std::int64_t damage, std::int64_t defeated, std::int64_t best_hit, bool counted = true) {
    RunRow r;
    r.counted = counted;
    r.damage = damage;
    r.defeated = defeated;
    r.best_hit = best_hit;
    return r;
}

void marks() {
    RunResult result;
    result.rows = {row(4812, 31, 204), row(3697, 38, 180), row(3940, 22, 265), row(1702, 9, 112)};
    auto best = run_best(result);
    check(best.damage == 1 && best.defeated == 2 && best.best_hit == 4, "one mark in each column");
    result.rows[3].damage = 4812;
    best = run_best(result);
    check(best.damage == 9 && best.defeated == 2, "the same number twice: both");
    result.rows[1].counted = false;
    best = run_best(result);
    check(!best.damage && !best.defeated && !best.best_hit, "no comparison while a row has no numbers");
    result.rows = {row(4812, 31, 204)};
    check(!run_best(result).damage, "nothing to compare alone");
    result.rows = {row(0, 0, 0), row(0, 2, 0)};
    best = run_best(result);
    check(!best.damage && best.defeated == 2 && !best.best_hit, "nobody's nothing is the best");
}

void texts() {
    check(run_time_text(292'349) == "4:52.3" && run_time_text(0) == "0:00.0" && run_time_text(59'999) == "0:59.9" &&
              run_time_text(3'892'300) == "1:04:52.3" && run_time_text(-5) == "0:00.0",
          "a time");
    check(run_number_text(0) == "0" && run_number_text(999) == "999" && run_number_text(1000) == "1,000" && run_number_text(12'345'678) == "12,345,678" &&
              run_number_text(5'000'000'000) == "5,000,000,000",
          "a number");
    check(std::string(run_start_text(RunStart::from_start)).empty() && std::string(run_start_text(RunStart::since_joined)) == "Since you joined" &&
              std::string(run_start_text(RunStart::not_from_start)) == "Not from the start",
          "the head of a run that is not whole");
}

void counting() {
    RunTracker tracker;
    RunStep step;
    check(!tracker.observe(step, {}) && tracker.results().empty() && !tracker.find(1), "nothing happened yet");
}

} // namespace

int main() {
    try {
        marks();
        texts();
        counting();
        std::cout << "run_tracker: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "run_tracker: " << error.what() << '\n';
        return 1;
    }
}
