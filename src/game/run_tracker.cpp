#include "run_tracker.hpp"
#include "dw4/engine/difficulty.hpp"

#include "presence_data.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace dw4::game {
namespace {

// Steps from the first side quest's boss_defeated until its clock stands (ded_e_mammos.lua: SQ_STOP 60 later).
constexpr int kClockStops = 90;

std::int64_t milliseconds_of(std::int64_t steps) { return steps * 1001 / 60; } // (59.94 a second)

// The dungeon's first floor (dngq4b1e, h and v are one: the difficulty's).
bool first_floor(const AreaInfo& area) {
    const auto floor = [](const AreaInfo& stage) {
        std::string_view folder = stage.folder;
        if (folder.starts_with("dngq")) folder = folder.substr(0, 7); // "dngq4b1"
        return folder;
    };
    for (const auto& row : area_table())
        if (row.dungeon && std::string_view(row.dungeon) == area.dungeon) return floor(row) == floor(area);
    return false;
}

} // namespace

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

bool joined_later(const RunResult& result, const RunRow& row) { return row.late && result.start != RunStart::since_joined; }

std::string run_number_text(std::int64_t value) {
    std::string text = std::to_string(std::max<std::int64_t>(0, value));
    for (std::size_t at = text.size(); at > 3; at -= 3) text.insert(at - 3, ",");
    return text;
}

std::optional<RunTotals> own_totals(const RunResult& result) {
    const auto own = [](const RunRow& row) { return row.own; };
    if (std::count_if(result.rows.begin(), result.rows.end(), own) != 1) return std::nullopt;
    const auto& row = *std::find_if(result.rows.begin(), result.rows.end(), own);
    // (Rounded up: the number of steps the milliseconds came from.)
    return RunTotals{row.id, result.dungeon, (result.milliseconds * 60 + 1000) / 1001, result.start == RunStart::from_start, result.members,
                     row.damage, row.defeated, row.best_hit};
}

bool take_totals(RunResult& result, const RunTotals& totals) {
    const auto row = std::find_if(result.rows.begin(), result.rows.end(), [&](const RunRow& r) { return !r.own && r.id != 0 && r.id == totals.member; });
    if (row == result.rows.end() || totals.dungeon != result.dungeon) return false;
    const auto show = [](RunRow& r) {
        r.counted = r.told;
        r.damage = r.held[0], r.defeated = r.held[1], r.best_hit = r.held[2];
    };
    // (In an old visit nobody was there from the start: later than this machine is who was missing here and has the shorter time.)
    if (result.start != RunStart::not_from_start) row->late = !totals.from_start;
    else if (!row->told) row->late = !totals.from_start && !row->counted && milliseconds_of(totals.steps) < result.milliseconds;
    row->told = true;
    row->held = {std::max<std::int64_t>(0, totals.damage), std::max<std::int64_t>(0, totals.defeated), std::max<std::int64_t>(0, totals.best_hit)};
    if (result.start == RunStart::since_joined) {
        if (!totals.from_start) return true;
        result.start = RunStart::from_start;
        for (auto& other : result.rows)
            if (!other.own) show(other);
    }
    show(*row);
    result.milliseconds = std::max(result.milliseconds, milliseconds_of(totals.steps));
    return true;
}

void RunTracker::begin(const RunStep& step, std::string_view dungeon, bool fresh) {
    run_.emplace();
    run_->dungeon = dungeon;
    run_->start = step.late ? RunStart::since_joined : fresh ? RunStart::from_start : RunStart::not_from_start;
    run_->first_visit = step.visit;
    run_->rules = step.rules;
    run_->staff_ops = step.staff_ops;
}

// How it is played counts for the whole run, however short it lasted.
void RunTracker::conditions(const RunStep& step) {
    run_->assisted |= step.assisted;
    run_->changed_rules |= step.rules != run_->rules;
    run_->randomizer |= step.randomizer;
    for (const auto id : step.staff_ops) {
        if (std::find(run_->staff_ops.begin(), run_->staff_ops.end(), id) != run_->staff_ops.end()) continue;
        run_->staff_ops.push_back(id);
        run_->assisted = true;
    }
}

void RunTracker::roster(const RunStep& step, bool first, bool missed) {
    auto& totals = run_->totals;
    // Who comes back is known by the id, who has none yet by the slot, and
    // the own player also under a new id (the server started again). The own
    // player is never somebody else: a guest's slot from before the join is
    // the host's now, and ids given anew are others' old ones.
    const auto held = [&](const Total& total) {
        return total.id != 0 && std::any_of(step.members.begin(), step.members.end(), [&](const RunMember& other) {
                   return other.present && other.own == total.own && other.id == total.id;
               });
    };
    const auto known = [&](const RunMember& member, int slot) -> Total* {
        for (auto& total : totals)
            if (total.own == member.own && (member.id != 0 ? total.id == member.id : total.there && total.slot == slot && !held(total)))
                return &total;
        if (member.id == 0) return nullptr;
        for (auto& total : totals)
            if (total.own == member.own && total.id == 0 && total.there && total.slot == slot) return &total;
        if (!member.own || std::count_if(totals.begin(), totals.end(), [](const Total& total) { return total.own; }) != 1) return nullptr;
        for (auto& total : totals)
            if (total.own && !held(total)) return &total;
        return nullptr;
    };
    std::array<std::size_t, 4> now{};
    std::size_t count = 0;
    for (int slot = 0; slot < 4; ++slot) {
        const auto& member = step.members[std::size_t(slot)];
        if (!member.present) continue;
        Total* total = known(member, slot);
        if (!total) {
            totals.push_back({.whole = member.own || first});
            total = &totals.back();
        }
        if (member.id != 0) total->id = member.id;
        if (!member.name.empty()) total->name = member.name;
        total->slot = slot;
        total->own = member.own;
        // (Late on a later floor: the others were there without this machine.)
        if (!member.own && (!member.here || missed || (step.late && step.visit != run_->first_visit))) total->whole = false;
        now[count++] = std::size_t(total - totals.data());
    }
    for (std::size_t i = 0; i < totals.size(); ++i) {
        totals[i].there = std::find(now.begin(), now.begin() + std::ptrdiff_t(count), i) != now.begin() + std::ptrdiff_t(count);
        if (!totals[i].there && !totals[i].own) totals[i].whole = false;
    }
    run_->members = std::max(run_->members, int(count));
}

void RunTracker::hit(const RunStep& step, const engine::PortEvent& event) {
    if (event.slot < 0 || event.slot >= 4 || !step.members[std::size_t(event.slot)].here) return;
    const auto total = std::find_if(run_->totals.begin(), run_->totals.end(),
                                    [&](const Total& t) { return t.there && t.slot == event.slot; });
    if (total == run_->totals.end() || event.value <= 0) return; // (one that fell already takes no more)
    total->damage += event.value;
    total->best_hit = std::max<std::int64_t>(total->best_hit, event.extra);
    if (!event.last) return;
    ++total->defeated;
    // (Any enemy's: which of them was the boss, boss_defeated tells.)
    if (event.text.size() > 2) blows_.insert_or_assign(event.text.substr(2), *run_);
}

void RunTracker::finish(const RunStep& step, const Run& run, RunMoment moment) {
    const auto* area = find_area(step.stage);
    RunResult result;
    result.dungeon = run.dungeon;
    result.title = area ? area->place : "";
    result.difficulty = std::clamp(step.difficulty, 0, engine::kMaxDifficulty);
    result.members = std::max(1, run.members);
    result.start = run.start;
    result.moment = moment;
    result.milliseconds = milliseconds_of(run.steps);
    result.ranked = run.start == RunStart::from_start && !run.left && !run.assisted && !run.changed_rules;
    result.rules = run.rules;
    result.randomizer = run.randomizer;
    for (const auto& total : run.totals) {
        if (!total.there) continue;
        RunRow row;
        row.name = total.name;
        row.slot = total.slot;
        row.own = total.own;
        row.id = total.id;
        row.counted = total.whole;
        row.late = total.own && run.start == RunStart::since_joined;
        if (total.whole) row.damage = total.damage, row.defeated = total.defeated, row.best_hit = total.best_hit;
        result.rows.push_back(std::move(row));
    }
    std::sort(result.rows.begin(), result.rows.end(), [](const RunRow& a, const RunRow& b) { return a.slot < b.slot; });
    over_ = true;
    if (!result.rows.empty()) waiting_ = std::move(result);
    waited_ = 0;
}

RunResult RunTracker::keep(RunResult result) {
    result.serial = ++serial_;
    static const bool trace = std::getenv("DW4_TRACE_EVENTS") != nullptr;
    if (trace) {
        std::printf("result %u: %s, %s, difficulty %d, %d players, %s%s%s\n", result.serial, result.dungeon.c_str(), result.title.c_str(), result.difficulty,
                    result.members, run_time_text(result.milliseconds).c_str(),
                    result.start != RunStart::from_start ? ", " : result.ranked ? "" : ", no best time", run_start_text(result.start));
        for (const auto& row : result.rows)
            std::printf("  %s%s: damage %lld, defeated %lld, best hit %lld%s\n", row.name.c_str(), row.own ? " (own)" : "", (long long)row.damage,
                        (long long)row.defeated, (long long)row.best_hit, row.counted ? "" : ", not counted");
    }
    results_.push_front(result);
    if (results_.size() > kKept) results_.pop_back();
    return result;
}

std::optional<RunResult> RunTracker::observe(const RunStep& step, std::span<const engine::PortEvent> events) {
    using Kind = engine::PortEvent::Kind;
    active_rules_ = step.rules;
    std::optional<RunResult> out;
    const auto release = [&] {
        if (waiting_) out = keep(std::move(*waiting_));
        waiting_.reset();
    };
    if (step.visit != visit_) {
        release();
        visit_ = step.visit;
        counted_ = over_ = false;
        blows_.clear();
        if (step.state_loaded) run_.reset();
    }
    if (step.silent || is_menu_stage(step.stage)) {
        run_.reset();
        blows_.clear();
        inside_.clear();
        return out;
    }
    if (!step.live) return out;
    const auto* area = find_area(step.stage);
    const std::string_view dungeon = area && area->dungeon ? area->dungeon : "";
    const bool arrived = !std::exchange(counted_, true);
    const std::uint64_t before = std::exchange(tick_, step.tick);
    const double away = step.now - std::exchange(live_at_, step.now);
    const bool outside = std::exchange(inside_, std::string(dungeon)) != dungeon;
    if (dungeon.empty()) {
        if (run_) run_->left = true;
        return out;
    }

    const bool fresh = arrived && outside && step.clean && !step.state_loaded && first_floor(*area);
    // (Along into somebody else's dungeon that runs already is a new run too, also from an earlier floor of the own one.)
    if (run_ && (run_->dungeon != dungeon || (arrived && outside && (fresh || step.late || run_->story != step.story)) ||
                 (arrived && step.late && run_->story != step.story)))
        run_.reset();
    if (!run_ && !over_) {
        begin(step, dungeon, fresh);
        roster(step, true, false);
    } else if (run_) {
        // The group fought on while this machine was on its way (its load, the wait for the JOIN), at most since the floor began.
        if (arrived && step.late) run_->steps += std::clamp<std::int64_t>(std::llround(away * 60000.0 / 1001.0) - 1, 0, std::max<std::int64_t>(0, step.late_tick));
        roster(step, false, !arrived && step.tick != before + 1);
    }
    if (run_) {
        if (step.story) run_->story = step.story;
        conditions(step);
        run_->steps += !arrived && step.tick > before ? std::int64_t(step.tick - before) : 1;
        for (const auto& event : events) {
            if (event.kind == Kind::damage_dealt) {
                hit(step, event);
            } else if (event.kind == Kind::boss_defeated && !over_) {
                // (Poison and scripts deal no blow: then the run ends now.)
                const auto blow = blows_.find(event.text);
                finish(step, blow != blows_.end() ? blow->second : *run_, dungeon.starts_with("dngq") ? RunMoment::after_message : RunMoment::cheer);
            } else if (event.kind == Kind::quest_done && !over_ &&
                       ((event.value == 3 && dungeon == "dngq3") || (event.value == 6 && dungeon == "dngq6"))) {
                finish(step, *run_, RunMoment::lobby);
            }
        }
        if (over_) {
            run_.reset();
            blows_.clear();
        }
    }
    if (waiting_) {
        const bool own_clock = waiting_->dungeon == "dngq1" && step.quest_seconds >= 0;
        if (own_clock) waiting_->milliseconds = step.quest_seconds * 1000;
        if (!own_clock || ++waited_ > kClockStops) release();
    }
    return out;
}

const RunResult* RunTracker::find(std::uint32_t serial) const {
    const auto found = std::find_if(results_.begin(), results_.end(), [&](const RunResult& result) { return result.serial == serial; });
    return found == results_.end() ? nullptr : &*found;
}

bool RunTracker::update(const RunResult& result) {
    const auto found = std::find_if(results_.begin(), results_.end(), [&](const RunResult& kept) { return kept.serial == result.serial; });
    if (found == results_.end()) return false;
    *found = result;
    return true;
}

} // namespace dw4::game
