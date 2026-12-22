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

void report_game_zones(HudZones& zones, const engine::Engine& engine, const HudFrame& frame, bool weapon_window) {
    const auto* models = engine.get<engine::ModelCtrlManager>();
    bool panel = weapon_window, quest = false, boss = false;
    if (models) {
        for (int slot = 0; slot < 4; ++slot)
            if (const auto* player = models->player(slot); player && player->panel_open) panel = true;
        for (const auto& ram : models->rams()) {
            if (!ram->generated) continue;
            const std::string_view name = ram->info_name;
            if (name.starts_with("i_bosshp")) boss = true;
            else if (name == "i_timenm0" || name == "i_questnm1") quest = true;
        }
    }
    const float reach = panel ? kOpenPanelZone : kPanelZone;
    zones.report(HudZone::status, {frame.wide.left, frame.wide.bottom - frame.wide.height() * reach, frame.wide.right, frame.wide.bottom});
    // (The timer's and the name's plates run from their left end to about the
    // picture's middle; the boss's bar stands at V<0,205> and is 28 high.)
    if (quest)
        zones.report(HudZone::quest, {frame.screen.left + frame.screen.width() * kQuestPlatesLeft, frame.screen.top,
                                      frame.screen.left + frame.screen.width() * 0.5f, frame.screen.top + frame.screen.height() * kQuestPlatesBottom});
    else zones.report(HudZone::quest, {});
    zones.report(HudZone::boss, boss ? frame.layer_box(-170, 191, 170, 219) : HudBox{});
}

} // namespace dw4::game
