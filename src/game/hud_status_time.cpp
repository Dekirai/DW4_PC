#include "hud_status_time.hpp"

#include "hud_panel_items.hpp"

#include "dw4/engine/engine.hpp"

#include <algorithm>
#include <string>

namespace dw4::game {

std::int64_t status_seconds(const engine::NodeTimer& timer, std::int64_t now, int ticks) {
    if (ticks <= 0 || timer.end <= 0) return 0;
    constexpr std::int64_t second = 1'000'000'000;
    const auto elapsed = std::clamp<std::int64_t>(engine::timer_time(timer, now), 0, timer.end);
    const auto left = timer.end - elapsed;
    return left / second + (left % second != 0 ? 1 : 0) + 2LL * (ticks - 1);
}

namespace {
// status.cpp, slots 0..9. METAL (7) only has a timer to the next increase
// of attack delay, not to an end. The rare icon and the frame have none.
constexpr const char* timers[] = {"POISON", "ATKDOWN", "POWDOWN", "BIND", "REFRACT", "SPEEDUP", "POWERUP", "", "SLEEP", "STUN"};
constexpr const char* icons[] = {"i_stdownic01", "i_stdownic02", "i_stdownic03", "i_stdownic04", "i_stdownic05",
                                 "i_stdownic09", "i_stdownic10", "", "i_stdownic07", "i_stdownic08"};

const engine::DrawItem* icon_item(const HudContext& hud, const engine::ModelCtrlManager& models, std::size_t kind, int index) {
    for (const auto& effect : models.rams()) {
        if (!effect || !effect->generated || !effect->node || effect->index != index || effect->info_name != icons[kind]) continue;
        for (const auto& item : hud.items)
            if ((item.owner == effect->node || item.node == effect->node) && item.node && item.geometry && !item.geometry->positions.empty())
                return &item;
    }
    return nullptr;
}

void countdown(const engine::DrawItem& icon, const engine::FontImage& font, const engine::GeometryData& digits,
               std::uint64_t id, std::vector<HudInsert>& inserts) {
    const auto& points = icon.geometry->positions;
    float left = points.front().x, right = left, foot = points.front().y, top = foot;
    for (const auto& p : points) {
        left = std::min(left, p.x);
        right = std::max(right, p.x);
        foot = std::min(foot, p.y);
        top = std::max(top, p.y);
    }
    float width = 0;
    for (const auto& p : digits.positions) width = std::max(width, p.x);
    if (right <= left || top <= foot || width <= 0 || font.line_height <= 0) return;
    const float scale = std::min((right - left) / width, 0.65f * (top - foot) / font.line_height);
    const float x = (left + right - width * scale) * 0.5f;
    const float y = foot - font.line_height * scale * 0.8f;
    const float shift = (top - foot) * 0.045f;
    inserts.push_back({icon.node, panel_text(icon, digits, font, x + shift, y - shift, scale, {0, 0, 0, 1}, id)});
    inserts.push_back({icon.node, panel_text(icon, digits, font, x, y, scale, {1, 1, 1, 1}, id + 1)});
}
} // namespace

void StatusTimeHud::collect(const HudContext& hud, bool others, std::vector<HudInsert>& inserts) {
    const auto* font = game_font(hud.engine);
    const auto* models = hud.engine.get<engine::ModelCtrlManager>();
    if (!font || !models) return;
    std::size_t used = 0;
    for (const auto& ram : models->rams()) {
        if (!ram || !ram->generated || !ram->is_player || !ram->status || ram->index < 0 || ram->index > 3) continue;
        if (!others && !hud.slots(ram->index)) continue;
        const auto& st = *ram->status;
        for (std::size_t k = 0; k < std::size(timers); ++k) {
            if (!*timers[k] || st.icon[k] < 0 || st.timer[k] <= 0 || st.start[k]) continue;
            const auto timer = ram->named_timers.find(timers[k]);
            if (timer == ram->named_timers.end()) continue;
            const auto seconds = status_seconds(timer->second, hud.engine.time(), k == 0 ? st.timer[0] : 1);
            if (seconds <= 0 || used == lines_.size()) continue;
            const auto* icon = icon_item(hud, *models, k, st.icon[k]);
            if (!icon) continue;
            const auto number = std::to_string(seconds);
            const std::u16string digits(number.begin(), number.end());
            if (missing_glyph(*font, digits)) continue;
            countdown(*icon, *font, lines_[used].get(*font, digits), 0x54494D4500ULL + used * 2, inserts);
            ++used;
        }
    }
}

} // namespace dw4::game
