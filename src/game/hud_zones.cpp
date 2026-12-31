#include "hud_zones.hpp"

#include "next_level_mode.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <string_view>

namespace dw4::game {

void HudZones::begin() {
    for (auto& zone : zones_) {
        zone.last.swap(zone.now);
        zone.now.clear();
        zone.reported = false;
    }
}

void HudZones::report(HudZone zone, const HudBox& box) {
    if (zone >= HudZone::count) return;
    auto& z = zones_[std::size_t(zone)];
    z.reported = true;
    if (!box.empty()) z.now.push_back(box);
}

std::vector<HudBox> HudZones::boxes() const {
    std::vector<HudBox> out;
    for (const auto& zone : zones_) {
        const auto& boxes = zone.reported ? zone.now : zone.last;
        out.insert(out.end(), boxes.begin(), boxes.end());
    }
    return out;
}

std::optional<HudBox> HudZones::box(HudZone zone) const {
    if (zone >= HudZone::count) return std::nullopt;
    const auto& z = zones_[std::size_t(zone)];
    const auto& boxes = z.reported ? z.now : z.last;
    if (boxes.empty()) return std::nullopt;
    HudBox all = boxes.front();
    for (const auto& b : boxes) {
        all.left = std::min(all.left, b.left);
        all.top = std::min(all.top, b.top);
        all.right = std::max(all.right, b.right);
        all.bottom = std::max(all.bottom, b.bottom);
    }
    return all;
}

HudBox HudFrame::layer_box(float x0, float y0, float x1, float y1) const {
    const float kx = screen.width() / 640.0f, ky = screen.height() / 480.0f;
    return {screen.left + (std::min(x0, x1) + 320.0f) * kx, screen.top + (240.0f - std::max(y0, y1)) * ky,
            screen.left + (std::max(x0, x1) + 320.0f) * kx, screen.top + (240.0f - std::min(y0, y1)) * ky};
}

HudBox viewport_box(int x, int y, int width, int height, int window_height, float dpi_x, float dpi_y) {
    if (!(dpi_x > 0)) dpi_x = 1.0f;
    if (!(dpi_y > 0)) dpi_y = 1.0f;
    const float top = float(window_height - y - height);
    return {float(x) / dpi_x, top / dpi_y, float(x + width) / dpi_x, (top + float(height)) / dpi_y};
}

HudBox boss_bar_box(const HudFrame& frame, float x, float y) { return frame.layer_box(x - 244, y - 14, x + 244, y + 14); }

namespace {
// i_stpnl06 0..3 is the sign box over that slot's panel, 4 a lone player's
// strip. It is there all the time in the lobby: SQ_WAIT before the first
// sign and SQ_END after the last one show nothing, and in SQ_CLOSE its text
// is gone already.
bool sign_box(const engine::ModelCtrlManager::ModelRam& ram) {
    return ram.generated && ram.index >= 0 && ram.index <= 3 && ram.info_name == "i_stpnl06" && (ram.seq_name == "SQ_OPEN" || ram.seq_name == "SQ_WAIT01");
}
} // namespace

bool sign_box_stands(const engine::Engine& engine, int slot) {
    const auto* models = engine.get<engine::ModelCtrlManager>();
    if (!models) return false;
    const auto& rams = models->rams();
    return std::any_of(rams.begin(), rams.end(), [&](const auto& ram) { return ram->index == slot && sign_box(*ram); });
}

void report_game_zones(HudZones& zones, const engine::Engine& engine, const HudFrame& frame, bool weapon_window,
                       std::optional<StatusLayout> layout) {
    const auto* models = engine.get<engine::ModelCtrlManager>();
    bool panel = weapon_window, counters = false, quest = false;
    zones.report(HudZone::boss, {});
    if (models) {
        for (int slot = 0; slot < 4; ++slot)
            if (const auto* player = models->player(slot); player && player->panel_open) panel = true;
        for (const auto& ram : models->rams()) {
            if (!ram->generated) continue;
            if (sign_box(*ram)) panel = true;
            const std::string_view name = ram->info_name;
            if (name.starts_with("i_bosshp"))
                zones.report(HudZone::boss, ram->node ? boss_bar_box(frame, ram->node->matrix(3, 0), ram->node->matrix(3, 1)) : boss_bar_box(frame));
            else if (name == "i_questnm0") counters = true;
            else if (name == "i_questnm1" || (name == "i_timenm0" && !engine.timed_run().active())) quest = true;
        }
    }
    const float reach = panel ? kOpenPanelZone : counters ? kCounterPanelZone : kPanelZone;
    if (layout) {
        const auto& p = *layout;
        const float x = p.left - 320, y = 240 - p.top;
        zones.report(HudZone::status, frame.layer_box(x, y, x + p.width, y - p.height));
    } else zones.report(HudZone::status, {frame.wide.left, frame.wide.bottom - frame.wide.height() * reach, frame.wide.right, frame.wide.bottom});
    // (The timer's and the name's plates run from their left end to about the
    // picture's middle.)
    if (quest)
        zones.report(HudZone::quest, {frame.screen.left + frame.screen.width() * kQuestPlatesLeft, frame.screen.top,
                                      frame.screen.left + frame.screen.width() * 0.5f, frame.screen.top + frame.screen.height() * kQuestPlatesBottom});
    else zones.report(HudZone::quest, {});
}

} // namespace dw4::game
