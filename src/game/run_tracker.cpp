#include "run_tracker.hpp"

#include <algorithm>
#include <cstdio>

namespace dw4::game {

RunBest run_best(const RunResult& result) {
    RunBest best;
    if (result.rows.size() < 2 || !std::all_of(result.rows.begin(), result.rows.end(), [](const RunRow& row) { return row.counted; })) return best;
    const auto column = [&](std::int64_t RunRow::*number) {
        std::int64_t most = 0;
        for (const auto& row : result.rows) most = std::max(most, row.*number);
        std::uint8_t rows = 0;
        for (std::size_t i = 0; most > 0 && i < result.rows.size(); ++i)
            if (result.rows[i].*number == most) rows |= std::uint8_t(1u << i);
        return rows;
    };
    best.damage = column(&RunRow::damage);
    best.defeated = column(&RunRow::defeated);
    best.best_hit = column(&RunRow::best_hit);
    return best;
}

const char* run_start_text(RunStart start) {
    switch (start) {
    case RunStart::from_start: return "";
    case RunStart::since_joined: return "Since you joined";
    case RunStart::not_from_start: return "Not from the start";
    }
    return "";
}

std::string run_time_text(std::int64_t milliseconds) {
    const long long tenths = std::max<std::int64_t>(0, milliseconds) / 100;
    const long long hours = tenths / 36000, minutes = tenths / 600 % 60, seconds = tenths / 10 % 60;
    char text[48];
    if (hours) std::snprintf(text, sizeof text, "%lld:%02lld:%02lld.%lld", hours, minutes, seconds, tenths % 10);
    else std::snprintf(text, sizeof text, "%lld:%02lld.%lld", minutes, seconds, tenths % 10);
    return text;
}

std::string run_number_text(std::int64_t value) {
    std::string text = std::to_string(std::max<std::int64_t>(0, value));
    for (std::size_t at = text.size(); at > 3; at -= 3) text.insert(at - 3, ",");
    return text;
}

// (Lane "count".)
std::optional<RunResult> RunTracker::observe(const RunStep&, std::span<const engine::PortEvent>) { return std::nullopt; }

const RunResult* RunTracker::find(std::uint32_t serial) const {
    const auto found = std::find_if(results_.begin(), results_.end(), [&](const RunResult& result) { return result.serial == serial; });
    return found == results_.end() ? nullptr : &*found;
}

} // namespace dw4::game
