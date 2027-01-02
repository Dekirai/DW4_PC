#include "timed_hud.hpp"

#include "achievements.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/weekly_rules.hpp"
#include "dw4/i18n/game_text.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <string>

namespace dw4::game {
namespace {
namespace t = dw4::engine::timed;

std::string prefix(const t::State& r) {
    return "rush." + std::to_string(r.rules.kind == t::Kind::weekly ? r.rules.week : r.rules.course) + "." +
           std::to_string(r.rules.difficulty) + "." + std::to_string(r.rules.players);
}

TimedBest personal_times(const t::State& r, const AchievementProfile& profile) {
    TimedBest out;
    out.key = prefix(r);
    out.total = profile.stat(out.key);
    for (int i = 0; i < r.rules.bosses(); ++i)
        out.bosses[i] = profile.stat(out.key + "." + std::to_string(i + 1));
    return out;
}

// A short hint on entering the ride. Bring it back when a rider votes.
// The engine owns both eligibility and the hold, even during rollback.
void ride_hint(const engine::Engine& game) {
    const auto vote = game.ride_vote();
    if (!vote.riders || (!vote.holding && game.frame() > game.load_end_frame() + 1200)) return;
    const auto screen = ImGui::GetIO().DisplaySize;
    const float s = std::min(screen.x / 900.0f, screen.y / 620.0f);
    if (s <= 0.0f) return;
    const auto tr = [&](const char* key) {
        std::string text(key);
        if (const auto* catalog = game.display_text())
            if (const auto result = catalog->resolve(std::u16string(text.begin(), text.end())))
                return i18n::utf16_to_utf8(result->text);
        return text;
    };
    const bool river = game.stage_name() == "stag0103";
    const auto title = tr(river ? "Skip boat and rescue all Digi-Elves" : "Skip train to Power Plant");
    auto action = tr(vote.riders == 1 ? "Hold D-pad Down to skip" : "Everyone hold D-pad Down");
    if (vote.riders > 1) action += "  " + std::to_string(vote.holding) + "/" + std::to_string(vote.riders);
    const float size = 16.0f * s;
    auto* font = ImGui::GetFont();
    const auto width = [&](const std::string& line) { return font->CalcTextSizeA(size, screen.x, 0, line.c_str()).x; };
    const float first = width(title), second = width(action);
    const float half = std::max(first, second) * 0.5f + 15 * s;
    const float x = screen.x * 0.5f;
    auto* list = ImGui::GetBackgroundDrawList();
    // The full-width boat meter occupies the first row of the game HUD.
    const float y = (river ? 79.0f : 12.0f) * s;
    const ImVec2 a{x - half, y}, b{x + half, y + 64 * s};
    list->AddRectFilled(a, b, IM_COL32(10, 14, 43, 220), 7 * s);
    list->AddRect(a, b, IM_COL32(114, 152, 248, 225), 7 * s);
    list->AddText(font, size, {x - first / 2, y + 9 * s}, IM_COL32(139, 229, 255, 255), title.c_str());
    list->AddText(font, size, {x - second / 2, y + 32 * s}, IM_COL32(248, 249, 255, 255), action.c_str());
    list->AddRectFilled({a.x + 12 * s, b.y - 10 * s}, {b.x - 12 * s, b.y - 7 * s}, IM_COL32(63, 81, 132, 255));
    if (vote.progress) {
        const float bar = (2 * half - 24 * s) * vote.progress / engine::Engine::kRideHold;
        list->AddRectFilled({a.x + 12 * s, b.y - 10 * s}, {a.x + 12 * s + bar, b.y - 7 * s}, IM_COL32(255, 222, 125, 255));
    }
}
} // namespace

bool record_timed_result(const engine::Engine& game, AchievementProfile& profile, bool assisted, TimedBest& previous) {
    const auto& r = game.timed_run();
    if (!r.summary() && !previous.key.empty()) previous = {};
    if (!r.summary() || r.rules.practice() || !r.cleared || r.invalid || assisted || r.wait != 599) return false;
    if (previous.key.empty()) previous = personal_times(r, profile);
    const auto times = timed_display(r, previous);
    bool changed = profile.record(previous.key, times.elapsed);
    for (int i = 0; i < times.done; ++i)
        changed |= profile.record(previous.key + "." + std::to_string(i + 1), times.splits[i].elapsed);
    return changed;
}

TimedDisplay draw_timed_hud(const engine::Engine& game, int slot, const AchievementProfile& profile, const TimedBest& previous,
                            bool travel_enabled, std::uint32_t weekly_target) {
    if (game.stage_name() == "stag0103" || game.stage_name() == "stag0203") ride_hint(game);
    const auto& r = game.timed_run();
    if (r.rules.practice() || (!r.active() && !r.summary()) || !game.presenting() || (r.summary() && r.wait >= 600)) return {};
    auto times = timed_display(r, r.summary() && previous.key == prefix(r) ? previous : personal_times(r, profile));
    times.retry = r.summary() && travel_enabled && t::solo_retry(game) >= 0;
    if (const auto* windows = game.get<engine::SubWindowManager>(); r.summary() && windows && windows->window_open()) return times;
    const bool finals = r.rules.kind == t::Kind::finals;
    const auto phase = r.phase;
    const auto hold = r.leave[std::clamp(slot, 0, 3)];
    const auto own = profile.stat(prefix(r));
    const auto elapsed = timed_text(times.elapsed);
    const auto screen = ImGui::GetIO().DisplaySize;
    if (screen.x < 1 || screen.y < 1) return times;
    const float scale = std::min(screen.x / 900.0f, screen.y / 620.0f);
    const float font = 16.0f * scale;
    const float line = 23.0f * scale;
    const int bosses = r.rules.bosses();
    const bool split = times.done && (phase == t::Phase::won || phase == t::Phase::rest) && r.won == times.done + (r.cleared ? 2 : 0);
    const bool target = !finals && weekly_target && (!r.summary() || r.cleared);
    const float width = (r.summary() || split || target ? 422.0f : 290.0f) * scale;
    const int count = (r.summary() ? 3 + times.done + int(times.retry) : 2 + int(split)) + int(target);
    const float height = count * line + 16 * scale;
    const ImVec2 top{(screen.x - width) * 0.5f, (r.summary() ? 54 : 12) * scale};
    auto* list = ImGui::GetBackgroundDrawList();
    const auto aqua = IM_COL32(139, 229, 255, 255), white = IM_COL32(248, 249, 255, 255);
    const auto gold = IM_COL32(255, 222, 125, 255);
    list->AddRectFilled(top, {top.x + width, top.y + height}, IM_COL32(10, 14, 43, 220), 7 * scale);
    list->AddRect(top, {top.x + width, top.y + height}, IM_COL32(114, 152, 248, 225), 7 * scale);
    const auto text = [&](int row, const std::string& english, ImU32 color, bool right = false, float inset = 0.0f) {
        // All keys are ASCII. Resolve the labels and numeric patterns only
        // at presentation time, just like the native Challenges window.
        std::string translated;
        if (const auto* catalog = game.display_text(); catalog && english.find_first_not_of("0123456789:.+-") != std::string::npos) {
            if (const auto shown = catalog->resolve(std::u16string(english.begin(), english.end())))
                translated = i18n::utf16_to_utf8(shown->text);
        }
        const auto& value = translated.empty() ? english : translated;
        const auto size = ImGui::GetFont()->CalcTextSizeA(font, width, 0, value.c_str());
        const float x = top.x + (right ? width - (12 + inset) * scale - size.x : 12 * scale);
        list->AddText(ImGui::GetFont(), font, {x, top.y + (row * line + 10 * scale)}, color, value.c_str());
    };
    const auto measured = [&](int row, std::int64_t value, std::int64_t baseline) {
        text(row, timed_text(value), white, true, 127.0f);
        const auto color = !baseline || value / 10 == baseline / 10 ? aqua :
            value < baseline ? IM_COL32(136, 242, 170, 255) : IM_COL32(255, 175, 152, 255);
        text(row, timed_delta(value, baseline), color, true);
    };
    const auto boss_row = [&](int row, int i) {
        const auto& b = times.splits[i];
        text(row, std::string(b.name), white);
        measured(row, b.elapsed, b.best);
    };
    if (target) {
        const auto row = count - 1;
        const auto label = r.rules.players == 1 ? "Weekly solo best" : "Weekly party best";
        text(row, label, white);
        text(row, timed_text(weekly_target), white, true, 127.0f);
        const auto color = times.elapsed <= weekly_target ? aqua : IM_COL32(255, 175, 152, 255);
        text(row, timed_delta(times.elapsed, weekly_target), color, true);
    }
    if (r.summary()) {
        text(0, r.cleared ? t::title(r.rules.kind, r.rules.course) : "Not finished", aqua);
        measured(0, times.elapsed, r.cleared ? times.best : 0);
        int row = 1;
        for (int i = 0; i < times.done; ++i) boss_row(row++, i);
        text(row, std::to_string(r.rules.players) + (r.rules.players == 1 ? " player" : " players"), aqua);
        text(row++, "Falls  " + std::to_string(r.falls), aqua, true);
        text(row, "Device best", white);
        text(row, own ? timed_text(own) : "--", gold, true);
        if (times.retry) text(row + 1, "D-pad Down to retry solo", aqua);
        return times;
    }
    const auto name = finals ? "Boss " + std::to_string(std::min(bosses, int(r.index) + 1)) + " / " + std::to_string(bosses)
                             : std::string(t::title(r.rules.kind, r.rules.course));
    text(0, name, aqua);
    text(0, elapsed, gold, true);
    if (hold) text(1, "Leave  " + std::to_string(std::min(100, 100 * hold / t::kLeave)) + "%", gold);
    else if (phase == t::Phase::rest) {
        text(1, std::string(r.rules.arena(r.won).name), white);
        text(1, std::to_string((r.wait + 59) / 60) + " s", gold, true);
    } else if (phase == t::Phase::won) text(1, r.cleared ? "Finished" : "Battle won", white);
    else if (phase == t::Phase::returning) text(1, "Returning home", white);
    else if (const auto m = t::weekly_rules(r.rules); m.one_life || m.no_healing) text(1, m.label(), white);
    else if (own) {
        text(1, "Device best", white);
        text(1, timed_text(own), white, true);
    } else text(1, "Hold Down 2 s to leave", white);
    if (split) boss_row(2, times.done - 1);
    return times;
}
} // namespace dw4::game
