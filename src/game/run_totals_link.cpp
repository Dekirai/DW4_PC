#include "run_totals_link.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace dw4::game {
namespace {

std::uint32_t wire_number(std::int64_t value) {
    return std::uint32_t(std::clamp<std::int64_t>(value, 0, std::numeric_limits<std::uint32_t>::max()));
}

} // namespace

online::wire::RunTotals run_totals_wire(const RunTotals& totals) {
    online::wire::RunTotals row;
    row.dungeon = totals.dungeon;
    row.ticks = wire_number(totals.steps);
    row.flags = totals.from_start ? online::wire::RunTotals::from_start : 0;
    row.players = std::uint8_t(std::clamp(totals.members, 1, 4));
    row.damage = wire_number(totals.damage);
    row.defeated = wire_number(totals.defeated);
    row.best_hit = wire_number(totals.best_hit);
    return row;
}

RunTotals run_totals_of_wire(const online::wire::RunTotalsOf& told) {
    const auto& row = told.row;
    return {told.member, row.dungeon, row.ticks, (row.flags & online::wire::RunTotals::from_start) != 0, row.players, row.damage, row.defeated, row.best_hit};
}

std::optional<RunResult> RunTotalsLink::step(online::Session& session, const RunResult* ended, double now) {
    if (ended)
        if (const auto own = own_totals(*ended)) session.send_run_totals(run_totals_wire(*own));
    std::vector<RunTotals> came;
    for (const auto& told : session.take_run_totals()) came.push_back(run_totals_of_wire(told));
    return take(std::move(came), ended, now);
}

std::optional<RunResult> RunTotalsLink::take(std::vector<RunTotals> came, const RunResult* ended, double now) {
    if (ended) {
        result_ = *ended;
        ended_ = now;
    }
    for (auto& totals : came) held_.push_back({std::move(totals), now});
    if (result_ && now - ended_ > kSeconds) result_.reset();
    std::erase_if(held_, [&](const Held& held) { return now - held.at > kSeconds; });
    if (!result_ || held_.empty()) return std::nullopt;
    const auto taken = std::erase_if(held_, [&](const Held& held) { return take_totals(*result_, held.totals); });
    return taken ? result_ : std::nullopt;
}

} // namespace dw4::game
