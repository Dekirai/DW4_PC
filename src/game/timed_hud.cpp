#include "timed_hud.hpp"

#include "achievements.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/i18n/game_text.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>

namespace dw4::game {
namespace {
namespace t = dw4::engine::timed;

std::string prefix(const t::State& r) {
    return "rush." + std::to_string(r.rules.kind == t::Kind::weekly ? r.rules.week : r.rules.course) + "." +
           std::to_string(r.rules.difficulty) + "." + std::to_string(r.rules.players);
}

std::string time_string(std::uint64_t ms) {
    char text[32]{};
    std::snprintf(text, sizeof text, "%u:%02u.%02u", unsigned(ms / 60000),
                  unsigned(ms / 1000 % 60), unsigned(ms / 10 % 100));
    return text;
}

std::uint64_t split(const t::State& r, int boss) {
    return t::milliseconds(r.ticks[boss] + (boss == r.rules.bosses() - 1 ? r.ticks[boss + 1] + r.ticks[boss + 2] : 0));
}
} // namespace

bool record_timed_result(const engine::Engine& game, AchievementProfile& profile, bool assisted) {
    const auto& r = game.timed_run();
    if (!r.summary() || !r.cleared || r.invalid || assisted || r.wait != 599) return false;
    const auto key = prefix(r);
    bool changed = profile.record(key, std::int64_t(t::milliseconds(r.total())));
    if (r.rules.kind == t::Kind::finals)
        for (int i = 0; i < r.rules.bosses(); ++i) changed |= profile.record(key + "." + std::to_string(i + 1), std::int64_t(split(r, i)));
    return changed;
}

void draw_timed_hud(const engine::Engine& game, int slot, const AchievementProfile& profile) {
    const auto& r = game.timed_run();
    if ((!r.active() && !r.summary()) || !game.presenting() || (r.summary() && r.wait >= 600)) return;
    const bool finals = r.rules.kind == t::Kind::finals;
    const auto phase = r.phase;
    const auto hold = r.leave[std::clamp(slot, 0, 3)];
    const auto own = profile.stat(prefix(r));
    const auto elapsed = time_string(t::milliseconds(r.total()));
    const auto screen = ImGui::GetIO().DisplaySize;
    if (screen.x < 1 || screen.y < 1) return;
    const float scale = std::min(screen.x / 900.0f, screen.y / 620.0f);
    const float font = 16.0f * scale;
    const float line = 23.0f * scale;
    const float width = (r.summary() ? 292.0f : 252.0f) * scale;
    const int bosses = r.rules.bosses();
    const int done = finals ? std::min(bosses - 1, int(r.won)) + int(r.cleared) : 0;
    const int count = r.summary() ? 3 + done : 2;
    const float height = count * line + 16 * scale;
    const ImVec2 top{(screen.x - width) * 0.5f, (r.summary() ? 54 : 12) * scale};
    auto* list = ImGui::GetBackgroundDrawList();
    const auto aqua = IM_COL32(139, 229, 255, 255), white = IM_COL32(248, 249, 255, 255);
    const auto gold = IM_COL32(255, 222, 125, 255);
    list->AddRectFilled(top, {top.x + width, top.y + height}, IM_COL32(10, 14, 43, 220), 7 * scale);
    list->AddRect(top, {top.x + width, top.y + height}, IM_COL32(114, 152, 248, 225), 7 * scale);
    const auto text = [&](int row, const std::string& english, ImU32 color, bool right = false) {
        // All keys are ASCII. Resolve the labels and numeric patterns only
        // at presentation time, just like the native Challenges window.
        std::string translated;
        if (const auto* catalog = game.display_text(); catalog && english.find_first_not_of("0123456789:.-") != std::string::npos) {
            if (const auto shown = catalog->resolve(std::u16string(english.begin(), english.end())))
                translated = i18n::utf16_to_utf8(shown->text);
        }
        const auto& value = translated.empty() ? english : translated;
        const auto size = ImGui::GetFont()->CalcTextSizeA(font, width, 0, value.c_str());
        const float x = top.x + (right ? width - 12 * scale - size.x : 12 * scale);
        list->AddText(ImGui::GetFont(), font, {x, top.y + (row * line + 10 * scale)}, color, value.c_str());
    };
    if (r.summary()) {
        text(0, r.cleared ? t::title(r.rules.kind, r.rules.course) : "Not finished", aqua);
        text(0, elapsed, gold, true);
        int row = 1;
        if (finals) {
            for (int i = 0; i < done; ++i) {
                text(row, std::string(r.rules.arena(i).name), white);
                text(row++, time_string(split(r, i)), white, true);
            }
        }
        text(row, std::to_string(r.rules.players) + (r.rules.players == 1 ? " player" : " players"), aqua);
        text(row++, "Falls  " + std::to_string(r.falls), aqua, true);
        text(row, "Device best", white);
        text(row, own ? time_string(own) : "--", gold, true);
        return;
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
    else if (r.rules.one_life()) text(1, "One life. No loot.", white);
    else if (own) {
        text(1, "Device best", white);
        text(1, time_string(own), white, true);
    } else text(1, "Hold Down 2 s to leave", white);
}
} // namespace dw4::game
